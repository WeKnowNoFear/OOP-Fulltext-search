#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

#include "SearchResult.hpp"

class Ranker
{
public:
    // вычисление релевантности документов и сортировка результатов
    void rank(std::vector<SearchResult> &results, const std::vector<std::string> &queryTerms,
              std::size_t documentCount, const std::unordered_map<std::string, std::size_t> &documentFrequencies) const;

private:
    // вычисление обратной документной частоты
    double calculateIdf(std::size_t documentCount, std::size_t documentFrequency) const;
    // вычисление TF-IDF
    double calculateTfIdf(std::size_t termFrequncy, double idf) const;
    // косинусное сходство
    double calculateCosineSimilarite(double dotProduct, double queryNorm, double documentNorm) const;
};