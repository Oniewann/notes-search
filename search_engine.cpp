#include "search_engine.hpp"
#include "text_utils.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <utility>

namespace {

constexpr std::size_t TITLE_WEIGHT = 3;
constexpr std::size_t TAG_WEIGHT = 2;
constexpr std::size_t BODY_WEIGHT = 1;

constexpr double EXACT_MATCH_WEIGHT = 1.0;
constexpr double PREFIX_MATCH_WEIGHT = 0.7;
constexpr double FUZZY_MATCH_WEIGHT = 0.5;
constexpr double RELATED_MATCH_WEIGHT = 0.35;

constexpr std::size_t MIN_PREFIX_LENGTH = 3;
constexpr std::size_t MIN_FUZZY_LENGTH = 4;

class WordMatch final : public ISearchStrategy {
public:
    TermMatches Match(const std::string& iTerm, const SearchIndex& iIndex) const override
    {
        if (iIndex.count(iTerm)) {
            return {{iTerm, EXACT_MATCH_WEIGHT}};
        }
        const std::u32string letters = text::DecodeUtf8(iTerm);
        if (letters.size() < MIN_PREFIX_LENGTH) {
            return {};
        }

        TermMatches found;
        for (auto it = iIndex.lower_bound(iTerm);
             it != iIndex.end() && it->first.compare(0, iTerm.size(), iTerm) == 0; ++it) {
            found.emplace(it->first, PREFIX_MATCH_WEIGHT);
        }

        if (letters.size() >= MIN_FUZZY_LENGTH) {
            for (const auto& entry : iIndex) {
                if (!found.count(entry.first) &&
                    text::IsWithinOneEdit(letters, text::DecodeUtf8(entry.first))) {
                    found.emplace(entry.first, FUZZY_MATCH_WEIGHT);
                }
            }
        }
        return found;
    }
};

class RelatedWordMatch final : public ISearchStrategy {
public:
    RelatedWordMatch()
    {
        AddGroup({"автомобиль", "авто", "машина"});
        AddGroup({"заметка", "запись"});
        AddGroup({"встреча", "совещание", "собрание"});
        AddGroup({"учёба", "обучение", "занятие"});
        AddGroup({"работа", "офис", "служба"});
        AddGroup({"задача", "задание", "дело"});
        AddGroup({"meeting", "conference", "gathering"});
        AddGroup({"task", "assignment", "todo"});
    }

    TermMatches Match(const std::string& iTerm, const SearchIndex& iIndex) const override
    {
        TermMatches found;
        auto related = _dictionary.find(iTerm);
        if (related != _dictionary.end()) {
            for (const std::string& word : related->second) {
                if (iIndex.count(word)) {
                    found.emplace(word, RELATED_MATCH_WEIGHT);
                }
            }
        }
        return found;
    }

private:
    void AddGroup(std::initializer_list<const char*> iGroup)
    {
        std::set<std::string> terms;
        for (const char* pWord : iGroup) {
            for (const auto& term : text::GetNormalizedTerms(pWord)) {
                terms.insert(term);
            }
        }
        for (const auto& term : terms) {
            auto& related = _dictionary[term];
            for (const auto& other : terms) {
                if (other != term) {
                    related.insert(other);
                }
            }
        }
    }

    std::map<std::string, std::set<std::string>> _dictionary;
};

std::string NormalizeTag(const std::string& iTag)
{
    const auto first = iTag.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto end = iTag.find_last_not_of(" \t\r\n");
    auto letters = text::DecodeUtf8(text::ToLower(iTag.substr(first, end - first + 1)));
    std::replace(letters.begin(), letters.end(), U'ё', U'е');
    return text::EncodeUtf8(letters);
}

int ParseDay(const std::string& iDate)
{
    const auto invalid = [&iDate] {
        return std::invalid_argument("некорректная дата «" + iDate + "». Формат YYYY-MM-DD");
    };
    if (iDate.size() != 10 || iDate[4] != '-' || iDate[7] != '-' ||
        iDate.find_first_not_of("0123456789-") != std::string::npos || iDate.find('-') != 4 ||
        iDate.find('-', 5) != 7 || iDate.find('-', 8) != std::string::npos) {
        throw invalid();
    }
    const int year = std::stoi(iDate.substr(0, 4));
    const int month = std::stoi(iDate.substr(5, 2));
    const int day = std::stoi(iDate.substr(8, 2));
    constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year == 0 || month < 1 || month > 12 || day < 1) {
        throw invalid();
    }
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (day > days[month - 1] + (month == 2 && leap)) {
        throw invalid();
    }
    return year * 10000 + month * 100 + day;
}

bool ContainsPhrase(const std::string& iField, const std::vector<std::string>& iPhrase)
{
    const auto words = text::GetNormalizedTerms(iField);
    return std::search(words.begin(), words.end(), iPhrase.begin(), iPhrase.end()) != words.end();
}

bool MatchesFilters(const Note& iNote, const std::string& iTag, int iFrom, int iTo,
                    const std::vector<std::vector<std::string>>& iPhrases)
{
    if (!iTag.empty() && std::none_of(iNote.tags.begin(), iNote.tags.end(), [&](const std::string& current) {
            return NormalizeTag(current) == iTag;
        })) {
        return false;
    }
    if (iFrom != 0 || iTo != 0) {
        const std::tm* pLocal = std::localtime(&iNote.created);
        if (!pLocal) {
            return false;
        }
        const auto day = (static_cast<std::int64_t>(pLocal->tm_year) + 1900) * 10000 +
                         (pLocal->tm_mon + 1) * 100 + pLocal->tm_mday;
        if ((iFrom != 0 && day < iFrom) || (iTo != 0 && day > iTo)) {
            return false;
        }
    }
    return std::all_of(iPhrases.begin(), iPhrases.end(), [&](const auto& phrase) {
        return ContainsPhrase(iNote.title, phrase) || ContainsPhrase(iNote.body, phrase) ||
               std::any_of(iNote.tags.begin(), iNote.tags.end(),
                           [&](const std::string& current) { return ContainsPhrase(current, phrase); });
    });
}

} // namespace

