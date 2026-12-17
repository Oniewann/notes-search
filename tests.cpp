#include "note_store.hpp"
#include "search_engine.hpp"
#include "text_utils.hpp"

#include <cassert>
#include <iostream>
#include <limits>
#include <sstream>

template <class E, class F> bool Throws(F iAction)
{
    try {
        iAction();
    } catch (const E&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

void TestTextUtils()
{
    using namespace text;

    assert(ToLower("ПРИВЕТ Hello Ёж") == "привет hello ёж");
    assert(GetLength("привет") == 6);
    assert(EncodeUtf8(DecodeUtf8("Привет, мир! ✓")) == "Привет, мир! ✓");

    std::vector<std::string> expected = {"привет", "мир", "елка", "42", "test", "case"};
    assert(Tokenize("Привет, Мир! Ёлка 42 test_case") == expected);
    assert(Tokenize("  ,.; ").empty());

    assert(Stem("заметки") == "заметк");
    assert(Stem("заметка") == "заметк");
    assert(Stem("заметками") == "заметк");
    assert(Stem("поиском") == "поиск");
    assert(Stem("поиск") == "поиск");
    assert(Stem("интеллектуальный") == "интеллектуальн");
    assert(Stem("да") == "да");
    assert(Stem("notes") == "note");
    assert(Stem("searching") == "search");
    assert(Stem("class") == "class");
    assert(Stem("") == "");

    assert(GetEditDistance("", "abc") == 3);
    assert(GetEditDistance("kitten", "sitting") == 3);
    assert(GetEditDistance("поиск", "паиск") == 1);
    assert(GetEditDistance("заметка", "заметка") == 0);
    assert(IsWithinOneEdit(U"паиск", U"поиск"));
    assert(IsWithinOneEdit(U"поиск", U"поиск"));
    assert(IsWithinOneEdit(U"поск", U"поиск"));
    assert(IsWithinOneEdit(U"поиск", U"поискк"));
    assert(!IsWithinOneEdit(U"поск", U"паиск"));
    assert(!IsWithinOneEdit(U"пои", U"поиск"));
    assert(Tokenize("a\xC1\xA1"
                    "b") == (std::vector<std::string>{"a", "b"}));
    assert(EncodeUtf8(std::u32string(1, 0xD800)) == "\xEF\xBF\xBD");
}

void TestStoreBasic()
{
    NoteStore store;
    int a = store.Add("Первая", "текст", {"работа", "срочно"}, 100);
    int b = store.Add("Вторая", "", {}, 200);
    assert(a == 1 && b == 2 && store.GetSize() == 2);

    const Note* pNote = store.Find(a);
    assert(pNote && pNote->title == "Первая" && pNote->tags.size() == 2 && pNote->created == 100);
    assert(store.Find(99) == nullptr);

    assert(store.Update(a, "Новая", "другой текст", {"дом"}));
    assert(store.Find(a)->title == "Новая" && store.Find(a)->tags.size() == 1);
    assert(!store.Update(99, "x", "y", {}));

    assert(store.Remove(a));
    assert(!store.Remove(a));
    assert(store.GetSize() == 1);
    assert(store.Add("Третья", "") == 3); // id не переиспользуются
}

void TestStoreValidation()
{
    NoteStore store;
    assert(Throws<std::invalid_argument>([&] { store.Add("", "текст"); }));
    assert(Throws<std::invalid_argument>([&] { store.Add("   ", "текст"); }));
    assert(Throws<std::invalid_argument>([&] { store.Add("ок", "текст", {"а,б"}); }));
    assert(Throws<std::invalid_argument>([&] { store.Add("ок", "текст", {""}); }));
    assert(store.GetSize() == 0);

    int id = store.Add("ок", "текст");
    assert(Throws<std::invalid_argument>([&] { store.Update(id, "", "x", {}); }));
    assert(store.Find(id)->title == "ок");
}

void TestStoreSaveLoad()
{
    NoteStore store;
    store.Add("A\tB", "строка1\nстрока2\\x\r", {"a", "b c"}, 1700000000);
    store.Add("Просто", "", {}, 1700000100);
    store.Remove(1);
    store.Add("Ещё", "ё", {"т"}, 1700000200);

    std::stringstream ss;
    store.Save(ss);

    NoteStore loaded;
    loaded.Load(ss);
    assert(loaded.GetSize() == store.GetSize());
    for (const auto& entry : store.GetAll()) {
        const Note* pReloaded = loaded.Find(entry.first);
        assert(pReloaded);
        assert(pReloaded->title == entry.second.title && pReloaded->body == entry.second.body);
        assert(pReloaded->tags == entry.second.tags && pReloaded->created == entry.second.created);
    }
    assert(loaded.Add("Новая", "") == 4);

    NoteStore tricky;
    tricky.Add("A\tB", "строка1\nстрока2\\x\r", {"a", "b c"}, 5);
    std::stringstream s2;
    tricky.Save(s2);
    NoteStore t2;
    t2.Load(s2);
    assert(t2.Find(1)->title == "A\tB");
    assert(t2.Find(1)->body == "строка1\nстрока2\\x\r");
    assert(t2.Find(1)->tags[1] == "b c");
}

void TestStoreLoadErrors()
{
    NoteStore store;
    store.Add("Остаётся", "тело");

    std::stringstream missingFields("мусор\n");
    assert(Throws<std::runtime_error>([&] { store.Load(missingFields); }));

    std::stringstream badEscape("1\t5\tt\t\tbad\\q\n");
    assert(Throws<std::runtime_error>([&] { store.Load(badEscape); }));

    std::stringstream dup("1\t5\tt\t\tx\n1\t6\tu\t\ty\n");
    assert(Throws<std::runtime_error>([&] { store.Load(dup); }));

    std::stringstream badId("abc\t5\tt\t\tx\n");
    assert(Throws<std::runtime_error>([&] { store.Load(badId); }));
    std::stringstream partialId("1x\t5\tt\t\tx\n");
    assert(Throws<std::runtime_error>([&] { store.Load(partialId); }));
    std::stringstream partialDate("1\t5x\tt\t\tx\n");
    assert(Throws<std::runtime_error>([&] { store.Load(partialDate); }));
    std::stringstream badCounter("# next-id\t1\n1\t5\tt\t\tx\n");
    assert(Throws<std::runtime_error>([&] { store.Load(badCounter); }));
    std::stringstream broken;
    broken.setstate(std::ios::badbit);
    assert(Throws<std::runtime_error>([&] { store.Load(broken); }));

    assert(store.GetSize() == 1 && store.Find(1)->title == "Остаётся"); // при ошибке прежние данные целы
}

void TestStoreSavedIds()
{
    NoteStore store;
    const int first = store.Add("Первый", "");
    store.Remove(first);
    std::stringstream file;
    store.Save(file);
    NoteStore reloaded;
    reloaded.Load(file);
    assert(reloaded.GetSize() == 0 && reloaded.Add("Следующий", "") == first + 1);

    std::stringstream legacy(std::to_string(std::numeric_limits<int>::max()) + "\t5\tt\t\tx\r\n");
    reloaded.Load(legacy);
    assert(reloaded.Find(std::numeric_limits<int>::max())->body == "x");
    assert(Throws<std::overflow_error>([&] { reloaded.Add("Нет места", ""); }));
}

NoteStore MakeSampleStore()
{
    NoteStore s;
    s.Add("Заметка про поиск", "Реализовать интеллектуальный поиск по заметкам", {"проект"});
    s.Add("Список покупок", "молоко хлеб сыр", {"дом"});
    s.Add("Идеи", "поиск можно улучшить словарём синонимов", {});
    s.Add("Meeting notes", "Discuss the search index design", {"work"});
    s.Add("Ёлка", "купить к новому году", {});
    return s;
}

void TestSearchRankingAndNormalization()
{
    NoteStore store = MakeSampleStore();
    SearchEngine engine(store);
    engine.RebuildIndex();

    // слово в заголовке и тексте весит больше, чем только в тексте
    std::vector<SearchResult> r = engine.Search("поиск");
    assert(r.size() == 2 && r[0].noteId == 1 && r[1].noteId == 3);
    assert(r[0].score > r[1].score);

    // другая форма слова
    r = engine.Search("заметки");
    assert(!r.empty() && r[0].noteId == 1);
    r = engine.Search("ПОИСКОМ");
    assert(r.size() == 2);

    // ё = е
    assert(engine.Search("елка").size() == 1 && engine.Search("елка")[0].noteId == 5);
    assert(engine.Search("ёлка").size() == 1);

    // английский
    r = engine.Search("NOTES");
    assert(r.size() == 1 && r[0].noteId == 4);
    r = engine.Search("searching");
    assert(r.size() == 1 && r[0].noteId == 4);

    // теги тоже ищутся
    r = engine.Search("проект");
    assert(r.size() == 1 && r[0].noteId == 1);

    // несколько слов складывают оценки
    double searchOnlyScore = engine.Search("поиск")[1].score; // заметка 3
    r = engine.Search("поиск синонимов");
    assert(r.size() == 2);
    for (const SearchResult& item : r) {
        if (item.noteId == 3) {
            assert(item.score > searchOnlyScore);
        }
    }
    r = engine.Search("синонимов");
    assert(r.size() == 1 && r[0].noteId == 3);
}

void TestSearchPrefixAndTypos()
{
    NoteStore store = MakeSampleStore();
    SearchEngine engine(store);
    engine.RebuildIndex();

    // начало слова
    std::vector<SearchResult> r = engine.Search("интеллект");
    assert(r.size() == 1 && r[0].noteId == 1);

    // опечатка в одну букву
    r = engine.Search("паиск");
    assert(r.size() == 2);

    // слишком короткое слово с опечаткой не ищется нечётко
    assert(engine.Search("хлг").empty());

    // точное совпадение лучше нечёткого
    NoteStore s2;
    s2.Add("заметка", "");
    s2.Add("заметок", ""); // другое слово, опечатка относительно «заметка»
    SearchEngine e2(s2);
    e2.RebuildIndex();
    r = e2.Search("заметка");
    assert(!r.empty() && r[0].noteId == 1);
}

void TestSearchEdgeCases()
{
    NoteStore store = MakeSampleStore();
    SearchEngine engine(store);
    engine.RebuildIndex();

    assert(engine.Search("").empty());
    assert(engine.Search("  ,. ").empty());
    assert(engine.Search("космос").empty());
    assert(engine.Search("поиск", 1).size() == 1);

    NoteStore empty;
    SearchEngine e(empty);
    e.RebuildIndex();
    assert(e.Search("что угодно").empty());
    assert(e.GetVocabularySize() == 0);
}

void TestSearchAfterChanges()
{
    NoteStore store = MakeSampleStore();
    SearchEngine engine(store);
    engine.RebuildIndex();
    assert(engine.Search("интеллектуальный").size() == 1);

    assert(store.Update(1, "Новая тема", "Орбита и космос", {"учёба"}));
    engine.RefreshNote(1);
    assert(engine.Search("интеллектуальный").empty());
    std::vector<SearchResult> r = engine.Search("поиск");
    assert(r.size() == 1 && r[0].noteId == 3);
    assert(engine.Search("орбита")[0].noteId == 1);
    assert(engine.Search("--tag учёба")[0].noteId == 1);

    store.Remove(1);
    engine.RefreshNote(1);
    assert(engine.Search("орбита").empty());

    int id = store.Add("Новая мысль", "про космос");
    engine.RefreshNote(id);
    r = engine.Search("космос");
    assert(r.size() == 1 && r[0].noteId == id);
}

std::time_t MakeTestDay(int iDay)
{
    std::tm local{};
    local.tm_year = 124;
    local.tm_mon = 1;
    local.tm_mday = iDay;
    local.tm_hour = 12;
    local.tm_isdst = -1;
    return std::mktime(&local);
}

void TestPhrasesTagsAndDates()
{
    NoteStore store;
    int wanted = store.Add("Быстрый поиск", "Разработка системы", {"Личный проект", "C++"}, MakeTestDay(29));
    store.Add("Поиск быстрый", "Разработка другой системы", {"личный проект"}, MakeTestDay(28));
    store.Add("Быстрый", "поиск", {"C"}, MakeTestDay(29));
    SearchEngine engine(store);
    engine.RebuildIndex();

    auto results = engine.Search("\"быстрым поиском\"");
    assert(results.size() == 1 && results[0].noteId == wanted);
    results = engine.Search("\"быстрый поиск\" \"разработка системы\" --tag \"ЛИЧНЫЙ ПРОЕКТ\""
                            " --from 2024-02-29 --to 2024-02-29");
    assert(results.size() == 1 && results[0].noteId == wanted);
    results = engine.Search("--tag c++");
    assert(results.size() == 1 && results[0].noteId == wanted);
    assert(engine.Search("--tag проект").empty());
    assert(engine.Search("--to 2024-02-28").size() == 1);
    assert(engine.Search("\"быстрый поиск\" \"чужая фраза\"").empty());
    assert(Throws<std::invalid_argument>([&] { engine.Search("\"поиск"); }));
    assert(Throws<std::invalid_argument>([&] { engine.Search("--tag --from 2024-02-28"); }));
    assert(ParseSearchQuery("--tag \"--test\"").tag == "--test");
    assert(Throws<std::invalid_argument>([&] { engine.Search("--to 2023-02-29"); }));
    assert(Throws<std::invalid_argument>([&] { engine.Search("--from 2024-02-29 --to 2024-02-28"); }));
}

class TestStrategy final : public ISearchStrategy {
public:
    TermMatches Match(const std::string& iTerm, const SearchIndex&) const override
    {
        if (iTerm == "shortcut") {
            return {{"автомобил", 0.1}};
        }
        return {};
    }
};

void TestFallbackWithinFilters()
{
    NoteStore store;
    const int exact = store.Add("Kernel", "", {"reference"});
    const int prefix = store.Add("Kerneltip", "", {"work"});
    const int fuzzy = store.Add("Kernal", "", {"notes"});
    SearchEngine engine(store);
    engine.RebuildIndex();

    auto results = engine.Search("kernel");
    assert(results.size() == 1 && results[0].noteId == exact);
    results = engine.Search("kernel --tag work");
    assert(results.size() == 1 && results[0].noteId == prefix);
    results = engine.Search("kernel --tag notes");
    assert(results.size() == 1 && results[0].noteId == fuzzy);
}

void TestRelatedWordsAndStrategies()
{
    NoteStore store;
    int related = store.Add("Автомобиль", "");
    int exact = store.Add("Машина", "");
    int study = store.Add("Обучение", "");
    SearchEngine engine(store);
    engine.RebuildIndex();
    auto results = engine.Search("машина");
    assert(results.size() == 2 && results[0].noteId == exact && results[1].noteId == related);
    results = engine.Search("учёба");
    assert(results.size() == 1 && results[0].noteId == study);
    engine.AddStrategy(std::make_unique<TestStrategy>());
    results = engine.Search("shortcut");
    assert(results.size() == 1 && results[0].noteId == related);
}

void TestIndexCache()
{
    NoteStore store = MakeSampleStore();
    SearchEngine engine(store);
    engine.RebuildIndex();

    std::stringstream cache;
    engine.SaveIndex(cache);
    SearchEngine fromCache(store);
    assert(fromCache.LoadIndex(cache));
    assert(fromCache.GetVocabularySize() == engine.GetVocabularySize());
    assert(fromCache.Search("поиск")[0].score == engine.Search("поиск")[0].score);

    std::istringstream corrupt(cache.str() + "строка\n");
    assert(!fromCache.LoadIndex(corrupt));
    assert(fromCache.Search("поиск").size() == 2);

    store.Remove(1);
    std::istringstream stale(cache.str());
    assert(!fromCache.LoadIndex(stale));
    fromCache.RefreshNote(1);
    assert(fromCache.Search("поиск").size() == 1);
}

int main()
{
    TestTextUtils();
    TestStoreBasic();
    TestStoreValidation();
    TestStoreSaveLoad();
    TestStoreLoadErrors();
    TestStoreSavedIds();
    TestSearchRankingAndNormalization();
    TestSearchPrefixAndTypos();
    TestSearchEdgeCases();
    TestSearchAfterChanges();
    TestPhrasesTagsAndDates();
    TestFallbackWithinFilters();
    TestRelatedWordsAndStrategies();
    TestIndexCache();
    std::cout << "Все тесты пройдены\n";
    return 0;
}
