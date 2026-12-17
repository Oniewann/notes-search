#pragma once

#include <cstdint>
#include <ctime>
#include <iosfwd>
#include <map>
#include <string>
#include <vector>

struct Note {
    int id = 0;
    std::string title;
    std::string body;
    std::vector<std::string> tags;
    std::time_t created = 0;
};

// Хранилище заметок в памяти с сохранением в текстовый файл.
// Формат файла: одна заметка на строку, поля через табуляцию:
//   id  created  title  tag1,tag2  body
// Символы \ табуляция и перевод строки в полях экранируются (\\ \t \n \r).
// Необязательная первая строка # next-id сохраняет счётчик после удаления заметок.
class NoteStore {
public:
    // Бросает std::invalid_argument, если заголовок пустой или тег содержит запятую / управляющие символы.
    int add(const std::string& title, const std::string& body, const std::vector<std::string>& tags = {},
            std::time_t created = std::time(nullptr));

    bool update(int id, const std::string& title, const std::string& body, const std::vector<std::string>& tags);
    bool remove(int id);

    const Note* find(int id) const;
    const std::map<int, Note>& all() const { return notes_; }
    std::size_t size() const { return notes_.size(); }

    void save(std::ostream& out) const;
    // Заменяет содержимое хранилища. Бросает std::runtime_error при ошибке формата
    // (в этом случае прежнее содержимое не меняется).
    void load(std::istream& in);

private:
    static void validate(const std::string& title, const std::vector<std::string>& tags);

    std::map<int, Note> notes_;
    std::int64_t next_id_ = 1;
};
