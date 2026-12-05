#include "Tokenizer.hpp"

#include "Lemmatizer.hpp"

#include <cstdint>
#include <utility>

namespace
{
    enum class TokenLanguage
    {
        None,
        English,
        Russian
    };

    struct TokenInfo
    {
        TokenLanguage language;
        std::size_t sentenceId;
        std::size_t documentIndex;
        std::size_t tokenIndex;
        std::string word;
    };

    bool decodeUtf8(const std::string &text,
                    std::size_t position,
                    std::uint32_t &codePoint,
                    std::size_t &length)
    {
        length = 1;
        const auto first = static_cast<unsigned char>(text[position]);

        if (first <= 0x7F)
        {
            codePoint = first;
            return true;
        }

        if (first >= 0xC2 && first <= 0xDF)
        {
            length = 2;
            if (position + length > text.size())
            {
                length = 1;
                return false;
            }

            const auto second = static_cast<unsigned char>(text[position + 1]);
            if ((second & 0xC0) != 0x80)
            {
                length = 1;
                return false;
            }

            codePoint = ((first & 0x1F) << 6) | (second & 0x3F);
            return true;
        }

        if (first >= 0xE0 && first <= 0xEF)
        {
            length = 3;
            if (position + length > text.size())
            {
                length = 1;
                return false;
            }

            const auto second = static_cast<unsigned char>(text[position + 1]);
            const auto third = static_cast<unsigned char>(text[position + 2]);

            if ((second & 0xC0) != 0x80 ||
                (third & 0xC0) != 0x80 ||
                (first == 0xE0 && second < 0xA0) ||
                (first == 0xED && second >= 0xA0))
            {
                length = 1;
                return false;
            }

            codePoint = ((first & 0x0F) << 12) |
                        ((second & 0x3F) << 6) |
                        (third & 0x3F);
            return true;
        }

        if (first >= 0xF0 && first <= 0xF4)
        {
            length = 4;
            if (position + length > text.size())
            {
                length = 1;
                return false;
            }

            const auto second = static_cast<unsigned char>(text[position + 1]);
            const auto third = static_cast<unsigned char>(text[position + 2]);
            const auto fourth = static_cast<unsigned char>(text[position + 3]);

            if ((second & 0xC0) != 0x80 ||
                (third & 0xC0) != 0x80 ||
                (fourth & 0xC0) != 0x80 ||
                (first == 0xF0 && second < 0x90) ||
                (first == 0xF4 && second > 0x8F))
            {
                length = 1;
                return false;
            }

            codePoint = ((first & 0x07) << 18) |
                        ((second & 0x3F) << 12) |
                        ((third & 0x3F) << 6) |
                        (fourth & 0x3F);
            return true;
        }

        return false;
    }

    bool isCyrillicLetter(std::uint32_t codePoint)
    {
        return (codePoint >= 0x0410 && codePoint <= 0x044F) ||
               codePoint == 0x0401 || codePoint == 0x0451;
    }

    std::uint32_t toLowerCyrillic(std::uint32_t codePoint)
    {
        if (codePoint >= 0x0410 && codePoint <= 0x042F)
        {
            return codePoint + 0x20;
        }
        if (codePoint == 0x0401)
        {
            return 0x0451;
        }
        return codePoint;
    }

    void appendUtf8(std::string &result, std::uint32_t codePoint)
    {
        if (codePoint <= 0x7F)
        {
            result += static_cast<char>(codePoint);
        }
        else if (codePoint <= 0x7FF)
        {
            result += static_cast<char>(0xC0 | (codePoint >> 6));
            result += static_cast<char>(0x80 | (codePoint & 0x3F));
        }
        else if (codePoint <= 0xFFFF)
        {
            result += static_cast<char>(0xE0 | (codePoint >> 12));
            result += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
            result += static_cast<char>(0x80 | (codePoint & 0x3F));
        }
        else
        {
            result += static_cast<char>(0xF0 | (codePoint >> 18));
            result += static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F));
            result += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
            result += static_cast<char>(0x80 | (codePoint & 0x3F));
        }
    }

    bool isSentenceEnd(std::uint32_t codePoint)
    {
        return codePoint == '.' || codePoint == '!' || codePoint == '?' ||
               codePoint == '\n' || codePoint == '\r';
    }
}

bool Tokenizer::tokenize(const std::string &text,
                         std::vector<std::string> &words,
                         std::string &errorMessage) const
{
    std::vector<std::vector<std::string>> result;
    if (!tokenizeMany({text}, result, errorMessage))
    {
        words.clear();
        return false;
    }

    words = std::move(result.front());
    return true;
}

