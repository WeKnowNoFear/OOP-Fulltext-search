#pragma once

#include <string>
#include <vector>
#include <cstddef>

#include "Document.hpp"

class DocumentCollection
{
public:
    bool loadFromDirectory(const std::string &directoryPath, std::string &errorMessage);
    // Добавление новых документов из директории к существующей коллекции.
    bool appendFromDirectory(const std::string &directoryPath, std::size_t &addedCount, std::string &errorMessage);
    // Добавление одного документа в коллекцию.
    void addDocument(Document document);
    const std::vector<Document> &getDocuments() const noexcept;
    std::size_t size() const noexcept;
    bool empty() const noexcept;
    void clear() noexcept;

private:
    std::vector<Document> documents_;
};