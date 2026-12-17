#pragma once

#include "note_store.hpp"
#include "search_engine.hpp"

#include <filesystem>

namespace files {

// Для существующего файла возвращает путь к самому файлу, включая разрешение симлинков.
std::filesystem::path ResolveNotesPath(const std::filesystem::path& iPath);
void LoadNotes(const std::filesystem::path& iPath, NoteStore& oStore);
void SaveNotes(const std::filesystem::path& iPath, const NoteStore& iPrevious, const NoteStore& iProposed);

bool LoadCache(const std::filesystem::path& iPath, SearchEngine& ioSearch);
void SaveCache(const std::filesystem::path& iPath, const SearchEngine& iSearch);

} // namespace files
