#include <algorithm>
#include <iostream>
#include <string>
#include <utility>
#include <vector>
#include <iomanip>

#include "Database.hpp"
#include "DocumentCollection.hpp"
#include "Indexer.hpp"
#include "SearchEngine.hpp"
#include "Tokenizer.hpp"

// Вывод результатов поиска.
void printResults(const std::vector<SearchResult> &results)
{
    if (results.empty())
    {
        std::cout << "\nNo documents found.\n";
        return;
    }

    std::cout << "\nFound documents: " << results.size() << "\n\n";

    for (std::size_t i = 0; i < results.size(); ++i)
    {
        const SearchResult &result = results[i];

        std::cout << "[" << i + 1 << "] " << result.title << '\n';

        // Оценка релевантности.
        std::cout << "    Relevance: "
                  << std::fixed
                  << std::setprecision(4)
                  << result.relevanceScore
                  << " ("
                  << std::setprecision(2)
                  << result.relevanceScore * 100.0
                  << "%)\n";

        std::cout << "    Document ID: " << result.documentId << '\n';

        std::cout << "    Document length: "
                  << result.documentLength << " words\n";

        std::cout << "    Matched terms:\n";

        std::vector<std::pair<std::string, std::size_t>>
            matchedTerms(result.termFrequencies.begin(),
                         result.termFrequencies.end());

        std::sort(matchedTerms.begin(), matchedTerms.end());

        for (const auto &[term, frequency] : matchedTerms)
        {
            std::cout << "        "
                      << term
                      << " (TF = "
                      << frequency
                      << ")\n";
        }

        std::cout << '\n';
    }
}

void printUsage(const char *programName)
{
    std::cout << "Usage:\n\n";

    std::cout << "  " << programName
              << " --build [data_directory] [database_path]\n";

    std::cout << "  " << programName
              << " --add [data_directory] [database_path]\n";

    std::cout << "  " << programName
              << " --rebuild [database_path]\n";

    std::cout << "  " << programName
              << " --search [database_path]\n";
}

enum class Mode
{
    Build,
    Add,
    Rebuild,
    Search
};

int main(int argc, char *argv[])
{
    Mode mode = Mode::Build;

    std::string directoryPath = "data";
    std::string databasePath = "search.db";

    // 1. Обработка аргументов командной строки.

    if (argc > 1)
    {
        const std::string modeArgument = argv[1];

        if (modeArgument == "--build" || modeArgument == "--add")
        {
            mode = (modeArgument == "--build")
                       ? Mode::Build
                       : Mode::Add;

            if (argc > 4)
            {
                printUsage(argv[0]);
                return 1;
            }

            if (argc >= 3)
            {
                directoryPath = argv[2];
            }

            if (argc >= 4)
            {
                databasePath = argv[3];
            }
        }
        else if (modeArgument == "--rebuild" ||
                 modeArgument == "--search")
        {
            mode = (modeArgument == "--rebuild")
                       ? Mode::Rebuild
                       : Mode::Search;

            if (argc > 3)
            {
                printUsage(argv[0]);
                return 1;
            }

            if (argc >= 3)
            {
                databasePath = argv[2];
            }
        }
        else
        {
            printUsage(argv[0]);
            return 1;
        }
    }

    std::string errorMessage;

    // 2. Открываем БД.

    Database database;

    if (!database.open(databasePath, errorMessage))
    {
        std::cerr << "Database error: "
                  << errorMessage << '\n';

        return 1;
    }

    if (!database.initialize(errorMessage))
    {
        std::cerr << "Initialization error: "
                  << errorMessage << '\n';

        return 1;
    }

    Tokenizer tokenizer;

    // 3. Создание, добавление или перестройка индекса.

    if (mode != Mode::Search)
    {
        DocumentCollection collection;

        if (mode == Mode::Build)
        {
            // Первоначальная загрузка документов из папки.

            std::cout << "Loading documents from directory...\n";

            if (!collection.loadFromDirectory(
                    directoryPath,
                    errorMessage))
            {
                std::cerr << "Loading error: "
                          << errorMessage << '\n';

                return 1;
            }
        }
        else
        {
            // Для добавления и перестройки сначала
            // загружаем существующие документы из БД.

            if (!database.loadDocuments(
                    collection,
                    errorMessage))
            {
                std::cerr << "Loading documents from database error: "
                          << errorMessage << '\n';

                return 1;
            }

            if (mode == Mode::Add)
            {
                // Добавляем только новые документы.

                std::size_t addedCount = 0;

                if (!collection.appendFromDirectory(
                        directoryPath,
                        addedCount,
                        errorMessage))
                {
                    std::cerr << "Adding documents error: "
                              << errorMessage << '\n';

                    return 1;
                }

                std::cout << "New documents added: "
                          << addedCount << '\n';

                // Если новых документов нет,
                // базу перестраивать не требуется.

                if (addedCount == 0)
                {
                    std::cout << "No new documents. "
                              << "Database was not changed.\n";

                    return 0;
                }
            }
            else if (mode == Mode::Rebuild && collection.empty())
            {
                std::cout << "Database contains no documents. "
                          << "Nothing to rebuild.\n";

                return 0;
            }
        }

        std::cout << "Documents in collection: "
                  << collection.size() << '\n';

        // 4. Строим индекс для всей коллекции.

        Indexer indexer;

        std::cout << "Building inverted index...\n";

        if (!indexer.build(collection, tokenizer, errorMessage))
        {
            std::cerr << "Indexing error: "
                      << errorMessage << '\n';
            return 1;
        }

        std::cout << "Unique words: "
                  << indexer.getVocabularySize() << '\n';

        // 5. Сохраняем документы и индекс в SQLite.

        if (!database.save(
                collection,
                indexer,
                errorMessage))
        {
            std::cerr << "Save error: "
                      << errorMessage << '\n';

            return 1;
        }

        std::cout << "Database and index successfully updated!\n";

        // Добавление и перестройка — отдельные команды.
        // После выполнения завершаем программу.

        if (mode == Mode::Add || mode == Mode::Rebuild)
        {
            return 0;
        }
    }
    else
    {
        std::cout << "Database opened: "
                  << databasePath << '\n';
    }

    // 6. Создаём поисковую систему.

    SearchEngine searchEngine(
        tokenizer,
        database);

    std::cout << "\n================================\n";
    std::cout << "       FULL-TEXT SEARCH\n";
    std::cout << "================================\n";

    std::cout << "Enter search query.\n";
    std::cout << "Empty query to exit.\n";

    // 7. Цикл поисковых запросов.

    std::string query;

    while (true)
    {
        std::cout << "\nSearch> ";

        if (!std::getline(std::cin, query))
        {
            break;
        }

        if (query.empty())
        {
            break;
        }

        std::vector<SearchResult> results;

        if (!searchEngine.search(
                query,
                results,
                errorMessage))
        {
            std::cerr << "\nSearch error: "
                      << errorMessage << '\n';

            continue;
        }

        std::cout << "\nQuery: "
                  << query << '\n';

        printResults(results);
    }

    std::cout << "\nSearch application terminated.\n";

    return 0;
}
