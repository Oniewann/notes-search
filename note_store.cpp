#include "note_store.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <istream>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

constexpr std::string_view kNextIdHeader = "# next-id\t";
constexpr std::int64_t kMaxId = std::numeric_limits<int>::max();

template <typename Int>
Int parse_integer(std::string_view field, const char* name) {
    Int value = 0;
    const auto end = field.data() + field.size();
    const auto result = std::from_chars(field.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end) {
        throw std::runtime_error(std::string("некорректное поле ") + name);
    }
    return value;
}

std::string escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default: out += c;
        }
    }
    return out;
}

std::string unescape(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\') {
            out += s[i];
            continue;
        }
        if (++i == s.size()) throw std::runtime_error("обрыв escape-последовательности");
        switch (s[i]) {
            case '\\': out += '\\'; break;
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            default: throw std::runtime_error("неизвестная escape-последовательность");
        }
    }
    return out;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> parts;
    std::string cur;
    for (char c : s) {
        if (c == sep) {
            parts.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    parts.push_back(cur);
    return parts;
}

bool has_non_space(const std::string& s) {
    return std::any_of(s.begin(), s.end(), [](char c) { return !std::isspace(static_cast<unsigned char>(c)); });
}

}  // namespace

void NoteStore::validate(const std::string& title, const std::vector<std::string>& tags) {
    if (!has_non_space(title)) throw std::invalid_argument("заголовок заметки не может быть пустым");
    for (const std::string& tag : tags) {
        if (!has_non_space(tag)) throw std::invalid_argument("пустой тег");
        if (tag.find_first_of(",\t\r\n") != std::string::npos) {
            throw std::invalid_argument("тег не может содержать запятую или перевод строки: " + tag);
        }
    }
}

int NoteStore::add(const std::string& title, const std::string& body, const std::vector<std::string>& tags,
                   std::time_t created) {
    validate(title, tags);
    if (next_id_ > kMaxId) throw std::overflow_error("закончились свободные id заметок");
    const int id = static_cast<int>(next_id_);
    notes_.emplace(id, Note{id, title, body, tags, created});
    ++next_id_;
    return id;
}

bool NoteStore::update(int id, const std::string& title, const std::string& body,
                       const std::vector<std::string>& tags) {
    validate(title, tags);
    auto it = notes_.find(id);
    if (it == notes_.end()) return false;
    it->second = Note{id, title, body, tags, it->second.created};
    return true;
}

bool NoteStore::remove(int id) { return notes_.erase(id) > 0; }

const Note* NoteStore::find(int id) const {
    auto it = notes_.find(id);
    return it == notes_.end() ? nullptr : &it->second;
}

void NoteStore::save(std::ostream& out) const {
    const std::int64_t max_id = notes_.empty() ? 0 : notes_.rbegin()->first;
    if (next_id_ > max_id + 1) out << kNextIdHeader << next_id_ << '\n';
    for (const auto& entry : notes_) {
        const Note& n = entry.second;
        std::string tags;
        for (std::size_t i = 0; i < n.tags.size(); ++i) {
            if (i) tags += ',';
            tags += n.tags[i];
        }
        out << n.id << '\t' << n.created << '\t' << escape(n.title) << '\t' << escape(tags) << '\t'
            << escape(n.body) << '\n';
    }
    if (!out) throw std::runtime_error("ошибка записи заметок");
}

void NoteStore::load(std::istream& in) {
    std::map<int, Note> loaded;
    std::int64_t saved_next_id = 0;
    std::string line;
    std::size_t line_no = 0;
    while (std::getline(in, line)) {
        ++line_no;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        try {
            if (line_no == 1 && line.compare(0, kNextIdHeader.size(), kNextIdHeader) == 0) {
                saved_next_id = parse_integer<std::int64_t>(std::string_view(line).substr(kNextIdHeader.size()),
                                                           "next-id");
                if (saved_next_id < 1 || saved_next_id > kMaxId + 1) {
                    throw std::runtime_error("next-id вне допустимого диапазона");
                }
                continue;
            }
            std::vector<std::string> f = split(line, '\t');
            if (f.size() != 5) throw std::runtime_error("ожидалось 5 полей, найдено " + std::to_string(f.size()));
            Note n;
            n.id = parse_integer<int>(f[0], "id");
            n.created = parse_integer<std::time_t>(f[1], "created");
            n.title = unescape(f[2]);
            std::string tags = unescape(f[3]);
            if (!tags.empty()) n.tags = split(tags, ',');
            n.body = unescape(f[4]);
            if (n.id <= 0) throw std::runtime_error("id должен быть положительным");
            validate(n.title, n.tags);
            if (!loaded.emplace(n.id, std::move(n)).second) throw std::runtime_error("повторяющийся id");
        } catch (const std::exception& e) {
            throw std::runtime_error("строка " + std::to_string(line_no) + ": " + e.what());
        }
    }
    if (in.bad() || !in.eof()) throw std::runtime_error("ошибка чтения заметок");
    const std::int64_t max_id = loaded.empty() ? 0 : loaded.rbegin()->first;
    if (saved_next_id != 0 && saved_next_id <= max_id) throw std::runtime_error("next-id уже занят");
    notes_ = std::move(loaded);
    next_id_ = std::max(saved_next_id, max_id + 1);
}
