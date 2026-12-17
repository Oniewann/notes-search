#include "search_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <utility>

#include "text_utils.hpp"

namespace {

constexpr std::size_t kTitleWeight = 3;
constexpr std::size_t kTagWeight = 2;
constexpr std::size_t kBodyWeight = 1;

constexpr double kExactMatch = 1.0;
constexpr double kPrefixMatch = 0.7;
constexpr double kFuzzyMatch = 0.5;
constexpr double kRelatedMatch = 0.35;

constexpr std::size_t kMinPrefixLength = 3;
constexpr std::size_t kMinFuzzyLength = 4;

class WordMatch final : public SearchStrategy {
public:
    TermMatches match(const std::string& term, const SearchIndex& index) const override {
        if (index.count(term)) return {{term, kExactMatch}};
        const std::u32string letters = text::decode_utf8(term);
        if (letters.size() < kMinPrefixLength) return {};

        TermMatches found;
        for (auto it = index.lower_bound(term);
             it != index.end() && it->first.compare(0, term.size(), term) == 0; ++it) {
            found.emplace(it->first, kPrefixMatch);
        }

        if (letters.size() >= kMinFuzzyLength) {
            for (const auto& entry : index) {
                if (!found.count(entry.first) && text::within_one_edit(letters, text::decode_utf8(entry.first))) {
                    found.emplace(entry.first, kFuzzyMatch);
                }
            }
        }
        return found;
    }
};

class RelatedWordMatch final : public SearchStrategy {
public:
    RelatedWordMatch() {
        add_group({"автомобиль", "авто", "машина"});
        add_group({"заметка", "запись"});
        add_group({"встреча", "совещание", "собрание"});
        add_group({"учёба", "обучение", "занятие"});
        add_group({"работа", "офис", "служба"});
        add_group({"задача", "задание", "дело"});
        add_group({"meeting", "conference", "gathering"});
        add_group({"task", "assignment", "todo"});
    }

    TermMatches match(const std::string& term, const SearchIndex& index) const override {
        TermMatches found;
        auto related = dictionary_.find(term);
        if (related != dictionary_.end()) {
            for (const std::string& word : related->second) {
                if (index.count(word)) found.emplace(word, kRelatedMatch);
            }
        }
        return found;
    }

private:
    void add_group(std::initializer_list<const char*> group) {
        std::set<std::string> terms;
        for (const char* word : group) {
            for (const auto& term : text::normalized_terms(word)) terms.insert(term);
        }
        for (const auto& term : terms) {
            auto& related = dictionary_[term];
            for (const auto& other : terms) {
                if (other != term) related.insert(other);
            }
        }
    }

    std::map<std::string, std::set<std::string>> dictionary_;
};

std::string normalize_tag(const std::string& tag) {
    const auto first = tag.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto end = tag.find_last_not_of(" \t\r\n");
    auto letters = text::decode_utf8(text::to_lower(tag.substr(first, end - first + 1)));
    std::replace(letters.begin(), letters.end(), U'ё', U'е');
    return text::encode_utf8(letters);
}

int parse_day(const std::string& date) {
    const auto invalid = [&date] {
        return std::invalid_argument("некорректная дата «" + date + "». Формат YYYY-MM-DD");
    };
    if (date.size() != 10 || date[4] != '-' || date[7] != '-' ||
        date.find_first_not_of("0123456789-") != std::string::npos ||
        date.find('-') != 4 || date.find('-', 5) != 7 || date.find('-', 8) != std::string::npos) {
        throw invalid();
    }
    const int year = std::stoi(date.substr(0, 4));
    const int month = std::stoi(date.substr(5, 2));
    const int day = std::stoi(date.substr(8, 2));
    constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year == 0 || month < 1 || month > 12 || day < 1) throw invalid();
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (day > days[month - 1] + (month == 2 && leap)) throw invalid();
    return year * 10000 + month * 100 + day;
}

bool contains_phrase(const std::string& field, const std::vector<std::string>& phrase) {
    const auto words = text::normalized_terms(field);
    return std::search(words.begin(), words.end(), phrase.begin(), phrase.end()) != words.end();
}

