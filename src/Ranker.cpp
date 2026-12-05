#include "Ranker.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

double Ranker::calculateIdf(std::size_t documentCount, std::size_t documentFrequency) const
{
    return std::log((static_cast<double>(documentCount) + 1.0) / (static_cast<double>(documentFrequency) + 1.0)) + 1.0;
}

double Ranker::calculateTfIdf(std::size_t TermFrequency, double idf) const
{
    return static_cast<double>(TermFrequency) * idf;
}

double Ranker::calculateCosineSimilarite(double dotProduct, double queryNorm, double documentNorm) const
{
    // защита от деления на 0
    if (queryNorm == 0.0 || documentNorm == 0.0)
    {
        return 0.0;
    }
    return dotProduct / (queryNorm * documentNorm);
}

void Ranker::rank(std::vector<SearchResult> &results, const std::vector<std::string> &queryTerms, std::size_t documentCount,
                  const std::unordered_map<std::string, std::size_t> &documentFrequencies) const
{
    if (results.empty() || documentCount == 0)
    {
        return;
    }
    /*
    подсчитываем частоту слова в запросе
     */

    std::unordered_map<std::string, std::size_t> queryFrequencies;
    for (const std::string &term : queryTerms)
    {
        ++queryFrequencies[term];
    }

    /*
    вывисляем норму вектора запроса
    */

    double queryNormSquared = 0.0;
    std::unordered_map<std::string, double> idfValues;
    std::unordered_map<std::string, double> queryWeights;

    for (const auto &[term, frequency] : queryFrequencies)
    {
        auto it = documentFrequencies.find(term);
        const std::size_t documentFrequency = (it != documentFrequencies.end()) ? it->second : 0;
        const double idf = calculateIdf(documentCount, documentFrequency);
        const double weight = calculateTfIdf(frequency, idf);
        idfValues[term] = idf;
        queryWeights[term] = weight;
        queryNormSquared += weight * weight;
    }
    const double queryNorm = std::sqrt(queryNormSquared);

    /*
    вычисляем релевантность документов
    */

    for (SearchResult &result : results)
    {
        double dotProduct = 0.0;
        // считаем скалярное произведение вектора запроса и вектора документа
        for (const auto &[term, queryWeight] : queryWeights)
        {
            auto it = result.termFrequencies.find(term);
            // слово не встречается в документе
            if (it == result.termFrequencies.end())
            {
                continue;
            }

            const std::size_t termFrequency = it->second;
            const double documentWeight = calculateTfIdf(termFrequency, idfValues[term]);
            dotProduct += queryWeight * documentWeight;
        }

        // вычисляем косинусное сходство
        result.relevanceScore = calculateCosineSimilarite(dotProduct, queryNorm, result.documenctVectorNorm);
        // защита от небольших погрешностей вычислений
        result.relevanceScore = std::clamp(result.relevanceScore, 0.0, 1.0);
    }

    // сортируем документы по релеванстности
    std::sort(results.begin(), results.end(), [](const SearchResult &lhs, const SearchResult &rhs)
              { if (lhs.relevanceScore != rhs.relevanceScore) 
                {return lhs.relevanceScore>rhs.relevanceScore;}
                return lhs.documentId < rhs.documentId; });
}