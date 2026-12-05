#pragma once

#include <string>

class Document
{
public:
    Document(std::string title, std::string content);
    const std::string &getTitle() const noexcept;
    const std::string &getContent() const noexcept;

private:
    std::string title_;
    std::string content_;
};