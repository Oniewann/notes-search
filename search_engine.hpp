#pragma once

#include <cstddef>
#include <iosfwd>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "note_store.hpp"

struct SearchResult {
    int note_id = 0;
    double score = 0.0;
};

struct SearchQuery {
    std::string words;
    std::vector<std::string> phrases;
    std::string tag;
    std::string from;
    std::string to;
};

// Разбирает запрос консоли, включая кавычки и фильтры --tag, --from и --to.
SearchQuery parse_search_query(const std::string& input);

using SearchIndex = std::map<std::string, std::map<int, std::size_t>>;
using TermMatches = std::map<std::string, double>;

class SearchStrategy {
public:
    virtual ~SearchStrategy() = default;
    virtual TermMatches match(const std::string& term, const SearchIndex& index) const = 0;
};

class SearchEngine {
public:
    static constexpr char cache_version[] = "notes-index-v1";

    explicit SearchEngine(const NoteStore& store);

    // Обновляет или удаляет записи индекса для одной изменённой заметки.
    void refresh(int id);
    void rebuild();
    void add_strategy(std::unique_ptr<SearchStrategy> strategy);

    std::vector<SearchResult> search(const std::string& query, std::size_t limit = 10) const;
    std::vector<SearchResult> search(const SearchQuery& query, std::size_t limit = 10) const;
    std::size_t vocabulary_size() const { return postings_.size(); }

    // Кэш проверяется по содержимому хранилища и версии формата.
    // При несовпадении load_index возвращает false, а старый индекс остаётся доступен.
    void save_index(std::ostream& out) const;
    bool load_index(std::istream& in);

private:
    const NoteStore& store_;
    // Слово -> id заметки -> взвешенная частота.
    SearchIndex postings_;
    // id заметки -> слова, которые потребуется убрать при изменении.
    std::map<int, std::vector<std::string>> document_terms_;
    std::vector<std::unique_ptr<SearchStrategy>> strategies_;
};
