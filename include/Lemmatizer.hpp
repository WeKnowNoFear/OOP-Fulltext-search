#pragma once

#include <cstddef>
#include <string>
#include <vector>

enum class LemmatizerLanguage
{
    English,
    Russian
};

// Лемматизация выполняется внешним инструментом UDPipe.
// Для каждого языка используется отдельная обученная модель.
class Lemmatizer
{
public:
    bool lemmatize(const std::vector<std::string> &words,
                   const std::vector<std::size_t> &sentenceIds,
                   LemmatizerLanguage language,
                   std::vector<std::string> &lemmas,
                   std::string &errorMessage) const;
};
