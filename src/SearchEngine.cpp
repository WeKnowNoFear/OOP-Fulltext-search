#include "SearchEngine.hpp"

#include <algorithm>
#include <utility>

SearchEngine::SearchEngine(const Tokenizer &tokenizer, const Database &database)
    : tokenizer_(tokenizer), database_(database)
{
}

bool SearchEngine::search(const std::string &query, std::vector<SearchResult> &results, std::string &errorMessage) const
{
    errorMessage.clear();
    results.clear();

    /*
    разбиваем запрос на слова
    */

    std::vector<std::string> queryTerms;
    if (!tokenizer_.tokenize(query, queryTerms, errorMessage))
    {
        return false;
    }

    if (queryTerms.empty())
    {
        return true;
    }

    // сохраняем оригинальную последовательность слов, она нужна для подсчтеа частоты слов в запросе
    // создвем отдельный список уникальных слов
    std::vector<std::string> uniqueTerms = queryTerms;

    std::sort(uniqueTerms.begin(), uniqueTerms.end());
    uniqueTerms.erase(std::unique(uniqueTerms.begin(), uniqueTerms.end()), uniqueTerms.end());

    /*
    получаем документы из sqlite
    */
    if (!database_.findDocumentsByTerms(uniqueTerms, results, errorMessage))
    {
        return false;
    }
    if (results.empty())
    {
        return true;
    }

    /*
    получаем статистику коллекции
    */
    std::size_t documentCount = 0;
    std::unordered_map<std::string, std::size_t> documentFrequencies;
    if (!database_.getRankingStatistics(uniqueTerms, documentCount, documentFrequencies, errorMessage))
    {
        results.clear();
        return false;
    }

    /*
    ранжируем результаты
    */
    ranker_.rank(results, queryTerms, documentCount, documentFrequencies);
    return true;
}