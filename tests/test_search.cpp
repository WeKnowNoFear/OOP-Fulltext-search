#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#include "Database.hpp"
#include "Document.hpp"
#include "DocumentCollection.hpp"
#include "Indexer.hpp"
#include "Ranker.hpp"
#include "SearchEngine.hpp"
#include "SearchResult.hpp"
#include "Tokenizer.hpp"

namespace fs = std::filesystem;

namespace
{
    class TemporaryDirectory
    {
    public:
        TemporaryDirectory()
        {
            static std::atomic<unsigned long long> counter{0};

            const auto timestamp = std::chrono::steady_clock::now()
                                       .time_since_epoch()
                                       .count();

            path_ = fs::temp_directory_path() /
                    ("fulltext_search_tests_" + std::to_string(timestamp) + "_" +
                     std::to_string(counter.fetch_add(1)));

            fs::create_directories(path_);
        }

        ~TemporaryDirectory()
        {
            std::error_code error;
            fs::remove_all(path_, error);
        }

        TemporaryDirectory(const TemporaryDirectory &) = delete;
        TemporaryDirectory &operator=(const TemporaryDirectory &) = delete;

        const fs::path &path() const noexcept
        {
            return path_;
        }

    private:
        fs::path path_;
    };

    void writeTextFile(const fs::path &path, const std::string &content)
    {
        std::ofstream file(path, std::ios::binary);
        if (!file)
        {
            throw std::runtime_error("Cannot create test file: " + path.string());
        }

        file << content;
        if (!file)
        {
            throw std::runtime_error("Cannot write test file: " + path.string());
        }
    }

    std::size_t countOccurrences(const std::vector<std::string> &words,
                                 const std::string &word)
    {
        return static_cast<std::size_t>(
            std::count(words.begin(), words.end(), word));
    }
}

// -----------------------------------------------------------------------------
// Document
// -----------------------------------------------------------------------------

TEST(DocumentTest, StoresTitleAndContent)
{
    const Document document("article.txt", "Some document content.");

    EXPECT_EQ(document.getTitle(), "article.txt");
    EXPECT_EQ(document.getContent(), "Some document content.");
}

// -----------------------------------------------------------------------------
// DocumentCollection
// -----------------------------------------------------------------------------

TEST(DocumentCollectionTest, LoadsTxtFilesInAlphabeticalOrderAndIgnoresOtherFiles)
{
    TemporaryDirectory temporaryDirectory;
    const fs::path directory = temporaryDirectory.path();

    writeTextFile(directory / "b.txt", "Document B");
    writeTextFile(directory / "a.txt", "Document A");
    writeTextFile(directory / "ignore.md", "Not a text document");
    fs::create_directory(directory / "folder.txt");

    DocumentCollection collection;
    std::string errorMessage;

    ASSERT_TRUE(collection.loadFromDirectory(directory.string(), errorMessage))
        << errorMessage;

    ASSERT_EQ(collection.size(), 2U);
    EXPECT_EQ(collection.getDocuments()[0].getTitle(), "a.txt");
    EXPECT_EQ(collection.getDocuments()[0].getContent(), "Document A");
    EXPECT_EQ(collection.getDocuments()[1].getTitle(), "b.txt");
    EXPECT_EQ(collection.getDocuments()[1].getContent(), "Document B");
}

TEST(DocumentCollectionTest, FailedDirectoryLoadDoesNotDestroyExistingCollection)
{
    DocumentCollection collection;
    collection.addDocument(Document("saved.txt", "Existing content"));

    const fs::path missingDirectory =
        fs::temp_directory_path() / "this_directory_should_not_exist_for_search_tests";

    std::error_code ignoredError;
    fs::remove_all(missingDirectory, ignoredError);

    std::string errorMessage;
    EXPECT_FALSE(collection.loadFromDirectory(missingDirectory.string(), errorMessage));
    EXPECT_FALSE(errorMessage.empty());

    ASSERT_EQ(collection.size(), 1U);
    EXPECT_EQ(collection.getDocuments()[0].getTitle(), "saved.txt");
    EXPECT_EQ(collection.getDocuments()[0].getContent(), "Existing content");
}

