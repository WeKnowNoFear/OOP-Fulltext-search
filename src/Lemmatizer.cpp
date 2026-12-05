#include "Lemmatizer.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{
    struct TemporaryFile
    {
        std::string path;
        int descriptor = -1;

        ~TemporaryFile()
        {
            if (descriptor >= 0)
            {
                ::close(descriptor);
            }
            if (!path.empty())
            {
                ::unlink(path.c_str());
            }
        }

        bool create(const char *prefix, std::string &errorMessage)
        {
            std::string pattern = std::string("/tmp/") + prefix + "XXXXXX";
            std::vector<char> buffer(pattern.begin(), pattern.end());
            buffer.push_back('\0');

            descriptor = ::mkstemp(buffer.data());
            if (descriptor < 0)
            {
                errorMessage = "Cannot create a temporary file: " +
                               std::string(std::strerror(errno));
                return false;
            }

            path = buffer.data();
            return true;
        }
    };

    std::string getEnvironmentValue(const char *name, const char *defaultValue)
    {
        const char *value = std::getenv(name);
        return value != nullptr && value[0] != '\0' ? value : defaultValue;
    }

    bool writeAll(int descriptor, const std::string &data, std::string &errorMessage)
    {
        std::size_t written = 0;

        while (written < data.size())
        {
            const ssize_t result = ::write(
                descriptor,
                data.data() + written,
                data.size() - written);

            if (result < 0)
            {
                if (errno == EINTR)
                {
                    continue;
                }

                errorMessage = "Cannot write a temporary file: " +
                               std::string(std::strerror(errno));
                return false;
            }

            written += static_cast<std::size_t>(result);
        }

        return true;
    }

    bool isWordId(const std::string &id)
    {
        // В CoNLL-U диапазоны многословных токенов (1-2)
        // и пустые узлы (1.1) не являются обычными словами.
        if (id.empty() || id.find('-') != std::string::npos ||
            id.find('.') != std::string::npos)
        {
            return false;
        }

        for (char character : id)
        {
            if (character < '0' || character > '9')
            {
                return false;
            }
        }

        return true;
    }

    bool parseConllu(const std::string &output,
                     const std::vector<std::string> &originalWords,
                     std::vector<std::string> &lemmas,
                     std::string &errorMessage)
    {
        std::istringstream stream(output);
        std::string line;
        lemmas.clear();

        while (std::getline(stream, line))
        {
            if (line.empty() || line[0] == '#')
            {
                continue;
            }

            const std::size_t firstTab = line.find('\t');
            if (firstTab == std::string::npos)
            {
                continue;
            }

            const std::string id = line.substr(0, firstTab);
            if (!isWordId(id))
            {
                continue;
            }

            const std::size_t secondTab = line.find('\t', firstTab + 1);
            if (secondTab == std::string::npos)
            {
                errorMessage = "UDPipe returned an invalid CoNLL-U row";
                return false;
            }

            const std::size_t thirdTab = line.find('\t', secondTab + 1);
            if (thirdTab == std::string::npos)
            {
                errorMessage = "UDPipe returned an invalid CoNLL-U row";
                return false;
            }

            std::string lemma = line.substr(secondTab + 1,
                                            thirdTab - secondTab - 1);

            const std::size_t wordIndex = lemmas.size();
            if (wordIndex >= originalWords.size())
            {
                errorMessage = "UDPipe returned more tokens than were supplied";
                return false;
            }

            // Для неизвестной формы оставляем исходное слово.
            if (lemma.empty() || lemma == "_" || lemma == "-")
            {
                lemma = originalWords[wordIndex];
            }

            lemmas.push_back(std::move(lemma));
        }

        if (lemmas.size() != originalWords.size())
        {
            errorMessage = "UDPipe returned " + std::to_string(lemmas.size()) +
                           " lemmas for " + std::to_string(originalWords.size()) +
                           " input words. Check the selected UDPipe model.";
            return false;
        }

        return true;
    }

    std::string languageName(LemmatizerLanguage language)
    {
        return language == LemmatizerLanguage::Russian ? "Russian" : "English";
    }

    std::string modelPath(LemmatizerLanguage language)
    {
        if (language == LemmatizerLanguage::Russian)
        {
            return getEnvironmentValue(
                "UDPIPE_RUSSIAN_MODEL",
                "models/russian-syntagrus-ud-2.5-191206.udpipe");
        }

        return getEnvironmentValue(
            "UDPIPE_ENGLISH_MODEL",
            "models/english-ewt-ud-2.5-191206.udpipe");
    }
}

