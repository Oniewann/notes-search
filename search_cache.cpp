#include "search_engine.hpp"

#include <cstdint>
#include <istream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

std::string ComputeFingerprint(std::string_view iData)
{
    // FNV-1a, с фиксированной разрядностью для одинакового результата при следующем запуске.
    std::uint64_t hash = 14695981039346656037ull;
    for (unsigned char byte : iData) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return std::to_string(hash);
}

std::string ComputeStoreFingerprint(const NoteStore& iStore)
{
    std::ostringstream data;
    iStore.Save(data);
    return ComputeFingerprint(data.str());
}

} // namespace

void SearchEngine::SaveIndex(std::ostream& oOutput) const
{
    std::ostringstream data;
    for (const auto& posting : _postings) {
        for (const auto& doc : posting.second) {
            data << posting.first << '\t' << doc.first << '\t' << doc.second << '\n';
        }
    }

    const std::string payload = data.str();
    oOutput << CACHE_VERSION << '\n'
            << ComputeStoreFingerprint(_store) << '\n'
            << ComputeFingerprint(payload) << '\n'
            << payload;
    if (!oOutput) {
        throw std::runtime_error("ошибка записи индекса");
    }
}

bool SearchEngine::LoadIndex(std::istream& iInput)
{
    std::string version, source, checksum;
    if (!std::getline(iInput, version) || version != CACHE_VERSION || !std::getline(iInput, source) ||
        source != ComputeStoreFingerprint(_store) || !std::getline(iInput, checksum)) {
        return false;
    }
    const std::string payload{std::istreambuf_iterator<char>(iInput), std::istreambuf_iterator<char>()};
    if (iInput.bad() || checksum != ComputeFingerprint(payload)) {
        return false;
    }

    SearchIndex loaded;
    std::map<int, std::vector<std::string>> documentTerms;
    std::istringstream data(payload);
    std::string line;
    while (std::getline(data, line)) {
        std::istringstream row(line);
        std::string term;
        int id = 0;
        std::size_t count = 0;
        if (!(row >> term >> id >> count) || !(row >> std::ws).eof() || count == 0 || !_store.Find(id) ||
            !loaded[term].emplace(id, count).second) {
            return false;
        }
        documentTerms[id].push_back(term);
    }

    _postings = std::move(loaded);
    _documentTerms = std::move(documentTerms);
    return true;
}