TEST(DocumentCollectionTest, AppendsOnlyNewDocumentsAndKeepsExistingOrder)
{
    TemporaryDirectory temporaryDirectory;
    const fs::path directory = temporaryDirectory.path();

    writeTextFile(directory / "a.txt", "New A");
    writeTextFile(directory / "b.txt", "Replacement B must be ignored");
    writeTextFile(directory / "c.txt", "New C");

    DocumentCollection collection;
    collection.addDocument(Document("b.txt", "Original B"));

    std::size_t addedCount = 0;
    std::string errorMessage;

    ASSERT_TRUE(collection.appendFromDirectory(
        directory.string(), addedCount, errorMessage))
        << errorMessage;

    EXPECT_EQ(addedCount, 2U);
    ASSERT_EQ(collection.size(), 3U);

    EXPECT_EQ(collection.getDocuments()[0].getTitle(), "b.txt");
    EXPECT_EQ(collection.getDocuments()[0].getContent(), "Original B");
    EXPECT_EQ(collection.getDocuments()[1].getTitle(), "a.txt");
    EXPECT_EQ(collection.getDocuments()[2].getTitle(), "c.txt");
}

TEST(DocumentCollectionTest, ClearRemovesAllDocuments)
{
    DocumentCollection collection;
    collection.addDocument(Document("one.txt", "One"));
    collection.addDocument(Document("two.txt", "Two"));

    collection.clear();

    EXPECT_TRUE(collection.empty());
    EXPECT_EQ(collection.size(), 0U);
}

// -----------------------------------------------------------------------------
// Tokenizer + UDPipe lemmatization
// These integration tests require tools/udpipe/udpipe and both models in models/.
// Run them from the project root after ./scripts/install_udpipe.sh.
// -----------------------------------------------------------------------------

TEST(TokenizerTest, EmptyInputProducesNoTokens)
{
    Tokenizer tokenizer;
    std::vector<std::string> words;
    std::string errorMessage;

    ASSERT_TRUE(tokenizer.tokenize("", words, errorMessage)) << errorMessage;
    EXPECT_TRUE(words.empty());
    EXPECT_TRUE(errorMessage.empty());
}

TEST(TokenizerIntegrationTest, LemmatizesRussianAndEnglishInflections)
{
    Tokenizer tokenizer;
    std::vector<std::string> words;
    std::string errorMessage;

    const std::string text =
        "База базы базу базой. "
        "The system runs. "
        "The systems are running. "
        "Yesterday the system ran.";

    ASSERT_TRUE(tokenizer.tokenize(text, words, errorMessage)) << errorMessage;

    EXPECT_EQ(countOccurrences(words, "база"), 4U);
    EXPECT_EQ(countOccurrences(words, "system"), 2U);
    EXPECT_EQ(countOccurrences(words, "run"), 3U);
}

TEST(TokenizerIntegrationTest, BatchProcessingKeepsDocumentBoundaries)
{
    Tokenizer tokenizer;
    std::vector<std::vector<std::string>> documentsWords;
    std::string errorMessage;

    const std::vector<std::string> texts = {
        "Базы данных и база",
        "Databases and database"};

    ASSERT_TRUE(tokenizer.tokenizeMany(texts, documentsWords, errorMessage))
        << errorMessage;

    ASSERT_EQ(documentsWords.size(), 2U);
    EXPECT_EQ(countOccurrences(documentsWords[0], "база"), 2U);
    EXPECT_EQ(countOccurrences(documentsWords[1], "database"), 2U);
}

// -----------------------------------------------------------------------------
// Indexer
// -----------------------------------------------------------------------------

TEST(IndexerTest, EmptyCollectionProducesEmptyIndex)
{
    DocumentCollection collection;
    Tokenizer tokenizer;
    Indexer indexer;
    std::string errorMessage;

    ASSERT_TRUE(indexer.build(collection, tokenizer, errorMessage)) << errorMessage;

    EXPECT_EQ(indexer.getDocumentCount(), 0U);
    EXPECT_EQ(indexer.getVocabularySize(), 0U);
    EXPECT_EQ(indexer.getDocumentLength(0), 0U);
    EXPECT_DOUBLE_EQ(indexer.getDocumentVectorNorm(0), 0.0);
}

