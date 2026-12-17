#pragma once

#include <filesystem>

#include "note_store.hpp"
#include "search_engine.hpp"

namespace files {

// Для существующего файла возвращает путь к самому файлу, включая разрешение симлинков.
std::filesystem::path notes_path(const std::filesystem::path& path);
void load_notes(const std::filesystem::path& path, NoteStore& store);
void save_notes(const std::filesystem::path& path, const NoteStore& previous, const NoteStore& proposed);

bool load_cache(const std::filesystem::path& path, SearchEngine& search);
void save_cache(const std::filesystem::path& path, const SearchEngine& search);

}  // namespace files
