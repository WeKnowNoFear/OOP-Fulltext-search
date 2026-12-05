#include "Database.hpp"

#include <sqlite3.h>

#include <string>
#include <utility>

#include "DocumentCollection.hpp"
#include "Indexer.hpp"

namespace
{
    // RAII обертка над подготовленным sql запросом
    class Statement
    {
    public:
        Statement(sqlite3 *database, const char *sql, std::string &errorMessage)
            : database_(database), errorMessage_(errorMessage)
        {
            const int result = sqlite3_prepare_v2(database_, sql, -1, &statement_, nullptr);
            if (result != SQLITE_OK)
            {
                setError("Failed to prepare SQL statement");
            }
        }

        ~Statement()
        {
            if (statement_ != nullptr)
            {
                sqlite3_finalize(statement_);
            }
        }

        Statement(const Statement &) = delete;
        Statement &operator=(const Statement &) = delete;

        bool valid() const noexcept
        {
            return statement_ != nullptr;
        }

        bool bindText(int index, const std::string &value)
        {
            const int result = sqlite3_bind_text(statement_, index, value.c_str(), static_cast<int>(value.size()), SQLITE_TRANSIENT);
            return checkResult(result, "Failed to bind text");
        }

        bool bindInteger(int index, sqlite3_int64 value)
        {
            const int result = sqlite3_bind_int64(statement_, index, value);
            return checkResult(result, "Failed to bind integer");
        }

        int step()
        {
            const int result = sqlite3_step(statement_);
            if (result != SQLITE_ROW && result != SQLITE_DONE)
            {
                setError("Failed to execute SQL statement");
            }
            return result;
        }

        bool execute()
        {
            return step() == SQLITE_DONE;
        }

        sqlite3_int64 getInteger(int column) const
        {
            return sqlite3_column_int64(statement_, column);
        }

        bool reset()
        {
            const int result = sqlite3_reset(statement_);
            if (result != SQLITE_OK)
            {
                setError("Failed to reset statement");
                return false;
            }

            const int clearResult = sqlite3_clear_bindings(statement_);
            return checkResult(clearResult, "Failed to clear SQL bindings");
        }

        std::string getText(int column) const
        {
            const unsigned char *value = sqlite3_column_text(statement_, column);
            const int bytes = sqlite3_column_bytes(statement_, column);

            if (value == nullptr || bytes == 0)
            {
                return {};
            }

            return std::string(reinterpret_cast<const char *>(value), static_cast<std::size_t>(bytes));
        }

        bool bindDouble(int index, double value)
        {
            const int result = sqlite3_bind_double(statement_, index, value);
            return checkResult(result, "Failed to bind double");
        }

        double getDouble(int column) const
        {
            return sqlite3_column_double(statement_, column);
        }

    private:
        sqlite3 *database_;
        sqlite3_stmt *statement_ = nullptr;
        std::string &errorMessage_;

        void setError(const std::string &operation)
        {
            errorMessage_ = operation + ": " + sqlite3_errmsg(database_);
        }

        bool checkResult(int result, const std::string &operation)
        {
            if (result != SQLITE_OK)
            {
                setError(operation);
                return false;
            }

            return true;
        }
    };
}

Database::~Database()
{
    close();
}

bool Database::open(const std::string &databasePath, std::string &errorMessage)
{
    errorMessage.clear();
    close();

    const int result = sqlite3_open_v2(databasePath.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr);

    if (result != SQLITE_OK)
    {
        errorMessage = db_ ? sqlite3_errmsg(db_) : "Failed to open database";
        close();
        return false;
    }

    // ожидание освобождения блокировки бд максимум 5 секунд
    sqlite3_busy_timeout(db_, 5000);
    // включаем проверку внешних ключей
    if (!execute("PRAGMA foreign_keys = ON;", errorMessage))
    {
        close();
        return false;
    }

    return true;
}