bool Lemmatizer::lemmatize(const std::vector<std::string> &words,
                           const std::vector<std::size_t> &sentenceIds,
                           LemmatizerLanguage language,
                           std::vector<std::string> &lemmas,
                           std::string &errorMessage) const
{
    errorMessage.clear();
    lemmas.clear();

    if (words.empty())
    {
        return true;
    }

    if (words.size() != sentenceIds.size())
    {
        errorMessage = "Lemmatizer received inconsistent word and sentence arrays";
        return false;
    }

    const std::string executable = getEnvironmentValue(
        "UDPIPE_EXECUTABLE",
        "tools/udpipe/udpipe");
    const std::string selectedModel = modelPath(language);

    if (::access(selectedModel.c_str(), R_OK) != 0)
    {
        errorMessage = languageName(language) + " UDPipe model was not found: " +
                       selectedModel +
                       ". Run ./scripts/install_udpipe.sh or set the corresponding environment variable.";
        return false;
    }

    if (executable.find('/') != std::string::npos &&
        ::access(executable.c_str(), X_OK) != 0)
    {
        errorMessage = "UDPipe executable was not found or is not executable: " +
                       executable +
                       ". Run ./scripts/install_udpipe.sh or set UDPIPE_EXECUTABLE.";
        return false;
    }

    // UDPipe horizontal input format expects one sentence per line.
    // The tokenizer has already separated the words, so the model only
    // performs morphological tagging and lemmatization.
    std::ostringstream horizontalInput;
    std::size_t previousSentence = sentenceIds.front();
    bool firstWordInSentence = true;

    for (std::size_t i = 0; i < words.size(); ++i)
    {
        if (i > 0 && sentenceIds[i] != previousSentence)
        {
            horizontalInput << '\n';
            previousSentence = sentenceIds[i];
            firstWordInSentence = true;
        }

        if (!firstWordInSentence)
        {
            horizontalInput << ' ';
        }

        horizontalInput << words[i];
        firstWordInSentence = false;
    }
    horizontalInput << '\n';

    TemporaryFile inputFile;
    TemporaryFile outputFile;

    if (!inputFile.create("search_lemma_input_", errorMessage) ||
        !outputFile.create("search_lemma_output_", errorMessage))
    {
        return false;
    }

    if (!writeAll(inputFile.descriptor, horizontalInput.str(), errorMessage))
    {
        return false;
    }

    if (::close(inputFile.descriptor) != 0)
    {
        inputFile.descriptor = -1;
        errorMessage = "Cannot close the UDPipe input file: " +
                       std::string(std::strerror(errno));
        return false;
    }
    inputFile.descriptor = -1;

    const pid_t child = ::fork();
    if (child < 0)
    {
        errorMessage = "Cannot start UDPipe: " + std::string(std::strerror(errno));
        return false;
    }

    if (child == 0)
    {
        const int inputDescriptor = ::open(inputFile.path.c_str(), O_RDONLY);
        const int outputDescriptor = ::open(outputFile.path.c_str(), O_WRONLY | O_TRUNC);

        if (inputDescriptor < 0 || outputDescriptor < 0)
        {
            _exit(126);
        }

        if (::dup2(inputDescriptor, STDIN_FILENO) < 0 ||
            ::dup2(outputDescriptor, STDOUT_FILENO) < 0)
        {
            _exit(126);
        }

        ::close(inputDescriptor);
        ::close(outputDescriptor);

        std::vector<char *> arguments;
        arguments.push_back(const_cast<char *>(executable.c_str()));
        arguments.push_back(const_cast<char *>("--input=horizontal"));
        arguments.push_back(const_cast<char *>("--tag"));
        arguments.push_back(const_cast<char *>("--output=conllu"));
        arguments.push_back(const_cast<char *>(selectedModel.c_str()));
        arguments.push_back(nullptr);

        ::execvp(arguments[0], arguments.data());
        _exit(127);
    }

    int childStatus = 0;
    while (::waitpid(child, &childStatus, 0) < 0)
    {
        if (errno == EINTR)
        {
            continue;
        }

        errorMessage = "Cannot wait for UDPipe process: " +
                       std::string(std::strerror(errno));
        return false;
    }

    if (!WIFEXITED(childStatus) || WEXITSTATUS(childStatus) != 0)
    {
        if (WIFEXITED(childStatus) && WEXITSTATUS(childStatus) == 127)
        {
            errorMessage = "Cannot execute UDPipe: " + executable;
        }
        else
        {
            errorMessage = "UDPipe failed while lemmatizing " +
                           languageName(language) + " text (process status " +
                           std::to_string(childStatus) + ")";
        }
        return false;
    }

    std::ifstream outputStream(outputFile.path);
    if (!outputStream)
    {
        errorMessage = "Cannot read UDPipe output";
        return false;
    }

    std::ostringstream outputBuffer;
    outputBuffer << outputStream.rdbuf();

    return parseConllu(outputBuffer.str(), words, lemmas, errorMessage);
}
