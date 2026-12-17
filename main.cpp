#include "note_files.hpp"
#include "note_store.hpp"
#include "search_engine.hpp"

#include <charconv>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {

void PrintHelp()
{
    std::cout << "Команды\n"
                 "  add                 добавить заметку\n"
                 "  edit <id>           ввести новый заголовок, текст и теги\n"
                 "  list                показать все заметки\n"
                 "  show <id>           показать заметку целиком\n"
                 "  delete <id>         удалить заметку\n"
                 "  search <запрос>     найти заметки по словам или фразе в кавычках\n"
                 "    --tag <тег>       искать только по указанному тегу\n"
                 "    --from YYYY-MM-DD учитывать даты с указанного дня включительно\n"
                 "    --to YYYY-MM-DD   учитывать даты до указанного дня включительно\n"
                 "  help                показать справку\n"
                 "  quit                выйти\n";
}

std::string FormatTime(std::time_t iTime)
{
    const std::tm* pLocal = std::localtime(&iTime);
    if (!pLocal) {
        return "Дата вне поддерживаемого диапазона";
    }
    std::ostringstream out;
    out << std::put_time(pLocal, "%Y-%m-%d %H:%M");
    return out.str();
}

std::string Trim(const std::string& iValue)
{
    const auto first = iValue.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    return iValue.substr(first, iValue.find_last_not_of(" \t\r\n") - first + 1);
}

int ReadId(const std::string& iValue)
{
    int id = 0;
    const auto end = iValue.data() + iValue.size();
    const auto result = std::from_chars(iValue.data(), end, id);
    if (result.ec != std::errc{} || result.ptr != end || id <= 0) {
        throw std::invalid_argument("укажите положительный целый id заметки");
    }
    return id;
}

std::vector<std::string> SplitTags(const std::string& iLine)
{
    std::vector<std::string> tags;
    std::istringstream in(iLine);
    std::string tag;
    while (std::getline(in, tag, ',')) {
        tag = Trim(tag);
        if (!tag.empty()) {
            tags.push_back(std::move(tag));
        }
    }
    return tags;
}

bool ReadNote(Note& oNote)
{
    std::string tags;
    if (!(std::cout << "Заголовок: " && std::getline(std::cin, oNote.title)) ||
        !(std::cout << "Текст: " && std::getline(std::cin, oNote.body)) ||
        !(std::cout << "Теги через запятую: " && std::getline(std::cin, tags))) {
        return false;
    }
    oNote.tags = SplitTags(tags);
    return true;
}

void PrintSummary(const Note& iNote)
{
    std::cout << '#' << iNote.id << "  " << iNote.title;
    if (!iNote.tags.empty()) {
        std::cout << "  [";
        for (std::size_t i = 0; i < iNote.tags.size(); ++i) {
            std::cout << (i ? ", " : "") << iNote.tags[i];
        }
        std::cout << ']';
    }
    std::cout << '\n';
}

template <typename Modify>
int CommitNoteChange(NoteStore& ioStore, const std::filesystem::path& iPath, Modify iModify)
{
    if (iPath.empty()) {
        return iModify(ioStore);
    }

    NoteStore proposed = ioStore;
    const int id = iModify(proposed);
    files::SaveNotes(iPath, ioStore, proposed);
    ioStore = std::move(proposed);
    return id;
}

int Run(const std::filesystem::path& iPath)
{
    NoteStore store;
    if (!iPath.empty()) {
        files::LoadNotes(iPath, store);
    }
    SearchEngine engine(store);
    const bool loadedIndex = !iPath.empty() && files::LoadCache(iPath, engine);
    if (!loadedIndex) {
        engine.RebuildIndex();
    }

    bool changed = false;
    std::cout << "Заметок: " << store.GetSize() << ". Введите help для списка команд.\n";
    std::string line;
    while (std::cout << "> " && std::getline(std::cin, line)) {
        std::istringstream cmd(line);
        std::string name, rest;
        cmd >> name;
        std::getline(cmd, rest);
        rest = Trim(rest);

        try {
            if (name.empty()) {
                continue;
            }
            if (name == "quit" || name == "exit") {
                break;
            }

            if (name == "help") {
                PrintHelp();
            } else if (name == "add") {
                Note note;
                if (!ReadNote(note)) {
                    break;
                }
                const int id = CommitNoteChange(store, iPath, [&](NoteStore& proposed) {
                    return proposed.Add(note.title, note.body, note.tags);
                });
                engine.RefreshNote(id);
                changed = true;
                std::cout << "Добавлена заметка #" << id << '\n';
            } else if (name == "list") {
                for (const auto& entry : store.GetAll()) {
                    PrintSummary(entry.second);
                }
                if (store.GetSize() == 0) {
                    std::cout << "Заметок нет\n";
                }
            } else if (name == "show" || name == "edit" || name == "delete") {
                const int id = ReadId(rest);
                const Note* pOld = store.Find(id);
                if (!pOld) {
                    std::cout << "Нет заметки с таким id\n";
                } else if (name == "show") {
                    PrintSummary(*pOld);
                    std::cout << FormatTime(pOld->created) << '\n' << pOld->body << '\n';
                } else {
                    Note replacement;
                    if (name == "edit" && !ReadNote(replacement)) {
                        break;
                    }
                    CommitNoteChange(store, iPath, [&](NoteStore& proposed) {
                        if (name == "edit") {
                            proposed.Update(id, replacement.title, replacement.body, replacement.tags);
                        } else {
                            proposed.Remove(id);
                        }
                        return id;
                    });
                    engine.RefreshNote(id);
                    changed = true;
                    std::cout << (name == "edit" ? "Изменена заметка #" : "Удалена заметка #") << id << '\n';
                }
            } else if (name == "search") {
                const auto results = engine.Search(rest);
                if (results.empty()) {
                    std::cout << "Ничего не найдено\n";
                }
                for (const auto& result : results) {
                    std::cout << std::fixed << std::setprecision(2) << result.score << "  ";
                    PrintSummary(*store.Find(result.noteId));
                }
            } else {
                std::cout << "Неизвестная команда. help — список команд\n";
            }
        } catch (const std::invalid_argument& error) {
            std::cerr << "Ошибка: " << error.what() << '\n';
        } catch (const std::runtime_error& error) {
            std::cerr << "Ошибка: " << error.what() << '\n';
        }
    }

    if (!iPath.empty() && (changed || !loadedIndex)) {
        try {
            if (std::filesystem::exists(iPath)) {
                files::SaveCache(iPath, engine);
            }
        } catch (const std::runtime_error& error) {
            std::cerr << "Не удалось сохранить кэш поиска: " << error.what() << '\n';
        }
    }
    std::cout << '\n';
    return 0;
}

} // namespace

int main(int iArgumentCount, char* ipArguments[])
{
    if (iArgumentCount > 2) {
        std::cerr << "Использование: ./notes_app [файл_с_заметками]\n";
        return 1;
    }
    try {
        return Run(iArgumentCount == 2 ? files::ResolveNotesPath(ipArguments[1]) : std::filesystem::path{});
    } catch (const std::exception& error) {
        std::cerr << "Не удалось запустить приложение: " << error.what() << '\n';
        return 1;
    }
}