bool Database::initialize(std::string &errorMessage)
{
    if (!isOpen())
    {
        errorMessage = "Database is not open";
        return false;
    }

    const std::string sql = R"(
    CREATE TABLE IF NOT EXISTS documents
    (
        id INTEGER PRIMARY KEY,
        title TEXT NOT NULL,
        content TEXT NOT NULL,
        document_length INTEGER NOT NULL CHECK(document_length>=0),
        document_vector_norm REAL NOT NULL DEFAULT 0 CHECK(document_vector_norm>=0)
        );
    CREATE TABLE IF NOT EXISTS terms
    (
        id INTEGER PRIMARY KEY,
        term TEXT NOT NULL UNIQUE
        );
    CREATE TABLE IF NOT EXISTS postings
    (
        term_id INTEGER NOT NULL,
        document_id INTEGER NOT NULL,
        term_frequency INTEGER NOT NULL CHECK(term_frequency>0),
        PRIMARY KEY(term_id,document_id),
        FOREIGN KEY(term_id) REFERENCES terms(id) ON DELETE CASCADE,
        FOREIGN KEY(document_id) REFERENCES documents(id) ON DELETE CASCADE
        );
    CREATE INDEX IF NOT EXISTS idx_postings_document ON postings(document_id);
    )";

    if (!execute(sql, errorMessage))
    {
        return false;
    }

    bool hasNormColumn = false;
    {
        Statement columns(db_, "PRAGMA table_info(documents);", errorMessage);
        if (!columns.valid())
        {
            return false;
        }
        int result = columns.step();
        while (result == SQLITE_ROW)
        {
            if (columns.getText(1) == "document_vector_norm")
            {
                hasNormColumn = true;
            }
            result = columns.step();
        }
        if (result != SQLITE_DONE)
        {
            return false;
        }
    }

    if (!hasNormColumn)
    {
        if (!execute(
                "ALTER TABLE documents "
                "ADD COLUMN document_vector_norm "
                "REAL NOT NULL DEFAULT 0 "
                "CHECK(document_vector_norm>=0)",
                errorMessage))
        {
            return false;
        }
    }
    return true;
}

bool Database::execute(const std::string &sql, std::string &errorMessage)
{
    char *sqliteError = nullptr;
    const int result = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &sqliteError);
    if (result != SQLITE_OK)
    {
        errorMessage = sqliteError ? sqliteError : sqlite3_errmsg(db_);
        sqlite3_free(sqliteError);
        return false;
    }
    return true;
}

void Database::close() noexcept
{
    if (db_ != nullptr)
    {
        sqlite3_close_v2(db_);
        db_ = nullptr;
    }
}

bool Database::isOpen() const noexcept
{
    return db_ != nullptr;
}

bool Database::loadDocuments(DocumentCollection &collection,std::string &errorMessage) const
{
    errorMessage.clear();

    if (!isOpen())
    {
        errorMessage = "Database is not open";
        return false;
    }

    // Временная коллекция нужна для того,
    // чтобы не изменить исходную при ошибке чтения.
    DocumentCollection loadedDocuments;

    Statement statement(
        db_,
        "SELECT title, content FROM documents ORDER BY id ASC;",
        errorMessage);

    if (!statement.valid())
    {
        return false;
    }

    int result = statement.step();

    while (result == SQLITE_ROW)
    {
        loadedDocuments.addDocument(
            Document(
                statement.getText(0),
                statement.getText(1)));

        result = statement.step();
    }

    if (result != SQLITE_DONE)
    {
        return false;
    }

    // Передаём полностью загруженную коллекцию.
    collection = std::move(loadedDocuments);

    return true;
}