bool matches_filters(const Note& note, const std::string& tag, int from, int to,
                     const std::vector<std::vector<std::string>>& phrases) {
    if (!tag.empty() && std::none_of(note.tags.begin(), note.tags.end(), [&](const std::string& current) {
            return normalize_tag(current) == tag;
        })) {
        return false;
    }
    if (from != 0 || to != 0) {
        const std::tm* local = std::localtime(&note.created);
        if (!local) return false;
        const auto day = (static_cast<std::int64_t>(local->tm_year) + 1900) * 10000 +
                         (local->tm_mon + 1) * 100 + local->tm_mday;
        if ((from != 0 && day < from) || (to != 0 && day > to)) return false;
    }
    return std::all_of(phrases.begin(), phrases.end(), [&](const auto& phrase) {
        return contains_phrase(note.title, phrase) || contains_phrase(note.body, phrase) ||
               std::any_of(note.tags.begin(), note.tags.end(), [&](const std::string& current) {
                   return contains_phrase(current, phrase);
               });
    });
}

}  // namespace

SearchEngine::SearchEngine(const NoteStore& store) : store_(store) {
    add_strategy(std::make_unique<WordMatch>());
    add_strategy(std::make_unique<RelatedWordMatch>());
}

void SearchEngine::add_strategy(std::unique_ptr<SearchStrategy> strategy) {
    if (!strategy) throw std::invalid_argument("пустая стратегия поиска");
    strategies_.push_back(std::move(strategy));
}

void SearchEngine::refresh(int id) {
    const Note* note = store_.find(id);
    std::map<std::string, std::size_t> terms;
    if (note) {
        const auto count = [&terms](const std::string& field, std::size_t weight) {
            for (const auto& term : text::normalized_terms(field)) terms[term] += weight;
        };
        count(note->title, kTitleWeight);
        count(note->body, kBodyWeight);
        for (const auto& tag : note->tags) count(tag, kTagWeight);
    }

    auto previous = document_terms_.find(id);
    if (previous != document_terms_.end()) {
        for (const auto& term : previous->second) {
            auto posting = postings_.find(term);
            posting->second.erase(id);
            if (posting->second.empty()) postings_.erase(posting);
        }
        document_terms_.erase(previous);
    }

    if (note) {
        auto& current = document_terms_[id];
        current.reserve(terms.size());
        for (const auto& entry : terms) {
            postings_[entry.first][id] = entry.second;
            current.push_back(entry.first);
        }
    }
}

void SearchEngine::rebuild() {
    postings_.clear();
    document_terms_.clear();
    for (const auto& entry : store_.all()) refresh(entry.first);
}

std::vector<SearchResult> SearchEngine::search(const std::string& query, std::size_t limit) const {
    return search(parse_search_query(query), limit);
}

std::vector<SearchResult> SearchEngine::search(const SearchQuery& query, std::size_t limit) const {
    const int from = query.from.empty() ? 0 : parse_day(query.from);
    const int to = query.to.empty() ? 0 : parse_day(query.to);
    if (from != 0 && to != 0 && from > to) throw std::invalid_argument("начало периода позже конца");
    const auto tag = normalize_tag(query.tag);

    std::vector<std::vector<std::string>> phrases;
    std::set<std::string> query_terms;
    for (auto& term : text::normalized_terms(query.words)) query_terms.insert(std::move(term));
    for (const auto& phrase : query.phrases) {
        auto terms = text::normalized_terms(phrase);
        if (terms.empty()) throw std::invalid_argument("пустая поисковая фраза");
        query_terms.insert(terms.begin(), terms.end());
        phrases.push_back(std::move(terms));
    }

    TermMatches matched;
    for (const auto& term : query_terms) {
        for (const auto& strategy : strategies_) {
            for (const auto& entry : strategy->match(term, postings_)) {
                if (entry.second > 0) matched[entry.first] = std::max(matched[entry.first], entry.second);
            }
        }
    }

    std::map<int, double> scores;
    for (const auto& entry : matched) {
        const auto found = postings_.find(entry.first);
        if (found == postings_.end()) continue;
        const auto& docs = found->second;
        const double idf = std::log1p(static_cast<double>(store_.size()) / static_cast<double>(docs.size()));
        for (const auto& doc : docs) scores[doc.first] += entry.second * idf * doc.second;
    }
    if (query_terms.empty() && (!tag.empty() || from != 0 || to != 0)) {
        for (const auto& entry : store_.all()) scores.emplace(entry.first, 0.0);
    }

    std::vector<SearchResult> results;
    for (const auto& item : scores) {
        const Note* note = store_.find(item.first);
        if (note && matches_filters(*note, tag, from, to, phrases)) {
            results.push_back({item.first, item.second});
        }
    }
    std::sort(results.begin(), results.end(), [](const SearchResult& a, const SearchResult& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.note_id < b.note_id;
    });
    if (results.size() > limit) results.resize(limit);
    return results;
}