bool Tokenizer::tokenizeMany(const std::vector<std::string> &texts,
                             std::vector<std::vector<std::string>> &documentsWords,
                             std::string &errorMessage) const
{
    errorMessage.clear();
    documentsWords.clear();
    documentsWords.resize(texts.size());

    std::vector<TokenInfo> tokens;
    std::size_t nextSentenceId = 0;

    for (std::size_t documentIndex = 0; documentIndex < texts.size(); ++documentIndex)
    {
        const std::string &text = texts[documentIndex];
        std::string currentWord;
        TokenLanguage currentLanguage = TokenLanguage::None;
        std::size_t currentSentenceId = nextSentenceId;

        auto finishWord = [&]()
        {
            if (!currentWord.empty())
            {
                const std::size_t tokenIndex = documentsWords[documentIndex].size();
                documentsWords[documentIndex].push_back(currentWord);
                tokens.push_back({currentLanguage,
                                  currentSentenceId,
                                  documentIndex,
                                  tokenIndex,
                                  std::move(currentWord)});
                currentWord.clear();
                currentLanguage = TokenLanguage::None;
            }
        };

        std::size_t position = 0;
        while (position < text.size())
        {
            std::uint32_t codePoint = 0;
            std::size_t length = 1;

            if (!decodeUtf8(text, position, codePoint, length))
            {
                finishWord();
                position += length;
                continue;
            }

            if (codePoint <= 0x7F)
            {
                if (codePoint >= 'A' && codePoint <= 'Z')
                {
                    codePoint += 'a' - 'A';
                }

                if (codePoint >= 'a' && codePoint <= 'z')
                {
                    if (!currentWord.empty() &&
                        currentLanguage != TokenLanguage::None &&
                        currentLanguage != TokenLanguage::English)
                    {
                        finishWord();
                    }

                    currentLanguage = TokenLanguage::English;
                    currentWord += static_cast<char>(codePoint);
                }
                else if (codePoint >= '0' && codePoint <= '9')
                {
                    currentWord += static_cast<char>(codePoint);
                }
                else
                {
                    finishWord();
                    if (isSentenceEnd(codePoint))
                    {
                        ++currentSentenceId;
                    }
                }
            }
            else if (isCyrillicLetter(codePoint))
            {
                if (!currentWord.empty() &&
                    currentLanguage != TokenLanguage::None &&
                    currentLanguage != TokenLanguage::Russian)
                {
                    finishWord();
                }

                currentLanguage = TokenLanguage::Russian;
                appendUtf8(currentWord, toLowerCyrillic(codePoint));
            }
            else
            {
                finishWord();
            }

            position += length;
        }

        finishWord();
        nextSentenceId = currentSentenceId + 1;
    }

    std::vector<std::string> englishWords;
    std::vector<std::size_t> englishSentenceIds;
    std::vector<std::pair<std::size_t, std::size_t>> englishPositions;

    std::vector<std::string> russianWords;
    std::vector<std::size_t> russianSentenceIds;
    std::vector<std::pair<std::size_t, std::size_t>> russianPositions;

    for (const TokenInfo &token : tokens)
    {
        if (token.language == TokenLanguage::English)
        {
            englishWords.push_back(token.word);
            englishSentenceIds.push_back(token.sentenceId);
            englishPositions.emplace_back(token.documentIndex, token.tokenIndex);
        }
        else if (token.language == TokenLanguage::Russian)
        {
            russianWords.push_back(token.word);
            russianSentenceIds.push_back(token.sentenceId);
            russianPositions.emplace_back(token.documentIndex, token.tokenIndex);
        }
        // Числа и смешанные токены без распознанного языка остаются без изменений.
    }

    Lemmatizer lemmatizer;
    std::vector<std::string> lemmas;

    if (!englishWords.empty())
    {
        if (!lemmatizer.lemmatize(englishWords,
                                  englishSentenceIds,
                                  LemmatizerLanguage::English,
                                  lemmas,
                                  errorMessage))
        {
            documentsWords.clear();
            return false;
        }

        for (std::size_t i = 0; i < lemmas.size(); ++i)
        {
            const auto [documentIndex, tokenIndex] = englishPositions[i];
            documentsWords[documentIndex][tokenIndex] = std::move(lemmas[i]);
        }
    }

    lemmas.clear();

    if (!russianWords.empty())
    {
        if (!lemmatizer.lemmatize(russianWords,
                                  russianSentenceIds,
                                  LemmatizerLanguage::Russian,
                                  lemmas,
                                  errorMessage))
        {
            documentsWords.clear();
            return false;
        }

        for (std::size_t i = 0; i < lemmas.size(); ++i)
        {
            const auto [documentIndex, tokenIndex] = russianPositions[i];
            documentsWords[documentIndex][tokenIndex] = std::move(lemmas[i]);
        }
    }

    return true;
}
