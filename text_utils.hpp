#pragma once

#include <cstddef>
#include <string>
#include <vector>

// Работа с текстом в UTF-8: токенизация, нормализация, простой стеммер, расстояние Левенштейна.
// Поддерживаются латиница, цифры и кириллица. Остальные символы считаются разделителями.
namespace text {

std::u32string decode_utf8(const std::string& s);
std::string encode_utf8(const std::u32string& s);

// Количество символов (кодовых точек), а не байтов.
std::size_t length(const std::string& s);

// Приведение к нижнему регистру (ASCII и кириллица).
std::string to_lower(const std::string& s);

// Разбиение на слова в нижнем регистре. «ё» заменяется на «е».
std::vector<std::string> tokenize(const std::string& s);

// Грубое отбрасывание окончаний: «заметки», «заметка», «заметками» -> «заметк».
std::string stem(const std::string& token);

// tokenize + stem для каждого слова.
std::vector<std::string> normalized_terms(const std::string& s);

// Расстояние Левенштейна в символах.
std::size_t edit_distance(const std::string& a, const std::string& b);

// Быстрая проверка расстояния до одной правки для уже декодированных слов.
bool within_one_edit(const std::u32string& a, const std::u32string& b);

}  // namespace text
