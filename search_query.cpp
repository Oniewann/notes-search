#include "search_engine.hpp"

#include <iomanip>
#include <sstream>
#include <stdexcept>

#include "text_utils.hpp"

SearchQuery parse_search_query(const std::string& input) {
    SearchQuery query;
    std::istringstream in(input);
    while (in >> std::ws && in.peek() != std::char_traits<char>::eof()) {
        const bool quoted = in.peek() == '"';
        std::string word;
        if (!(in >> std::quoted(word))) throw std::invalid_argument("незакрытые кавычки в запросе");

        if (quoted) {
            if (text::tokenize(word).empty()) throw std::invalid_argument("пустая поисковая фраза");
            query.phrases.push_back(word);
        } else if (word.compare(0, 2, "--") == 0) {
            std::string* value = nullptr;
            if (word == "--tag") value = &query.tag;
            else if (word == "--from") value = &query.from;
            else if (word == "--to") value = &query.to;
            else throw std::invalid_argument("неизвестный фильтр " + word);

            if (!value->empty()) throw std::invalid_argument("фильтр " + word + " указан дважды");
            in >> std::ws;
            const bool quoted_value = in.peek() == '"';
            if (!(in >> std::quoted(*value)) || value->find_first_not_of(" \t\r\n") == std::string::npos ||
                (!quoted_value && value->compare(0, 2, "--") == 0)) {
                throw std::invalid_argument("укажите значение для " + word);
            }
        } else {
            if (!query.words.empty()) query.words += ' ';
            query.words += word;
        }
    }
    return query;
}
