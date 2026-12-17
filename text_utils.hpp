#pragma once

#include <cstddef>
#include <string>
#include <vector>

// Работа с текстом в UTF-8: токенизация, нормализация, простой стеммер, расстояние Левенштейна.
// Поддерживаются латиница, цифры и кириллица. Остальные символы считаются разделителями.
namespace text {

std::u32string DecodeUtf8(const std::string& iText);
std::string EncodeUtf8(const std::u32string& iCodePoints);

// Количество символов (кодовых точек), а не байтов.
std::size_t GetLength(const std::string& iText);

// Приведение к нижнему регистру (ASCII и кириллица).
std::string ToLower(const std::string& iText);

// Разбиение на слова в нижнем регистре. «ё» заменяется на «е».
std::vector<std::string> Tokenize(const std::string& iText);

// Грубое отбрасывание окончаний: «заметки», «заметка», «заметками» -> «заметк».
std::string Stem(const std::string& iToken);

// Tokenize и Stem для каждого слова.
std::vector<std::string> GetNormalizedTerms(const std::string& iText);

// Расстояние Левенштейна в символах.
std::size_t GetEditDistance(const std::string& iFirst, const std::string& iSecond);

// Быстрая проверка расстояния до одной правки для уже декодированных слов.
bool IsWithinOneEdit(const std::u32string& iFirst, const std::u32string& iSecond);

} // namespace text
