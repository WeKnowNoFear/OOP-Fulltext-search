#include "Document.hpp"

#include <utility>

Document::Document(std::string title, std::string content)
    : title_(std::move(title)),
      content_(std::move(content))
{
}

const std::string &Document::getTitle() const noexcept
{
    return title_;
}

const std::string &Document::getContent() const noexcept
{
    return content_;
}