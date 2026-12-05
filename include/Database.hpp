#pragma once

#include <string>
#include <vector>
#include "SearchResult.hpp"
#include <unordered_map>

class DocumentCollection;
class Indexer;

struct sqlite3;

class Database
{
public:
    Database() = default;
    ~Database();

    // запрет на копирование объекта
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    // открытие бд
    bool open(const std::string &databasePath, std::string &errorMessage);
    // создание таблиц
    bool initialize(std::string &errorMessage);
    // сохранние документов и поскового индекса
    bool save(const DocumentCollection &collection, const Indexer &indexer, std::string &errorMessage);
    // Загрузка всех документов из БД в порядке их ID.
    bool loadDocuments(DocumentCollection &collection, std::string &errorMessage) const;
    // закрытие бд
    void close() noexcept;
    // проверка состояние соединения
    bool isOpen() const noexcept;

    // поиск документов содержащих хотя бы одно из слов
    bool findDocumentsByTerms(const std::vector<std::string> &terms, std::vector<SearchResult> &results, std::string &errorMessage) const;

    bool getRankingStatistics(const std::vector<std::string> &terms,
                              std::size_t &documentCount, std::unordered_map<std::string, std::size_t> &documentFrequencies,
                              std::string &errorMessage) const;

private:
    struct sqlite3 *db_ = nullptr;
    // выполнение sql команды
    bool execute(const std::string &sql, std::string &errorMessage);
};