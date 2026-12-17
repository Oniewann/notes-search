#pragma once

#include "note_store.hpp"

#include <cstddef>
#include <iosfwd>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct SearchResult {
    int noteId = 0;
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
SearchQuery ParseSearchQuery(const std::string& iInput);

using SearchIndex = std::map<std::string, std::map<int, std::size_t>>;
using TermMatches = std::map<std::string, double>;

class ISearchStrategy {
public:
    virtual ~ISearchStrategy() = default;
    virtual TermMatches Match(const std::string& iTerm, const SearchIndex& iIndex) const = 0;
};

class SearchEngine {
public:
    static constexpr char CACHE_VERSION[] = "notes-index-v1";

    explicit SearchEngine(const NoteStore& iStore);

    // Обновляет или удаляет записи индекса для одной изменённой заметки.
    void RefreshNote(int iId);
    void RebuildIndex();
    void AddStrategy(std::unique_ptr<ISearchStrategy> ipStrategy);

    std::vector<SearchResult> Search(const std::string& iQuery, std::size_t iLimit = 10) const;
    std::vector<SearchResult> Search(const SearchQuery& iQuery, std::size_t iLimit = 10) const;
    std::size_t GetVocabularySize() const
    {
        return _postings.size();
    }

    // Кэш проверяется по содержимому хранилища и версии формата.
    // При несовпадении LoadIndex возвращает false, а старый индекс остаётся доступен.
    void SaveIndex(std::ostream& oOutput) const;
    bool LoadIndex(std::istream& iInput);

private:
    const NoteStore& _store;
    // Слово -> id заметки -> взвешенная частота.
    SearchIndex _postings;
    // id заметки -> слова, которые потребуется убрать при изменении.
    std::map<int, std::vector<std::string>> _documentTerms;
    std::vector<std::unique_ptr<ISearchStrategy>> _strategies;
};
