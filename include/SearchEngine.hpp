#pragma once

#include <string>
#include <vector>

#include "Database.hpp"
#include "SearchResult.hpp"
#include "Tokenizer.hpp"
#include "Ranker.hpp"

class SearchEngine
{
public:
    SearchEngine(const Tokenizer &tokenizer, const Database &database);
    // выполнение поискового запроса
    bool search(const std::string &query, std::vector<SearchResult> &results, std::string &errorMessage) const;

private:
    const Tokenizer &tokenizer_;
    const Database &database_;
    Ranker ranker_;
};