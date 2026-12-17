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

constexpr std::string_view NEXT_ID_HEADER = "# next-id\t";
constexpr std::int64_t MAX_ID = std::numeric_limits<int>::max();

template <typename Int> Int ParseInteger(std::string_view iField, const char* ipFieldName)
{
    Int value = 0;
    const auto end = iField.data() + iField.size();
    const auto result = std::from_chars(iField.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end) {
        throw std::runtime_error(std::string("некорректное поле ") + ipFieldName);
    }
    return value;
}

std::string EscapeField(const std::string& iText)
{
    std::string out;
    for (char c : iText) {
        switch (c) {
            case '\\':
                out += "\\\\";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            default:
                out += c;
        }
    }
    return out;
}

std::string UnescapeField(const std::string& iText)
{
    std::string out;
    for (std::size_t i = 0; i < iText.size(); ++i) {
        if (iText[i] != '\\') {
            out += iText[i];
            continue;
        }
        if (++i == iText.size()) {
            throw std::runtime_error("обрыв escape-последовательности");
        }
        switch (iText[i]) {
            case '\\':
                out += '\\';
                break;
            case 't':
                out += '\t';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            default:
                throw std::runtime_error("неизвестная escape-последовательность");
        }
    }
    return out;
}

std::vector<std::string> SplitFields(const std::string& iText, char iSeparator)
{
    std::vector<std::string> parts;
    std::string cur;
    for (char c : iText) {
        if (c == iSeparator) {
            parts.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    parts.push_back(cur);
    return parts;
}

bool HasNonSpace(const std::string& iText)
{
    return std::any_of(iText.begin(), iText.end(),
                       [](char c) { return !std::isspace(static_cast<unsigned char>(c)); });
}

} // namespace

void NoteStore::Validate(const std::string& iTitle, const std::vector<std::string>& iTags)
{
    if (!HasNonSpace(iTitle)) {
        throw std::invalid_argument("заголовок заметки не может быть пустым");
    }
    for (const std::string& tag : iTags) {
        if (!HasNonSpace(tag)) {
            throw std::invalid_argument("пустой тег");
        }
        if (tag.find_first_of(",\t\r\n") != std::string::npos) {
            throw std::invalid_argument("тег не может содержать запятую или перевод строки: " + tag);
        }
    }
}

int NoteStore::Add(const std::string& iTitle, const std::string& iBody, const std::vector<std::string>& iTags,
                   std::time_t iCreated)
{
    Validate(iTitle, iTags);
    if (_nextId > MAX_ID) {
        throw std::overflow_error("закончились свободные id заметок");
    }
    const int id = static_cast<int>(_nextId);
    _notes.emplace(id, Note{id, iTitle, iBody, iTags, iCreated});
    ++_nextId;
    return id;
}

bool NoteStore::Update(int iId, const std::string& iTitle, const std::string& iBody,
                       const std::vector<std::string>& iTags)
{
    Validate(iTitle, iTags);
    auto it = _notes.find(iId);
    if (it == _notes.end()) {
        return false;
    }
    it->second = Note{iId, iTitle, iBody, iTags, it->second.created};
    return true;
}

bool NoteStore::Remove(int iId)
{
    return _notes.erase(iId) > 0;
}

const Note* NoteStore::Find(int iId) const
{
    auto it = _notes.find(iId);
    return it == _notes.end() ? nullptr : &it->second;
}

void NoteStore::Save(std::ostream& oOutput) const
{
    const std::int64_t maxId = _notes.empty() ? 0 : _notes.rbegin()->first;
    if (_nextId > maxId + 1) {
        oOutput << NEXT_ID_HEADER << _nextId << '\n';
    }
    for (const auto& entry : _notes) {
        const Note& n = entry.second;
        std::string tags;
        for (std::size_t i = 0; i < n.tags.size(); ++i) {
            if (i) {
                tags += ',';
            }
            tags += n.tags[i];
        }
        oOutput << n.id << '\t' << n.created << '\t' << EscapeField(n.title) << '\t' << EscapeField(tags)
                << '\t' << EscapeField(n.body) << '\n';
    }
    if (!oOutput) {
        throw std::runtime_error("ошибка записи заметок");
    }
}

void NoteStore::Load(std::istream& iInput)
{
    std::map<int, Note> loaded;
    std::int64_t savedNextId = 0;
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(iInput, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        try {
            if (lineNumber == 1 && line.compare(0, NEXT_ID_HEADER.size(), NEXT_ID_HEADER) == 0) {
                savedNextId = ParseInteger<std::int64_t>(std::string_view(line).substr(NEXT_ID_HEADER.size()),
                                                         "next-id");
                if (savedNextId < 1 || savedNextId > MAX_ID + 1) {
                    throw std::runtime_error("next-id вне допустимого диапазона");
                }
                continue;
            }
            std::vector<std::string> f = SplitFields(line, '\t');
            if (f.size() != 5) {
                throw std::runtime_error("ожидалось 5 полей, найдено " + std::to_string(f.size()));
            }
            Note n;
            n.id = ParseInteger<int>(f[0], "id");
            n.created = ParseInteger<std::time_t>(f[1], "created");
            n.title = UnescapeField(f[2]);
            std::string tags = UnescapeField(f[3]);
            if (!tags.empty()) {
                n.tags = SplitFields(tags, ',');
            }
            n.body = UnescapeField(f[4]);
            if (n.id <= 0) {
                throw std::runtime_error("id должен быть положительным");
            }
            Validate(n.title, n.tags);
            if (!loaded.emplace(n.id, std::move(n)).second) {
                throw std::runtime_error("повторяющийся id");
            }
        } catch (const std::exception& e) {
            throw std::runtime_error("строка " + std::to_string(lineNumber) + ": " + e.what());
        }
    }
    if (iInput.bad() || !iInput.eof()) {
        throw std::runtime_error("ошибка чтения заметок");
    }
    const std::int64_t maxId = loaded.empty() ? 0 : loaded.rbegin()->first;
    if (savedNextId != 0 && savedNextId <= maxId) {
        throw std::runtime_error("next-id уже занят");
    }
    _notes = std::move(loaded);
    _nextId = std::max(savedNextId, maxId + 1);
}
