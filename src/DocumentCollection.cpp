#include "DocumentCollection.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include <unordered_set>

namespace fs = std::filesystem;

namespace
{
    // проверяет имеет ли файл расширение .txt
    bool isTextFile(const fs::path &path)
    {
        std::string extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char ch)
                       { return static_cast<char>(std::tolower(ch)); });
        return extension == ".txt";
    }
}

bool DocumentCollection::loadFromDirectory(const std::string &directoryPath, std::string &errorMessage)
{
    errorMessage.clear();
    const fs::path directory(directoryPath);
    std::error_code ec;

    // проверяем существование директории
    if (!fs::exists(directory, ec))
    {
        if (ec)
        {
            errorMessage = "Cannot access directory: " + ec.message();
        }
        else
        {
            errorMessage = "Directory does not exist: " + directoryPath;
        }
        return false;
    }
    // проверяе что указанный путь явлется директорией
    if (!fs::is_directory(directory, ec))
    {
        if (ec)
        {
            errorMessage = "Cannot check directory: " + ec.message();
        }
        else
        {
            errorMessage = "Path is not a directory: " + directoryPath;
        }
        return false;
    }

    // собираеи пути ко всем txt файлам
    std::vector<fs::path> filePaths;
    fs::directory_iterator end;

    for (fs::directory_iterator it(directory, ec); !ec && it != end; it.increment(ec))
    {
        std::error_code entryError;
        const bool regularFile = it->is_regular_file(entryError);
        if (entryError)
        {
            errorMessage = "Cannot inspect file: " + entryError.message();
            return false;
        }

        if (regularFile && isTextFile(it->path()))
        {
            filePaths.push_back(it->path());
        }
    }

    if (ec)
    {
        errorMessage = "Cannot read directory: " + ec.message();
        return false;
    }

    // сортируем файлы по имени для предсказуемого порядка загрузки
    std::sort(filePaths.begin(), filePaths.end(), [](const fs::path &lhs, const fs::path &rhs)
              { return lhs.filename().string() < rhs.filename().string(); });

    // временно храним новые документы
    // текущая коллекция изменится только после успешной загрузки
    std::vector<Document> loadedDocuments;

    for (const fs::path &filePath : filePaths)
    {
        std::ifstream file(filePath, std::ios::binary);

        if (!file.is_open())
        {
            errorMessage = "Cannot open file: " + filePath.string();
            return false;
        }
        // считываем содержимое файла в строку
        std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (file.bad())
        {
            errorMessage = "Error while reading file: " + filePath.string();
            return false;
        }
        // создаем документ и добавялем его во временную коллекцию
        loadedDocuments.emplace_back(filePath.filename().string(), std::move(content));
    }

    // успешная загрузка
    documents_ = std::move(loadedDocuments);
    return true;
}

bool DocumentCollection::appendFromDirectory(const std::string &directoryPath, std::size_t &addedCount, std::string &errorMessage)
{
    addedCount = 0;

    // Временно загружаем документы из новой директории.
    DocumentCollection incoming;

    if (!incoming.loadFromDirectory(directoryPath, errorMessage))
    {
        return false;
    }

    // Собираем названия уже существующих документов.
    std::unordered_set<std::string> existingTitles;

    existingTitles.reserve(documents_.size() + incoming.size());

    for (const Document &document : documents_)
    {
        existingTitles.insert(document.getTitle());
    }

    // Добавляем только документы с новыми именами.
    for (const Document &document : incoming.getDocuments())
    {
        if (existingTitles.insert(document.getTitle()).second)
        {
            documents_.push_back(document);
            ++addedCount;
        }
    }

    return true;
}

void DocumentCollection::addDocument(Document document)
{
    documents_.push_back(std::move(document));
}

const std::vector<Document> &DocumentCollection::getDocuments() const noexcept
{
    return documents_;
}

std::size_t DocumentCollection::size() const noexcept
{
    return documents_.size();
}

bool DocumentCollection::empty() const noexcept
{
    return documents_.empty();
}

void DocumentCollection::clear() noexcept
{
    return documents_.clear();
}
