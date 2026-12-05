#include "Indexer.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>
#include <cmath>

bool Indexer::build(const DocumentCollection &collection,
                    const Tokenizer &tokenizer,
                    std::string &errorMessage)
{
    errorMessage.clear();
    // временные структуры для построения нового индекса
    InvertedIndex newIndex;

    std::vector<std::size_t> newDocumentLengths;
    const std::vector<Document> &documents = collection.getDocuments();
    newDocumentLengths.reserve(documents.size());

    // Токенизируем и лемматизируем все документы одним пакетом.
    // Благодаря этому каждая языковая модель загружается только один раз.
    std::vector<std::string> documentContents;
    documentContents.reserve(documents.size());
    for (const Document &document : documents)
    {
        documentContents.push_back(document.getContent());
    }

    std::vector<std::vector<std::string>> documentWords;
    if (!tokenizer.tokenizeMany(documentContents, documentWords, errorMessage))
    {
        return false;
    }

    /*
    Построение инвертированного индекса
    */
    for (std::size_t documentId = 0; documentId < documents.size(); ++documentId)
    {
        const std::vector<std::string> &words = documentWords[documentId];
        newDocumentLengths.push_back(words.size());
        std::unordered_map<std::string, std::size_t> frequencies;
        frequencies.reserve(words.size());

        for (const std::string &word : words)
        {
            ++frequencies[word];
        }

        for (const auto &[word, frequency] : frequencies)
        {
            newIndex[word].push_back({documentId, frequency});
        }
    }
    const std::size_t documentCount = documents.size();

    /*
    вычисление квадратов норм документов
    */
    std::vector<double> normSquared(documentCount, 0.0);
    for (const auto &[term, postings] : newIndex)
    {
        // количество документов содержащих слово
        const std::size_t documentFrequency = postings.size();
        // вычисляем IDF
        const double idf = std::log((static_cast<double>(documentCount) + 1.0) /
                                    (static_cast<double>(documentFrequency) + 1.0)) +
                           1.0;
        // добавляем вклад слова в норму каждого документа
        for (const Posting &posting : postings)
        {
            const double weight = static_cast<double>(posting.termFrequency) * idf;
            normSquared[posting.documentId] += weight * weight;
        }
    }

    /*
    получение окончательных норм
    */
    std::vector<double> newDocumentVectorNorms;
    newDocumentVectorNorms.reserve(documentCount);
    for (double value : normSquared)
    {
        newDocumentVectorNorms.push_back(std::sqrt(value));
    }

    /*
    сохранение нового индекса
    */
    invertedIndex_ = std::move(newIndex);
    documentLengths_ = std::move(newDocumentLengths);
    documentVectorNorms_ = std::move(newDocumentVectorNorms);
    documentCount_ = documentCount;
    return true;
}

double Indexer::getDocumentVectorNorm(std::size_t documentId) const noexcept
{
    if (documentId >= documentVectorNorms_.size())
    {
        return 0.0;
    }
    return documentVectorNorms_[documentId];
}

const std::vector<Posting> &Indexer::getPostings(const std::string &term) const
{
    auto it = invertedIndex_.find(term);
    if (it != invertedIndex_.end())
    {
        return it->second;
    }

    // пустой список если слово отсуствует
    static const std::vector<Posting> emptyPostings;
    return emptyPostings;
}

std::size_t Indexer::getDocumentFrequency(const std::string &term) const
{
    return getPostings(term).size();
}

std::size_t Indexer::getTermFrequency(const std::string &term, std::size_t documentId) const
{
    const std::vector<Posting> &postings = getPostings(term);
    auto it = std::lower_bound(postings.begin(), postings.end(), documentId, [](const Posting &posting, std::size_t id)
                               { return posting.documentId < id; });
    if (it != postings.end() && it->documentId == documentId)
    {
        return it->termFrequency;
    }
    return 0;
}

std::size_t Indexer::getDocumentLength(std::size_t documentId) const noexcept
{
    if (documentId >= documentLengths_.size())
    {
        return 0;
    }
    return documentLengths_[documentId];
}

std::size_t Indexer::getDocumentCount() const noexcept
{
    return documentCount_;
}

std::size_t Indexer::getVocabularySize() const noexcept
{
    return invertedIndex_.size();
}

const Indexer::InvertedIndex &Indexer::getInvertedIndex() const noexcept
{
    return invertedIndex_;
}

void Indexer::clear() noexcept
{
    invertedIndex_.clear();
    documentLengths_.clear();
    documentCount_ = 0;
    documentVectorNorms_.clear();
}