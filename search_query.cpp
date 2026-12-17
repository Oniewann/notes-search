#include "search_engine.hpp"
#include "text_utils.hpp"

#include <iomanip>
#include <sstream>
#include <stdexcept>

SearchQuery ParseSearchQuery(const std::string& iInput)
{
    SearchQuery query;
    std::istringstream in(iInput);
    while (in >> std::ws && in.peek() != std::char_traits<char>::eof()) {
        const bool quoted = in.peek() == '"';
        std::string word;
        if (!(in >> std::quoted(word))) {
            throw std::invalid_argument("незакрытые кавычки в запросе");
        }

        if (quoted) {
            if (text::Tokenize(word).empty()) {
                throw std::invalid_argument("пустая поисковая фраза");
            }
            query.phrases.push_back(word);
        } else if (word.compare(0, 2, "--") == 0) {
            std::string* pValue = nullptr;
            if (word == "--tag") {
                pValue = &query.tag;
            } else if (word == "--from") {
                pValue = &query.from;
            } else if (word == "--to") {
                pValue = &query.to;
            } else {
                throw std::invalid_argument("неизвестный фильтр " + word);
            }

            if (!pValue->empty()) {
                throw std::invalid_argument("фильтр " + word + " указан дважды");
            }
            in >> std::ws;
            const bool quotedValue = in.peek() == '"';
            if (!(in >> std::quoted(*pValue)) || pValue->find_first_not_of(" \t\r\n") == std::string::npos ||
                (!quotedValue && pValue->compare(0, 2, "--") == 0)) {
                throw std::invalid_argument("укажите значение для " + word);
            }
        } else {
            if (!query.words.empty()) {
                query.words += ' ';
            }
            query.words += word;
        }
    }
    return query;
}
