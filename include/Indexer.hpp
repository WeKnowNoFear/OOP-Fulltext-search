#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

#include "DocumentCollection.hpp"
#include "Tokenizer.hpp"

// информация о вхождении слова в документ
struct Posting
{
    std::size_t documentId;
    std::size_t termFrequency;
};

//  инвертированный индекс
class Indexer
{
public:
    using InvertedIndex = std::unordered_map<std::string, std::vector<Posting>>;

    // построение индекса по коллекции документа
    bool build(const DocumentCollection &collection,
               const Tokenizer &tokenizer,
               std::string &errorMessage);

    // получение списка документов, содержащих слово
    const std::vector<Posting> &getPostings(const std::string &term) const;

    // количество документов, содержащих слово (DF)
    std::size_t getDocumentFrequency(const std::string &term) const;

    // частота слова в конкретном документе (TF)
    std::size_t getTermFrequency(const std::string &term, std::size_t documentId) const;

    // количество слов в конкретном документе
    std::size_t getDocumentLength(std::size_t documentId) const noexcept;

    // общее количество документов
    std::size_t getDocumentCount() const noexcept;

    // количество уникальных слов
    std::size_t getVocabularySize() const noexcept;

    // получение всего индекса
    const InvertedIndex &getInvertedIndex() const noexcept;

    // очистка индекса
    void clear() noexcept;

    double getDocumentVectorNorm(std::size_t documentId) const noexcept;

private:
    InvertedIndex invertedIndex_;
    // количесто слов в каждом документе
    std::vector<std::size_t> documentLengths_;
    std::size_t documentCount_ = 0;

    // нормы TF IDF векторов документов
    std::vector<double> documentVectorNorms_;
};