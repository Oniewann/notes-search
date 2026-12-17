#include "note_files.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <sys/file.h>
#include <system_error>
#include <unistd.h>

namespace files {

namespace fs = std::filesystem;

namespace {

class DirectoryLock {
public:
    explicit DirectoryLock(const fs::path& iPath)
    {
        _descriptor = ::open(iPath.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (_descriptor == -1) {
            throw std::system_error(errno, std::generic_category(), iPath.string());
        }
        if (::flock(_descriptor, LOCK_EX | LOCK_NB) == -1) {
            const int error = errno;
            ::close(_descriptor);
            throw std::system_error(error, std::generic_category(),
                                    "не удалось занять каталог " + iPath.string());
        }
    }

    ~DirectoryLock()
    {
        ::close(_descriptor);
    }
    DirectoryLock(const DirectoryLock&) = delete;
    DirectoryLock& operator=(const DirectoryLock&) = delete;

private:
    int _descriptor;
};

std::string SerializeStore(const NoteStore& iStore)
{
    std::ostringstream data;
    iStore.Save(data);
    return data.str();
}

template <typename Write> void SaveAtomically(const fs::path& iPath, Write iWrite)
{
    std::ostringstream data;
    iWrite(data);
    const std::string contents = data.str();
    std::string tempPath = iPath.string() + ".XXXXXX";
    const int fd = mkstemp(tempPath.data());
    if (fd == -1) {
        throw std::system_error(errno, std::generic_category(), iPath.string());
    }

    try {
        std::FILE* pFile = ::fdopen(fd, "wb");
        if (!pFile) {
            const int error = errno;
            ::close(fd);
            throw std::system_error(error, std::generic_category(), tempPath);
        }
        const auto written = std::fwrite(contents.data(), 1, contents.size(), pFile);
        const int result = std::fclose(pFile);
        if (written != contents.size() || result != 0) {
            throw std::runtime_error("не удалось записать " + iPath.string());
        }

        const auto status = fs::symlink_status(iPath);
        if (fs::is_regular_file(status)) {
            fs::permissions(tempPath, status.permissions() & fs::perms::all);
        }
        fs::rename(tempPath, iPath);
    } catch (...) {
        std::error_code ignored;
        fs::remove(tempPath, ignored);
        throw;
    }
}

fs::path GetCachePath(fs::path iPath)
{
    iPath += ".index";
    return iPath;
}

} // namespace

fs::path ResolveNotesPath(const fs::path& iPath)
{
    if (!fs::exists(fs::symlink_status(iPath))) {
        return fs::absolute(iPath);
    }
    auto resolved = fs::canonical(iPath);
    if (!fs::is_regular_file(resolved)) {
        throw std::runtime_error("ожидался обычный файл заметок: " + iPath.string());
    }
    return resolved;
}

void LoadNotes(const fs::path& iPath, NoteStore& oStore)
{
    const auto status = fs::symlink_status(iPath);
    if (!fs::exists(status)) {
        return;
    }
    if (!fs::is_regular_file(status)) {
        throw std::runtime_error("ожидался обычный файл заметок: " + iPath.string());
    }
    std::ifstream in(iPath, std::ios::binary);
    if (!in) {
        throw std::runtime_error("не удалось открыть файл заметок " + iPath.string());
    }
    oStore.Load(in);
}

void SaveNotes(const fs::path& iPath, const NoteStore& iPrevious, const NoteStore& iProposed)
{
    const DirectoryLock lock(iPath.parent_path());
    NoteStore current;
    LoadNotes(iPath, current);
    if (SerializeStore(current) != SerializeStore(iPrevious)) {
        throw std::runtime_error("файл заметок изменился. Откройте его заново перед сохранением");
    }
    SaveAtomically(iPath, [&iProposed](std::ostream& out) { iProposed.Save(out); });
}

bool LoadCache(const fs::path& iPath, SearchEngine& ioSearch)
{
    const auto cache = GetCachePath(iPath);
    std::error_code error;
    if (!fs::is_regular_file(fs::symlink_status(cache, error))) {
        return false;
    }
    std::ifstream in(cache, std::ios::binary);
    return in && ioSearch.LoadIndex(in);
}

void SaveCache(const fs::path& iPath, const SearchEngine& iSearch)
{
    const auto cache = GetCachePath(iPath);
    const auto status = fs::symlink_status(cache);
    if (fs::exists(status)) {
        if (!fs::is_regular_file(status)) {
            return;
        }
        std::ifstream in(cache, std::ios::binary);
        std::string version;
        constexpr std::string_view prefix = "notes-index-";
        if (!std::getline(in, version) || version.compare(0, prefix.size(), prefix) != 0) {
            return;
        }
    }
    SaveAtomically(cache, [&iSearch](std::ostream& out) { iSearch.SaveIndex(out); });
}

} // namespace files