bool Database::save(const DocumentCollection &collection, const Indexer &indexer, std::string &errorMessage)
{
    errorMessage.clear();
    if (!isOpen())
    {
        errorMessage = "Database is not open";
        return false;
    }

    const std::vector<Document> &documents = collection.getDocuments();
    // проверка что индекс построен для коллекции с соотвествующим числом документов
    if (indexer.getDocumentCount() != documents.size())
    {
        errorMessage = "Indexer and document collection are inconsistent";
        return false;
    }

    // начало транзакции
    if (!execute("BEGIN IMMEDIATE TRANSACTION;", errorMessage))
    {
        return false;
    }

    // функция отката транзакции
    auto rollback = [this]()
    {
        std::string ignoredError;
        execute("ROLLBACK;", ignoredError);
    };

    // удаление старых данных
    if (!execute(
            "DELETE FROM postings;"
            "DELETE FROM terms;"
            "DELETE FROM documents;",
            errorMessage))
    {
        rollback();
        return false;
    }

    bool success = true;

    /*
    СОХРАНЕНИЕ ДОКУМЕНТОВ
    */

    {
        Statement insertDocument(db_,
                                 "INSERT INTO documents "
                                 "(id, title, content, document_length, document_vector_norm) "
                                 "VALUES (?, ?, ?, ?, ?)",
                                 errorMessage);
        if (!insertDocument.valid())
        {
            success = false;
        }

        for (std::size_t i = 0; i < documents.size() && success; ++i)
        {
            const Document &document = documents[i];
            success = insertDocument.bindInteger(1, static_cast<sqlite3_int64>(i + 1)) &&
                      insertDocument.bindText(2, document.getTitle()) && insertDocument.bindText(3, document.getContent()) &&
                      insertDocument.bindInteger(4, static_cast<sqlite3_int64>(indexer.getDocumentLength(i))) &&
                      insertDocument.bindDouble(5, indexer.getDocumentVectorNorm(i)) &&
                      insertDocument.execute() && insertDocument.reset();
        }
    }
    if (!success)
    {
        rollback();
        return false;
    }

    /*
    СОХРАНЕНИЕ УНИКАЛЬНЫХ СЛОВ И POSTING*/
    {
        Statement insertTerm(db_, "INSERT OR IGNORE INTO terms (term) VALUES (?);", errorMessage);
        Statement selectTerm(db_, "SELECT id FROM terms WHERE term = ?;", errorMessage);
        Statement insertPosting(db_,
                                "INSERT INTO POSTINGS "
                                "(term_id, document_id,term_frequency) "
                                "VALUES (?, ?, ?);",
                                errorMessage);
        if (!insertTerm.valid() || !selectTerm.valid() || !insertPosting.valid())
        {
            success = false;
        }

        // перебираем все слова инвертированного индекса
        for (const auto &entry : indexer.getInvertedIndex())
        {
            if (!success)
            {
                break;
            }

            const std::string &term = entry.first;
            const std::vector<Posting> &postings = entry.second;

            // добавление слова в таблицу terms
            success = insertTerm.bindText(1, term) && insertTerm.execute() && insertTerm.reset();
            if (!success)
            {
                break;
            }

            // получаем идентификатор добавленного слова
            success = selectTerm.bindText(1, term);
            if (!success)
            {
                break;
            }

            const int result = selectTerm.step();
            if (result != SQLITE_ROW)
            {
                if (result == SQLITE_DONE)
                {
                    errorMessage = "Cannot find term in database: " + term;
                }
                success = false;
                break;
            }
            const sqlite_int64 termId = selectTerm.getInteger(0);
            if (!selectTerm.reset())
            {
                success = false;
                break;
            }

            // сохраняем все вхождения слова
            for (const Posting &posting : postings)
            {
                if (posting.documentId >= documents.size() || posting.termFrequency == 0)
                {
                    errorMessage = "Invalid posting in inverted index";
                    success = false;
                    break;
                }

                success = insertPosting.bindInteger(1, termId) &&
                          insertPosting.bindInteger(2, static_cast<sqlite3_int64>(posting.documentId + 1)) &&
                          insertPosting.bindInteger(3, static_cast<sqlite_int64>(posting.termFrequency)) &&
                          insertPosting.execute() && insertPosting.reset();
                if (!success)
                {
                    break;
                }
            }
        }
    }

    if (!success)
    {
        rollback();
        return false;
    }

    // завершение транзакции
    if (!execute("COMMIT;", errorMessage))
    {
        rollback();
        return false;
    }

    return true;
}

