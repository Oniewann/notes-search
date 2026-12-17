#include <charconv>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "note_files.hpp"
#include "note_store.hpp"
#include "search_engine.hpp"

namespace {

void print_help() {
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

std::string format_time(std::time_t time) {
    const std::tm* local = std::localtime(&time);
    if (!local) return "Дата вне поддерживаемого диапазона";
    std::ostringstream out;
    out << std::put_time(local, "%Y-%m-%d %H:%M");
    return out.str();
}

std::string trim(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}

int read_id(const std::string& value) {
    int id = 0;
    const auto end = value.data() + value.size();
    const auto result = std::from_chars(value.data(), end, id);
    if (result.ec != std::errc{} || result.ptr != end || id <= 0) {
        throw std::invalid_argument("укажите положительный целый id заметки");
    }
    return id;
}

std::vector<std::string> split_tags(const std::string& line) {
    std::vector<std::string> tags;
    std::istringstream in(line);
    std::string tag;
    while (std::getline(in, tag, ',')) {
        tag = trim(tag);
        if (!tag.empty()) tags.push_back(std::move(tag));
    }
    return tags;
}

bool read_note(Note& note) {
    std::string tags;
    if (!(std::cout << "Заголовок: " && std::getline(std::cin, note.title)) ||
        !(std::cout << "Текст: " && std::getline(std::cin, note.body)) ||
        !(std::cout << "Теги через запятую: " && std::getline(std::cin, tags))) {
        return false;
    }
    note.tags = split_tags(tags);
    return true;
}

void print_short(const Note& note) {
    std::cout << '#' << note.id << "  " << note.title;
    if (!note.tags.empty()) {
        std::cout << "  [";
        for (std::size_t i = 0; i < note.tags.size(); ++i) std::cout << (i ? ", " : "") << note.tags[i];
        std::cout << ']';
    }
    std::cout << '\n';
}

template <typename Modify>
int commit(NoteStore& store, const std::filesystem::path& path, Modify modify) {
    if (path.empty()) return modify(store);

    NoteStore proposed = store;
    const int id = modify(proposed);
    files::save_notes(path, store, proposed);
    store = std::move(proposed);
    return id;
}

int run(const std::filesystem::path& path) {
    NoteStore store;
    if (!path.empty()) files::load_notes(path, store);
    SearchEngine engine(store);
    const bool loaded_index = !path.empty() && files::load_cache(path, engine);
    if (!loaded_index) engine.rebuild();

    bool changed = false;
    std::cout << "Заметок: " << store.size() << ". Введите help для списка команд.\n";
    std::string line;
    while (std::cout << "> " && std::getline(std::cin, line)) {
        std::istringstream cmd(line);
        std::string name, rest;
        cmd >> name;
        std::getline(cmd, rest);
        rest = trim(rest);

        try {
            if (name.empty()) continue;
            if (name == "quit" || name == "exit") break;

            if (name == "help") {
                print_help();
            } else if (name == "add") {
                Note note;
                if (!read_note(note)) break;
                const int id = commit(store, path, [&](NoteStore& proposed) {
                    return proposed.add(note.title, note.body, note.tags);
                });
                engine.refresh(id);
                changed = true;
                std::cout << "Добавлена заметка #" << id << '\n';
            } else if (name == "list") {
                for (const auto& entry : store.all()) print_short(entry.second);
                if (store.size() == 0) std::cout << "Заметок нет\n";
            } else if (name == "show" || name == "edit" || name == "delete") {
                const int id = read_id(rest);
                const Note* old = store.find(id);
                if (!old) {
                    std::cout << "Нет заметки с таким id\n";
                } else if (name == "show") {
                    print_short(*old);
                    std::cout << format_time(old->created) << '\n' << old->body << '\n';
                } else {
                    Note replacement;
                    if (name == "edit" && !read_note(replacement)) break;
                    commit(store, path, [&](NoteStore& proposed) {
                        if (name == "edit") {
                            proposed.update(id, replacement.title, replacement.body, replacement.tags);
                        } else {
                            proposed.remove(id);
                        }
                        return id;
                    });
                    engine.refresh(id);
                    changed = true;
                    std::cout << (name == "edit" ? "Изменена заметка #" : "Удалена заметка #") << id << '\n';
                }
            } else if (name == "search") {
                const auto results = engine.search(rest);
                if (results.empty()) std::cout << "Ничего не найдено\n";
                for (const auto& result : results) {
                    std::cout << std::fixed << std::setprecision(2) << result.score << "  ";
                    print_short(*store.find(result.note_id));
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

    if (!path.empty() && (changed || !loaded_index)) {
        try {
            if (std::filesystem::exists(path)) files::save_cache(path, engine);
        } catch (const std::runtime_error& error) {
            std::cerr << "Не удалось сохранить кэш поиска: " << error.what() << '\n';
        }
    }
    std::cout << '\n';
    return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc > 2) {
        std::cerr << "Использование: ./notes_app [файл_с_заметками]\n";
        return 1;
    }
    try {
        return run(argc == 2 ? files::notes_path(argv[1]) : std::filesystem::path{});
    } catch (const std::exception& error) {
        std::cerr << "Не удалось запустить приложение: " << error.what() << '\n';
        return 1;
    }
}
