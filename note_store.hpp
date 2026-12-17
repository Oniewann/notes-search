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
    int Add(const std::string& iTitle, const std::string& iBody, const std::vector<std::string>& iTags = {},
            std::time_t iCreated = std::time(nullptr));

    bool Update(int iId, const std::string& iTitle, const std::string& iBody,
                const std::vector<std::string>& iTags);
    bool Remove(int iId);

    const Note* Find(int iId) const;
    const std::map<int, Note>& GetAll() const
    {
        return _notes;
    }
    std::size_t GetSize() const
    {
        return _notes.size();
    }

    void Save(std::ostream& oOutput) const;
    // Заменяет содержимое хранилища. Бросает std::runtime_error при ошибке формата
    // (в этом случае прежнее содержимое не меняется).
    void Load(std::istream& iInput);

private:
    static void Validate(const std::string& iTitle, const std::vector<std::string>& iTags);

    std::map<int, Note> _notes;
    std::int64_t _nextId = 1;
};