TEST(IndexerIntegrationTest, CombinesRussianWordFormsIntoOneIndexedTerm)
{
    DocumentCollection collection;
    collection.addDocument(Document("first.txt", "База базы базу"));
    collection.addDocument(Document("second.txt", "Базой"));

    Tokenizer tokenizer;
    Indexer indexer;
    std::string errorMessage;

    ASSERT_TRUE(indexer.build(collection, tokenizer, errorMessage)) << errorMessage;

    EXPECT_EQ(indexer.getDocumentCount(), 2U);
    EXPECT_EQ(indexer.getDocumentFrequency("база"), 2U);
    EXPECT_EQ(indexer.getTermFrequency("база", 0), 3U);
    EXPECT_EQ(indexer.getTermFrequency("база", 1), 1U);
    EXPECT_EQ(indexer.getDocumentLength(0), 3U);
    EXPECT_EQ(indexer.getDocumentLength(1), 1U);
    EXPECT_GT(indexer.getDocumentVectorNorm(0), 0.0);
    EXPECT_GT(indexer.getDocumentVectorNorm(1), 0.0);

    EXPECT_EQ(indexer.getTermFrequency("несуществующее", 0), 0U);
    EXPECT_TRUE(indexer.getPostings("несуществующее").empty());
}

TEST(IndexerTest, ClearResetsAllIndexData)
{
    DocumentCollection collection;
    collection.addDocument(Document("one.txt", ""));

    Tokenizer tokenizer;
    Indexer indexer;
    std::string errorMessage;

    ASSERT_TRUE(indexer.build(collection, tokenizer, errorMessage)) << errorMessage;
    indexer.clear();

    EXPECT_EQ(indexer.getDocumentCount(), 0U);
    EXPECT_EQ(indexer.getVocabularySize(), 0U);
    EXPECT_EQ(indexer.getDocumentLength(0), 0U);
    EXPECT_DOUBLE_EQ(indexer.getDocumentVectorNorm(0), 0.0);
}

// -----------------------------------------------------------------------------
// Ranker
// -----------------------------------------------------------------------------

TEST(RankerTest, SortsByCosineSimilarityAndUsesDocumentIdForTies)
{
    Ranker ranker;
    const double idf = std::log(3.0 / 2.0) + 1.0;

    SearchResult lowerRelevance;
    lowerRelevance.documentId = 2;
    lowerRelevance.documenctVectorNorm = 2.0 * idf;
    lowerRelevance.termFrequencies["database"] = 1;

    SearchResult higherRelevance;
    higherRelevance.documentId = 5;
    higherRelevance.documenctVectorNorm = idf;
    higherRelevance.termFrequencies["database"] = 1;

    SearchResult sameRelevanceEarlierId;
    sameRelevanceEarlierId.documentId = 1;
    sameRelevanceEarlierId.documenctVectorNorm = idf;
    sameRelevanceEarlierId.termFrequencies["database"] = 1;

    std::vector<SearchResult> results = {
        lowerRelevance,
        higherRelevance,
        sameRelevanceEarlierId};

    ranker.rank(results, {"database"}, 2, {{"database", 1}});

    ASSERT_EQ(results.size(), 3U);
    EXPECT_EQ(results[0].documentId, 1U);
    EXPECT_EQ(results[1].documentId, 5U);
    EXPECT_EQ(results[2].documentId, 2U);

    EXPECT_NEAR(results[0].relevanceScore, 1.0, 1e-12);
    EXPECT_NEAR(results[1].relevanceScore, 1.0, 1e-12);
    EXPECT_NEAR(results[2].relevanceScore, 0.5, 1e-12);
}

TEST(RankerTest, HandlesRepeatedQueryTermsAndZeroDocumentNorm)
{
    Ranker ranker;

    SearchResult matching;
    matching.documentId = 1;
    matching.documenctVectorNorm = 2.0;
    matching.termFrequencies["database"] = 2;

    SearchResult zeroNorm;
    zeroNorm.documentId = 2;
    zeroNorm.documenctVectorNorm = 0.0;
    zeroNorm.termFrequencies["database"] = 1;

    std::vector<SearchResult> results = {zeroNorm, matching};

    // N = 1, DF = 1, поэтому IDF = ln(2/2) + 1 = 1.
    ranker.rank(results, {"database", "database"}, 1, {{"database", 1}});

    ASSERT_EQ(results.size(), 2U);
    EXPECT_EQ(results[0].documentId, 1U);
    EXPECT_NEAR(results[0].relevanceScore, 1.0, 1e-12);
    EXPECT_EQ(results[1].documentId, 2U);
    EXPECT_DOUBLE_EQ(results[1].relevanceScore, 0.0);
}

