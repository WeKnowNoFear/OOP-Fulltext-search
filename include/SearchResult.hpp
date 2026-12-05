#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>

struct SearchResult
{
    // идентификатор документа в SQLite
    std::size_t documentId = 0;
    // название документа
    std::string title;
    // содержимое документа
    std::string content;
    // общее количество слов в документе
    std::size_t documentLength = 0;
    // найденные слова и их частота в документе
    std::unordered_map<std::string, std::size_t> termFrequencies;
    // длина полного TF-IDF вектора документа
    double documenctVectorNorm = 0.0;
    // оценка релевантности
    double relevanceScore = 0.0;
};