bool Database::findDocumentsByTerms(const std::vector<std::string> &terms, std::vector<SearchResult> &results, std::string &errorMessage) const
{
    errorMessage.clear();
    results.clear();
    if (!isOpen())
    {
        errorMessage = "Database is not open";
        return false;
    }

    if (terms.empty())
    {
        return true;
    }

    /*
    Формируем sql запрос
    */

    std::string sql = R"(
    SELECT
        d.id,
        d.title,
        d.content,
        d.document_length,
        t.term,
        p.term_frequency,
        d.document_vector_norm
    FROM terms AS t
    JOIN postings AS p
        ON p.term_id = t.id
    JOIN documents AS d
        on d.id = p.document_id
    WHERE t.term in (
    )";

    // добавляем необходимое число параметров
    for (std::size_t i = 0; i < terms.size(); ++i)
    {
        if (i > 0)
        {
            sql += ", ";
        }
        sql += "?";
    }
    sql += R"(
    )
    ORDER BY d.id, t.term;
    )";

    // подготавливаем sql запрос

    Statement statement(db_, sql.c_str(), errorMessage);
    if (!statement.valid())
    {
        return false;
    }

    // передаем поисковвые слова в запрос
    for (std::size_t i = 0; i < terms.size(); ++i)
    {
        if (!statement.bindText(static_cast<int>(i + 1), terms[i]))
        {
            return false;
        }
    }

    // получааем результаты
    std::vector<SearchResult> foundDocuments;
    sqlite3_int64 currentDocumentId = -1;
    int result = statement.step();

    while (result == SQLITE_ROW)
    {
        const sqlite3_int64 documentId = statement.getInteger(0);
        // проверяем не начался ли новый документ
        if (documentId != currentDocumentId)
        {
            SearchResult searchResult;
            searchResult.documentId = static_cast<std::size_t>(documentId);
            searchResult.title = statement.getText(1);
            searchResult.content = statement.getText(2);
            searchResult.documentLength = static_cast<std::size_t>(statement.getInteger(3));
            searchResult.documenctVectorNorm = statement.getDouble(6);
            foundDocuments.push_back(std::move(searchResult));
        }
        currentDocumentId = documentId;

        // получаем найденое слово и его частоту
        const std::string term = statement.getText(4);
        const std::size_t termFrequency = static_cast<size_t>(statement.getInteger(5));

        // сохраняем информацию о совпадении
        foundDocuments.back().termFrequencies[term] = termFrequency;
        result = statement.step();
    }
    if (result != SQLITE_DONE)
    {
        return false;
    }
    // передаем найденные документы вызывающему обьекту
    results = std::move(foundDocuments);
    return true;
}

bool Database::getRankingStatistics(const std::vector<std::string> &terms,
                                    std::size_t &documentCount, std::unordered_map<std::string, std::size_t> &documentFrequencies,
                                    std::string &errorMessage) const
{
    errorMessage.clear();
    documentCount = 0;
    documentFrequencies.clear();
    if (!isOpen())
    {
        errorMessage = "Database is not open";
        return false;
    }

    /*
    Получаем общее число документов
    */
    Statement countStatement(db_, "SELECT COUNT(*) FROM documents", errorMessage);
    if (!countStatement.valid())
    {
        return false;
    }
    if (countStatement.step() != SQLITE_ROW)
    {
        return false;
    }

    documentCount = static_cast<std::size_t>(countStatement.getInteger(0));

    /*
    Подготовливаем запрос для вычисления DF
    */
    Statement frequencyStatement(
        db_,
        "SELECT COUNT(*) "
        "FROM postings AS p "
        "JOIN terms AS t ON t.id = p.term_id "
        "WHERE t.term = ?;",
        errorMessage);

    if (!frequencyStatement.valid())
    {
        return false;
    }

    /*
    Получаем DF для каждого слова
    */
    for (const std::string &term : terms)
    {
        if (!frequencyStatement.bindText(1, term))
        {
            return false;
        }
        if (frequencyStatement.step() != SQLITE_ROW)
        {
            return false;
        }

        const std::size_t frequency = static_cast<std::size_t>(frequencyStatement.getInteger(0));
        documentFrequencies[term] = frequency;
        if (!frequencyStatement.reset())
        {
            return false;
        }
    }
    return true;
}