// -----------------------------------------------------------------------------
// Database + SearchEngine integration
// -----------------------------------------------------------------------------

class DatabaseIntegrationTest : public ::testing::Test
{
protected:
    TemporaryDirectory temporaryDirectory_;
    Database database_;
    Tokenizer tokenizer_;
    DocumentCollection collection_;
    Indexer indexer_;
    std::string errorMessage_;

    void SetUp() override
    {
        const fs::path databasePath = temporaryDirectory_.path() / "test_search.db";

        ASSERT_TRUE(database_.open(databasePath.string(), errorMessage_))
            << errorMessage_;
        ASSERT_TRUE(database_.initialize(errorMessage_)) << errorMessage_;

        collection_.addDocument(
            Document("01_russian_base_forms.txt", "База базы базу"));
        collection_.addDocument(
            Document("02_russian_database.txt", "Работа с базой данных"));
        collection_.addDocument(
            Document("03_english_database.txt",
                     "The database runs. Databases are useful."));
        collection_.addDocument(
            Document("04_english_systems.txt",
                     "Database systems are running. The system ran."));

        ASSERT_TRUE(indexer_.build(collection_, tokenizer_, errorMessage_))
            << errorMessage_;
        ASSERT_TRUE(database_.save(collection_, indexer_, errorMessage_))
            << errorMessage_;
    }
};

TEST_F(DatabaseIntegrationTest, SavesAndLoadsDocumentsInTheSameOrder)
{
    DocumentCollection loadedCollection;

    ASSERT_TRUE(database_.loadDocuments(loadedCollection, errorMessage_))
        << errorMessage_;

    ASSERT_EQ(loadedCollection.size(), collection_.size());

    for (std::size_t i = 0; i < collection_.size(); ++i)
    {
        EXPECT_EQ(loadedCollection.getDocuments()[i].getTitle(),
                  collection_.getDocuments()[i].getTitle());
        EXPECT_EQ(loadedCollection.getDocuments()[i].getContent(),
                  collection_.getDocuments()[i].getContent());
    }
}

TEST_F(DatabaseIntegrationTest, SearchFindsRussianInflectedForms)
{
    SearchEngine searchEngine(tokenizer_, database_);
    std::vector<SearchResult> results;

    ASSERT_TRUE(searchEngine.search("БАЗОЙ", results, errorMessage_))
        << errorMessage_;

    ASSERT_EQ(results.size(), 2U);
    EXPECT_EQ(results[0].title, "01_russian_base_forms.txt");
    EXPECT_EQ(results[1].title, "02_russian_database.txt");
    EXPECT_GT(results[0].relevanceScore, results[1].relevanceScore);
}

TEST_F(DatabaseIntegrationTest, SearchFindsEnglishInflectedForms)
{
    SearchEngine searchEngine(tokenizer_, database_);
    std::vector<SearchResult> results;

    ASSERT_TRUE(searchEngine.search("databases", results, errorMessage_))
        << errorMessage_;

    ASSERT_EQ(results.size(), 2U);

    std::vector<std::string> foundTitles;
    for (const SearchResult &result : results)
    {
        foundTitles.push_back(result.title);
    }

    EXPECT_NE(std::find(foundTitles.begin(), foundTitles.end(),
                        "03_english_database.txt"),
              foundTitles.end());
    EXPECT_NE(std::find(foundTitles.begin(), foundTitles.end(),
                        "04_english_systems.txt"),
              foundTitles.end());
}

