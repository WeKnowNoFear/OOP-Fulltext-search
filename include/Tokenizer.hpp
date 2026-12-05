#pragma once

#include <string>
#include <vector>

class Tokenizer
{
public:
    // Токенизация и лемматизация одного текста.
    bool tokenize(const std::string &text,
                  std::vector<std::string> &words,
                  std::string &errorMessage) const;

    // Пакетная обработка нескольких документов.
    // Каждая языковая модель загружается только один раз на весь пакет.
    bool tokenizeMany(const std::vector<std::string> &texts,
                      std::vector<std::vector<std::string>> &documentsWords,
                      std::string &errorMessage) const;
};
