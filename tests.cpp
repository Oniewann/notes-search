#include <cassert>
#include <iostream>
#include <limits>
#include <sstream>

#include "note_store.hpp"
#include "search_engine.hpp"
#include "text_utils.hpp"

template <class E, class F>
bool throws(F f) {
    try {
        f();
    } catch (const E&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

void test_text_utils() {
    using namespace text;

    assert(to_lower("ПРИВЕТ Hello Ёж") == "привет hello ёж");
    assert(length("привет") == 6);
    assert(encode_utf8(decode_utf8("Привет, мир! ✓")) == "Привет, мир! ✓");

    std::vector<std::string> expected = {"привет", "мир", "елка", "42", "test", "case"};
    assert(tokenize("Привет, Мир! Ёлка 42 test_case") == expected);
    assert(tokenize("  ,.; ").empty());

    assert(stem("заметки") == "заметк");
    assert(stem("заметка") == "заметк");
    assert(stem("заметками") == "заметк");
    assert(stem("поиском") == "поиск");
    assert(stem("поиск") == "поиск");
    assert(stem("интеллектуальный") == "интеллектуальн");
    assert(stem("да") == "да");
    assert(stem("notes") == "note");
    assert(stem("searching") == "search");
    assert(stem("class") == "class");
    assert(stem("") == "");

    assert(edit_distance("", "abc") == 3);
    assert(edit_distance("kitten", "sitting") == 3);
    assert(edit_distance("поиск", "паиск") == 1);
    assert(edit_distance("заметка", "заметка") == 0);
    assert(within_one_edit(U"паиск", U"поиск"));
    assert(within_one_edit(U"поиск", U"поиск"));
    assert(within_one_edit(U"поск", U"поиск"));
    assert(within_one_edit(U"поиск", U"поискк"));
    assert(!within_one_edit(U"поск", U"паиск"));
    assert(!within_one_edit(U"пои", U"поиск"));
    assert(tokenize("a\xC1\xA1" "b") == (std::vector<std::string>{"a", "b"}));
    assert(encode_utf8(std::u32string(1, 0xD800)) == "\xEF\xBF\xBD");
}

void test_store_basic() {
    NoteStore store;
    int a = store.add("Первая", "текст", {"работа", "срочно"}, 100);
    int b = store.add("Вторая", "", {}, 200);
    assert(a == 1 && b == 2 && store.size() == 2);

    const Note* n = store.find(a);
    assert(n && n->title == "Первая" && n->tags.size() == 2 && n->created == 100);
    assert(store.find(99) == nullptr);

    assert(store.update(a, "Новая", "другой текст", {"дом"}));
    assert(store.find(a)->title == "Новая" && store.find(a)->tags.size() == 1);
    assert(!store.update(99, "x", "y", {}));

    assert(store.remove(a));
    assert(!store.remove(a));
    assert(store.size() == 1);
    assert(store.add("Третья", "") == 3);  // id не переиспользуются
}

void test_store_validation() {
    NoteStore store;
    assert(throws<std::invalid_argument>([&] { store.add("", "текст"); }));
    assert(throws<std::invalid_argument>([&] { store.add("   ", "текст"); }));
    assert(throws<std::invalid_argument>([&] { store.add("ок", "текст", {"а,б"}); }));
    assert(throws<std::invalid_argument>([&] { store.add("ок", "текст", {""}); }));
    assert(store.size() == 0);

    int id = store.add("ок", "текст");
    assert(throws<std::invalid_argument>([&] { store.update(id, "", "x", {}); }));
    assert(store.find(id)->title == "ок");
}

void test_store_save_load() {
    NoteStore store;
    store.add("A\tB", "строка1\nстрока2\\x\r", {"a", "b c"}, 1700000000);
    store.add("Просто", "", {}, 1700000100);
    store.remove(1);
    store.add("Ещё", "ё", {"т"}, 1700000200);

    std::stringstream ss;
    store.save(ss);

    NoteStore loaded;
    loaded.load(ss);
    assert(loaded.size() == store.size());
    for (const auto& entry : store.all()) {
        const Note* m = loaded.find(entry.first);
        assert(m);
        assert(m->title == entry.second.title && m->body == entry.second.body);
        assert(m->tags == entry.second.tags && m->created == entry.second.created);
    }
    assert(loaded.add("Новая", "") == 4);

    NoteStore tricky;
    tricky.add("A\tB", "строка1\nстрока2\\x\r", {"a", "b c"}, 5);
    std::stringstream s2;
    tricky.save(s2);
    NoteStore t2;
    t2.load(s2);
    assert(t2.find(1)->title == "A\tB");
    assert(t2.find(1)->body == "строка1\nстрока2\\x\r");
    assert(t2.find(1)->tags[1] == "b c");
}

void test_store_load_errors() {
    NoteStore store;
    store.add("Остаётся", "тело");

    std::stringstream no_fields("мусор\n");
    assert(throws<std::runtime_error>([&] { store.load(no_fields); }));

    std::stringstream bad_escape("1\t5\tt\t\tbad\\q\n");
    assert(throws<std::runtime_error>([&] { store.load(bad_escape); }));

    std::stringstream dup("1\t5\tt\t\tx\n1\t6\tu\t\ty\n");
    assert(throws<std::runtime_error>([&] { store.load(dup); }));

    std::stringstream bad_id("abc\t5\tt\t\tx\n");
    assert(throws<std::runtime_error>([&] { store.load(bad_id); }));
    std::stringstream partial_id("1x\t5\tt\t\tx\n");
    assert(throws<std::runtime_error>([&] { store.load(partial_id); }));
    std::stringstream partial_date("1\t5x\tt\t\tx\n");
    assert(throws<std::runtime_error>([&] { store.load(partial_date); }));
    std::stringstream bad_counter("# next-id\t1\n1\t5\tt\t\tx\n");
    assert(throws<std::runtime_error>([&] { store.load(bad_counter); }));
    std::stringstream broken;
    broken.setstate(std::ios::badbit);
    assert(throws<std::runtime_error>([&] { store.load(broken); }));

    assert(store.size() == 1 && store.find(1)->title == "Остаётся");  // при ошибке прежние данные целы
}

void test_store_saved_ids() {
    NoteStore store;
    const int first = store.add("Первый", "");
    store.remove(first);
    std::stringstream file;
    store.save(file);
    NoteStore reloaded;
    reloaded.load(file);
    assert(reloaded.size() == 0 && reloaded.add("Следующий", "") == first + 1);

    std::stringstream legacy(std::to_string(std::numeric_limits<int>::max()) + "\t5\tt\t\tx\r\n");
    reloaded.load(legacy);
    assert(reloaded.find(std::numeric_limits<int>::max())->body == "x");
    assert(throws<std::overflow_error>([&] { reloaded.add("Нет места", ""); }));
}

NoteStore make_sample_store() {
    NoteStore s;
    s.add("Заметка про поиск", "Реализовать интеллектуальный поиск по заметкам", {"проект"});
    s.add("Список покупок", "молоко хлеб сыр", {"дом"});
    s.add("Идеи", "поиск можно улучшить словарём синонимов", {});
    s.add("Meeting notes", "Discuss the search index design", {"work"});
    s.add("Ёлка", "купить к новому году", {});
    return s;
}

void test_search_ranking_and_normalization() {
    NoteStore store = make_sample_store();
    SearchEngine engine(store);
    engine.rebuild();

    // слово в заголовке и тексте весит больше, чем только в тексте
    std::vector<SearchResult> r = engine.search("поиск");
    assert(r.size() == 2 && r[0].note_id == 1 && r[1].note_id == 3);
    assert(r[0].score > r[1].score);

    // другая форма слова
    r = engine.search("заметки");
    assert(!r.empty() && r[0].note_id == 1);
    r = engine.search("ПОИСКОМ");
    assert(r.size() == 2);

    // ё = е
    assert(engine.search("елка").size() == 1 && engine.search("елка")[0].note_id == 5);
    assert(engine.search("ёлка").size() == 1);

    // английский
    r = engine.search("NOTES");
    assert(r.size() == 1 && r[0].note_id == 4);
    r = engine.search("searching");
    assert(r.size() == 1 && r[0].note_id == 4);

    // теги тоже ищутся
    r = engine.search("проект");
    assert(r.size() == 1 && r[0].note_id == 1);

    // несколько слов складывают оценки
    double only_search = engine.search("поиск")[1].score;  // заметка 3
    r = engine.search("поиск синонимов");
    assert(r.size() == 2);
    for (const SearchResult& item : r) {
        if (item.note_id == 3) assert(item.score > only_search);
    }
    r = engine.search("синонимов");
    assert(r.size() == 1 && r[0].note_id == 3);
}

void test_search_prefix_and_typos() {
    NoteStore store = make_sample_store();
    SearchEngine engine(store);
    engine.rebuild();

    // начало слова
    std::vector<SearchResult> r = engine.search("интеллект");
    assert(r.size() == 1 && r[0].note_id == 1);

    // опечатка в одну букву
    r = engine.search("паиск");
    assert(r.size() == 2);

    // слишком короткое слово с опечаткой не ищется нечётко
    assert(engine.search("хлг").empty());

    // точное совпадение лучше нечёткого
    NoteStore s2;
    s2.add("заметка", "");
    s2.add("заметок", "");  // другое слово, опечатка относительно «заметка»
    SearchEngine e2(s2);
    e2.rebuild();
    r = e2.search("заметка");
    assert(!r.empty() && r[0].note_id == 1);
}

void test_search_edge_cases() {
    NoteStore store = make_sample_store();
    SearchEngine engine(store);
    engine.rebuild();

    assert(engine.search("").empty());
    assert(engine.search("  ,. ").empty());
    assert(engine.search("космос").empty());
    assert(engine.search("поиск", 1).size() == 1);

    NoteStore empty;
    SearchEngine e(empty);
    e.rebuild();
    assert(e.search("что угодно").empty());
    assert(e.vocabulary_size() == 0);
}

void test_search_after_changes() {
    NoteStore store = make_sample_store();
    SearchEngine engine(store);
    engine.rebuild();
    assert(engine.search("интеллектуальный").size() == 1);

    assert(store.update(1, "Новая тема", "Орбита и космос", {"учёба"}));
    engine.refresh(1);
    assert(engine.search("интеллектуальный").empty());
    std::vector<SearchResult> r = engine.search("поиск");
    assert(r.size() == 1 && r[0].note_id == 3);
    assert(engine.search("орбита")[0].note_id == 1);
    assert(engine.search("--tag учёба")[0].note_id == 1);

    store.remove(1);
    engine.refresh(1);
    assert(engine.search("орбита").empty());

    int id = store.add("Новая мысль", "про космос");
    engine.refresh(id);
    r = engine.search("космос");
    assert(r.size() == 1 && r[0].note_id == id);
}

std::time_t test_day(int day) {
    std::tm local{};
    local.tm_year = 124;
    local.tm_mon = 1;
    local.tm_mday = day;
    local.tm_hour = 12;
    local.tm_isdst = -1;
    return std::mktime(&local);
}

void test_phrases_tags_and_dates() {
    NoteStore store;
    int wanted = store.add("Быстрый поиск", "Разработка системы", {"Личный проект", "C++"}, test_day(29));
    store.add("Поиск быстрый", "Разработка другой системы", {"личный проект"}, test_day(28));
    store.add("Быстрый", "поиск", {"C"}, test_day(29));
    SearchEngine engine(store);
    engine.rebuild();

    auto results = engine.search("\"быстрым поиском\"");
    assert(results.size() == 1 && results[0].note_id == wanted);
    results = engine.search("\"быстрый поиск\" \"разработка системы\" --tag \"ЛИЧНЫЙ ПРОЕКТ\""
                            " --from 2024-02-29 --to 2024-02-29");
    assert(results.size() == 1 && results[0].note_id == wanted);
    results = engine.search("--tag c++");
    assert(results.size() == 1 && results[0].note_id == wanted);
    assert(engine.search("--tag проект").empty());
    assert(engine.search("--to 2024-02-28").size() == 1);
    assert(engine.search("\"быстрый поиск\" \"чужая фраза\"").empty());
    assert(throws<std::invalid_argument>([&] { engine.search("\"поиск"); }));
    assert(throws<std::invalid_argument>([&] { engine.search("--tag --from 2024-02-28"); }));
    assert(parse_search_query("--tag \"--test\"").tag == "--test");
    assert(throws<std::invalid_argument>([&] { engine.search("--to 2023-02-29"); }));
    assert(throws<std::invalid_argument>([&] { engine.search("--from 2024-02-29 --to 2024-02-28"); }));
}

class TestStrategy final : public SearchStrategy {
public:
    TermMatches match(const std::string& term, const SearchIndex&) const override {
        if (term == "shortcut") return {{"автомобил", 0.1}};
        return {};
    }
};

void test_related_words_and_strategies() {
    NoteStore store;
    int related = store.add("Автомобиль", "");
    int exact = store.add("Машина", "");
    int study = store.add("Обучение", "");
    SearchEngine engine(store);
    engine.rebuild();
    auto results = engine.search("машина");
    assert(results.size() == 2 && results[0].note_id == exact && results[1].note_id == related);
    results = engine.search("учёба");
    assert(results.size() == 1 && results[0].note_id == study);
    engine.add_strategy(std::make_unique<TestStrategy>());
    results = engine.search("shortcut");
    assert(results.size() == 1 && results[0].note_id == related);
}

void test_index_cache() {
    NoteStore store = make_sample_store();
    SearchEngine engine(store);
    engine.rebuild();

    std::stringstream cache;
    engine.save_index(cache);
    SearchEngine from_cache(store);
    assert(from_cache.load_index(cache));
    assert(from_cache.vocabulary_size() == engine.vocabulary_size());
    assert(from_cache.search("поиск")[0].score == engine.search("поиск")[0].score);

    std::istringstream corrupt(cache.str() + "строка\n");
    assert(!from_cache.load_index(corrupt));
    assert(from_cache.search("поиск").size() == 2);

    store.remove(1);
    std::istringstream stale(cache.str());
    assert(!from_cache.load_index(stale));
    from_cache.refresh(1);
    assert(from_cache.search("поиск").size() == 1);
}

int main() {
    test_text_utils();
    test_store_basic();
    test_store_validation();
    test_store_save_load();
    test_store_load_errors();
    test_store_saved_ids();
    test_search_ranking_and_normalization();
    test_search_prefix_and_typos();
    test_search_edge_cases();
    test_search_after_changes();
    test_phrases_tags_and_dates();
    test_related_words_and_strategies();
    test_index_cache();
    std::cout << "Все тесты пройдены\n";
    return 0;
}