TEST_F(DatabaseIntegrationTest, AddingDocumentsAndRebuildingKeepsDatabaseOrder)
{
    DocumentCollection loadedCollection;
    ASSERT_TRUE(database_.loadDocuments(loadedCollection, errorMessage_))
        << errorMessage_;

    const fs::path incomingDirectory = temporaryDirectory_.path() / "incoming";
    fs::create_directories(incomingDirectory);

    // Этот файл совпадает по имени с существующим и должен быть пропущен.
    writeTextFile(incomingDirectory / "03_english_database.txt",
                  "Duplicate title must not replace the stored document");
    writeTextFile(incomingDirectory / "a_new_document.txt",
                  "Новый документ с базой данных");
    writeTextFile(incomingDirectory / "z_new_document.txt",
                  "Another new document about databases");

    std::size_t addedCount = 0;
    ASSERT_TRUE(loadedCollection.appendFromDirectory(
        incomingDirectory.string(), addedCount, errorMessage_))
        << errorMessage_;

    EXPECT_EQ(addedCount, 2U);
    ASSERT_EQ(loadedCollection.size(), 6U);

    // Повторная индексация выполняется для всей коллекции.
    Indexer rebuiltIndexer;
    ASSERT_TRUE(rebuiltIndexer.build(loadedCollection, tokenizer_, errorMessage_))
        << errorMessage_;
    ASSERT_TRUE(database_.save(loadedCollection, rebuiltIndexer, errorMessage_))
        << errorMessage_;

    DocumentCollection rebuiltCollection;
    ASSERT_TRUE(database_.loadDocuments(rebuiltCollection, errorMessage_))
        << errorMessage_;

    ASSERT_EQ(rebuiltCollection.size(), 6U);
    EXPECT_EQ(rebuiltCollection.getDocuments()[0].getTitle(),
              "01_russian_base_forms.txt");
    EXPECT_EQ(rebuiltCollection.getDocuments()[1].getTitle(),
              "02_russian_database.txt");
    EXPECT_EQ(rebuiltCollection.getDocuments()[2].getTitle(),
              "03_english_database.txt");
    EXPECT_EQ(rebuiltCollection.getDocuments()[3].getTitle(),
              "04_english_systems.txt");
    EXPECT_EQ(rebuiltCollection.getDocuments()[4].getTitle(),
              "a_new_document.txt");
    EXPECT_EQ(rebuiltCollection.getDocuments()[5].getTitle(),
              "z_new_document.txt");

    // Поиск должен находить документ, добавленный после первоначального создания БД.
    SearchEngine searchEngine(tokenizer_, database_);
    std::vector<SearchResult> results;
    ASSERT_TRUE(searchEngine.search("нового", results, errorMessage_))
        << errorMessage_;
    ASSERT_EQ(results.size(), 1U);
    EXPECT_EQ(results[0].title, "a_new_document.txt");
}

TEST_F(DatabaseIntegrationTest, ReturnsCorrectDocumentFrequency)
{
    std::size_t documentCount = 0;
    std::unordered_map<std::string, std::size_t> documentFrequencies;

    ASSERT_TRUE(database_.getRankingStatistics(
        {"база"}, documentCount, documentFrequencies, errorMessage_))
        << errorMessage_;

    EXPECT_EQ(documentCount, 4U);
    ASSERT_EQ(documentFrequencies.count("база"), 1U);
    EXPECT_EQ(documentFrequencies.at("база"), 2U);
}

TEST_F(DatabaseIntegrationTest, RejectsAnIndexBuiltForDifferentCollectionSize)
{
    Indexer emptyIndexer;

    EXPECT_FALSE(database_.save(collection_, emptyIndexer, errorMessage_));
    EXPECT_FALSE(errorMessage_.empty());

    std::vector<SearchResult> results;
    ASSERT_TRUE(database_.findDocumentsByTerms({"база"}, results, errorMessage_))
        << errorMessage_;
    EXPECT_EQ(results.size(), 2U);
}

TEST_F(DatabaseIntegrationTest, EmptyQueryReturnsNoResultsWithoutAnError)
{
    SearchEngine searchEngine(tokenizer_, database_);
    std::vector<SearchResult> results;

    ASSERT_TRUE(searchEngine.search("   !!!", results, errorMessage_))
        << errorMessage_;

    EXPECT_TRUE(results.empty());
    EXPECT_TRUE(errorMessage_.empty());
}
