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
    explicit DirectoryLock(const fs::path& path) {
        fd_ = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd_ == -1) throw std::system_error(errno, std::generic_category(), path.string());
        if (::flock(fd_, LOCK_EX | LOCK_NB) == -1) {
            const int error = errno;
            ::close(fd_);
            throw std::system_error(error, std::generic_category(), "не удалось занять каталог " + path.string());
        }
    }

    ~DirectoryLock() { ::close(fd_); }
    DirectoryLock(const DirectoryLock&) = delete;
    DirectoryLock& operator=(const DirectoryLock&) = delete;

private:
    int fd_;
};

std::string serialize(const NoteStore& store) {
    std::ostringstream data;
    store.save(data);
    return data.str();
}

template <typename Write>
void save_atomically(const fs::path& path, Write write) {
    std::ostringstream data;
    write(data);
    const std::string contents = data.str();
    std::string temp_path = path.string() + ".XXXXXX";
    const int fd = mkstemp(temp_path.data());
    if (fd == -1) throw std::system_error(errno, std::generic_category(), path.string());

    try {
        std::FILE* out = ::fdopen(fd, "wb");
        if (!out) {
            const int error = errno;
            ::close(fd);
            throw std::system_error(error, std::generic_category(), temp_path);
        }
        const auto written = std::fwrite(contents.data(), 1, contents.size(), out);
        const int result = std::fclose(out);
        if (written != contents.size() || result != 0) {
            throw std::runtime_error("не удалось записать " + path.string());
        }

        const auto status = fs::symlink_status(path);
        if (fs::is_regular_file(status)) fs::permissions(temp_path, status.permissions() & fs::perms::all);
        fs::rename(temp_path, path);
    } catch (...) {
        std::error_code ignored;
        fs::remove(temp_path, ignored);
        throw;
    }
}

fs::path cache_path(fs::path path) {
    path += ".index";
    return path;
}

}  // namespace

fs::path notes_path(const fs::path& path) {
    if (!fs::exists(fs::symlink_status(path))) return fs::absolute(path);
    auto resolved = fs::canonical(path);
    if (!fs::is_regular_file(resolved)) {
        throw std::runtime_error("ожидался обычный файл заметок: " + path.string());
    }
    return resolved;
}

void load_notes(const fs::path& path, NoteStore& store) {
    const auto status = fs::symlink_status(path);
    if (!fs::exists(status)) return;
    if (!fs::is_regular_file(status)) throw std::runtime_error("ожидался обычный файл заметок: " + path.string());
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("не удалось открыть файл заметок " + path.string());
    store.load(in);
}

void save_notes(const fs::path& path, const NoteStore& previous, const NoteStore& proposed) {
    const DirectoryLock lock(path.parent_path());
    NoteStore current;
    load_notes(path, current);
    if (serialize(current) != serialize(previous)) {
        throw std::runtime_error("файл заметок изменился. Откройте его заново перед сохранением");
    }
    save_atomically(path, [&proposed](std::ostream& out) { proposed.save(out); });
}

bool load_cache(const fs::path& path, SearchEngine& search) {
    const auto cache = cache_path(path);
    std::error_code error;
    if (!fs::is_regular_file(fs::symlink_status(cache, error))) return false;
    std::ifstream in(cache, std::ios::binary);
    return in && search.load_index(in);
}

void save_cache(const fs::path& path, const SearchEngine& search) {
    const auto cache = cache_path(path);
    const auto status = fs::symlink_status(cache);
    if (fs::exists(status)) {
        if (!fs::is_regular_file(status)) return;
        std::ifstream in(cache, std::ios::binary);
        std::string version;
        constexpr std::string_view prefix = "notes-index-";
        if (!std::getline(in, version) || version.compare(0, prefix.size(), prefix) != 0) return;
    }
    save_atomically(cache, [&search](std::ostream& out) { search.save_index(out); });
}

}  // namespace files
