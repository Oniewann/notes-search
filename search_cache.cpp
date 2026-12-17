#include "search_engine.hpp"

#include <cstdint>
#include <istream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

std::string fingerprint(std::string_view data) {
    // FNV-1a, с фиксированной разрядностью для одинакового результата при следующем запуске.
    std::uint64_t hash = 14695981039346656037ull;
    for (unsigned char byte : data) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return std::to_string(hash);
}

std::string store_fingerprint(const NoteStore& store) {
    std::ostringstream data;
    store.save(data);
    return fingerprint(data.str());
}

}  // namespace

void SearchEngine::save_index(std::ostream& out) const {
    std::ostringstream data;
    for (const auto& posting : postings_) {
        for (const auto& doc : posting.second) {
            data << posting.first << '\t' << doc.first << '\t' << doc.second << '\n';
        }
    }

    const std::string payload = data.str();
    out << cache_version << '\n' << store_fingerprint(store_) << '\n' << fingerprint(payload) << '\n' << payload;
    if (!out) throw std::runtime_error("ошибка записи индекса");
}

bool SearchEngine::load_index(std::istream& in) {
    std::string version, source, checksum;
    if (!std::getline(in, version) || version != cache_version ||
        !std::getline(in, source) || source != store_fingerprint(store_) ||
        !std::getline(in, checksum)) {
        return false;
    }
    const std::string payload{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (in.bad() || checksum != fingerprint(payload)) return false;

    SearchIndex loaded;
    std::map<int, std::vector<std::string>> document_terms;
    std::istringstream data(payload);
    std::string line;
    while (std::getline(data, line)) {
        std::istringstream row(line);
        std::string term;
        int id = 0;
        std::size_t count = 0;
        if (!(row >> term >> id >> count) || !(row >> std::ws).eof() || count == 0 ||
            !store_.find(id) || !loaded[term].emplace(id, count).second) {
            return false;
        }
        document_terms[id].push_back(term);
    }

    postings_ = std::move(loaded);
    document_terms_ = std::move(document_terms);
    return true;
}