SearchEngine::SearchEngine(const NoteStore& iStore) : _store(iStore)
{
    AddStrategy(std::make_unique<WordMatch>());
    AddStrategy(std::make_unique<RelatedWordMatch>());
}

void SearchEngine::AddStrategy(std::unique_ptr<ISearchStrategy> ipStrategy)
{
    if (!ipStrategy) {
        throw std::invalid_argument("пустая стратегия поиска");
    }
    _strategies.push_back(std::move(ipStrategy));
}

void SearchEngine::RefreshNote(int iId)
{
    const Note* pNote = _store.Find(iId);
    std::map<std::string, std::size_t> terms;
    if (pNote) {
        const auto count = [&terms](const std::string& field, std::size_t weight) {
            for (const auto& term : text::GetNormalizedTerms(field)) {
                terms[term] += weight;
            }
        };
        count(pNote->title, TITLE_WEIGHT);
        count(pNote->body, BODY_WEIGHT);
        for (const auto& tag : pNote->tags) {
            count(tag, TAG_WEIGHT);
        }
    }

    auto previous = _documentTerms.find(iId);
    if (previous != _documentTerms.end()) {
        for (const auto& term : previous->second) {
            auto posting = _postings.find(term);
            posting->second.erase(iId);
            if (posting->second.empty()) {
                _postings.erase(posting);
            }
        }
        _documentTerms.erase(previous);
    }

    if (pNote) {
        auto& current = _documentTerms[iId];
        current.reserve(terms.size());
        for (const auto& entry : terms) {
            _postings[entry.first][iId] = entry.second;
            current.push_back(entry.first);
        }
    }
}

void SearchEngine::RebuildIndex()
{
    _postings.clear();
    _documentTerms.clear();
    for (const auto& entry : _store.GetAll()) {
        RefreshNote(entry.first);
    }
}

std::vector<SearchResult> SearchEngine::Search(const std::string& iQuery, std::size_t iLimit) const
{
    return Search(ParseSearchQuery(iQuery), iLimit);
}

std::vector<SearchResult> SearchEngine::Search(const SearchQuery& iQuery, std::size_t iLimit) const
{
    const int from = iQuery.from.empty() ? 0 : ParseDay(iQuery.from);
    const int to = iQuery.to.empty() ? 0 : ParseDay(iQuery.to);
    if (from != 0 && to != 0 && from > to) {
        throw std::invalid_argument("начало периода позже конца");
    }
    const auto tag = NormalizeTag(iQuery.tag);

    std::vector<std::vector<std::string>> phrases;
    std::set<std::string> queryTerms;
    for (auto& term : text::GetNormalizedTerms(iQuery.words)) {
        queryTerms.insert(std::move(term));
    }
    for (const auto& phrase : iQuery.phrases) {
        auto terms = text::GetNormalizedTerms(phrase);
        if (terms.empty()) {
            throw std::invalid_argument("пустая поисковая фраза");
        }
        queryTerms.insert(terms.begin(), terms.end());
        phrases.push_back(std::move(terms));
    }

    const bool hasFilters = !tag.empty() || from != 0 || to != 0 || !phrases.empty();
    SearchIndex filteredIndex;
    std::map<int, double> scores;
    if (hasFilters) {
        for (const auto& [id, note] : _store.GetAll()) {
            if (!MatchesFilters(note, tag, from, to, phrases)) {
                continue;
            }
            if (queryTerms.empty()) {
                scores.emplace(id, 0.0);
                continue;
            }
            const auto document = _documentTerms.find(id);
            if (document != _documentTerms.end()) {
                for (const auto& term : document->second) {
                    filteredIndex[term].emplace(id, _postings.at(term).at(id));
                }
            }
        }
    }

    // Точное совпадение ограничивает подбор похожих слов только среди подходящих заметок.
    const SearchIndex& candidates = hasFilters ? filteredIndex : _postings;
    TermMatches matched;
    for (const auto& term : queryTerms) {
        for (const auto& strategy : _strategies) {
            for (const auto& entry : strategy->Match(term, candidates)) {
                if (entry.second > 0) {
                    matched[entry.first] = std::max(matched[entry.first], entry.second);
                }
            }
        }
    }

    for (const auto& entry : matched) {
        const auto found = candidates.find(entry.first);
        if (found == candidates.end()) {
            continue;
        }
        const auto documentFrequency = _postings.at(entry.first).size();
        const double idf =
            std::log1p(static_cast<double>(_store.GetSize()) / static_cast<double>(documentFrequency));
        for (const auto& doc : found->second) {
            scores[doc.first] += entry.second * idf * doc.second;
        }
    }

    std::vector<SearchResult> results;
    for (const auto& item : scores) {
        if (_store.Find(item.first)) {
            results.push_back({item.first, item.second});
        }
    }
    std::sort(results.begin(), results.end(), [](const SearchResult& a, const SearchResult& b) {
        if (a.score != b.score) {
            return a.score > b.score;
        }
        return a.noteId < b.noteId;
    });
    if (results.size() > iLimit) {
        results.resize(iLimit);
    }
    return results;
}
