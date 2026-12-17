#include "text_utils.hpp"

#include <algorithm>

namespace text {

namespace {

char32_t lower_cp(char32_t c) {
    if (c >= U'A' && c <= U'Z') return c + 32;
    if (c >= 0x410 && c <= 0x42F) return c + 32;  // А-Я
    if (c >= 0x400 && c <= 0x40F) return c + 80;  // Ѐ-Џ
    return c;
}

bool is_cyrillic(char32_t c) { return c >= 0x430 && c <= 0x45F; }

}  // namespace

std::u32string decode_utf8(const std::string& s) {
    std::u32string out;
    std::size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        std::size_t len = 0;
        char32_t cp = 0;
        if (c < 0x80) {
            len = 1;
            cp = c;
        } else if (c >= 0xC2 && c <= 0xDF) {
            len = 2;
            cp = c & 0x1F;
        } else if ((c >> 4) == 0xE) {
            len = 3;
            cp = c & 0x0F;
        } else if (c >= 0xF0 && c <= 0xF4) {
            len = 4;
            cp = c & 0x07;
        } else {
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        bool ok = i + len <= s.size();
        for (std::size_t k = 1; ok && k < len; ++k) {
            unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0) != 0x80) {
                ok = false;
            } else {
                cp = (cp << 6) | (cc & 0x3F);
            }
        }
        if (!ok || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) ||
            (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) {
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        out.push_back(cp);
        i += len;
    }
    return out;
}

std::string encode_utf8(const std::u32string& s) {
    std::string out;
    for (char32_t cp : s) {
        if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) cp = 0xFFFD;
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

std::size_t length(const std::string& s) { return decode_utf8(s).size(); }

std::string to_lower(const std::string& s) {
    std::u32string w = decode_utf8(s);
    for (char32_t& c : w) c = lower_cp(c);
    return encode_utf8(w);
}

std::vector<std::string> tokenize(const std::string& s) {
    std::vector<std::string> tokens;
    std::u32string cur;
    auto flush = [&]() {
        if (!cur.empty()) {
            tokens.push_back(encode_utf8(cur));
            cur.clear();
        }
    };
    for (char32_t c : decode_utf8(s)) {
        c = lower_cp(c);
        if (c == 0x451) c = 0x435;  // ё -> е
        bool word = (c >= U'a' && c <= U'z') || (c >= U'0' && c <= U'9') || (c >= 0x430 && c <= 0x44F);
        if (word) {
            cur.push_back(c);
        } else {
            flush();
        }
    }
    flush();
    return tokens;
}

std::string stem(const std::string& token) {
    static const std::vector<std::u32string> ru = {
        U"ами", U"ями", U"ого", U"его", U"ому", U"ему", U"ыми", U"ими", U"ых", U"их", U"ым", U"им",
        U"ов",  U"ев",  U"ей",  U"ом",  U"ем",  U"ах",  U"ях",  U"ую", U"юю", U"ая", U"яя", U"ое",
        U"ее",  U"ые",  U"ие",  U"ый",  U"ий",  U"ой",  U"ам",  U"ям", U"ою", U"ею", U"ия", U"ья",
        U"ть",  U"ти",  U"ют",  U"ут",  U"ет",  U"ит",  U"ал",  U"ял", U"ла", U"ли", U"ло", U"а",
        U"я",   U"у",   U"ю",   U"ы",   U"и",   U"е",   U"о",   U"ь",  U"й"};
    static const std::vector<std::u32string> en = {U"ing", U"ed", U"s"};

    std::u32string w = decode_utf8(token);
    if (w.empty()) return token;
    const std::vector<std::u32string>& suffixes = is_cyrillic(w[0]) ? ru : en;

    std::size_t best = 0;
    for (const std::u32string& suf : suffixes) {
        if (suf.size() <= best || w.size() < suf.size() + 3) continue;
        if (w.compare(w.size() - suf.size(), suf.size(), suf) != 0) continue;
        if (suf == U"s" && w[w.size() - 2] == U's') continue;  // class, process
        best = suf.size();
    }
    w.erase(w.size() - best);
    return encode_utf8(w);
}

std::vector<std::string> normalized_terms(const std::string& s) {
    std::vector<std::string> terms = tokenize(s);
    for (std::string& t : terms) t = stem(t);
    return terms;
}

std::size_t edit_distance(const std::string& a, const std::string& b) {
    std::u32string x = decode_utf8(a);
    std::u32string y = decode_utf8(b);
    std::vector<std::size_t> prev(y.size() + 1), cur(y.size() + 1);
    for (std::size_t j = 0; j <= y.size(); ++j) prev[j] = j;
    for (std::size_t i = 1; i <= x.size(); ++i) {
        cur[0] = i;
        for (std::size_t j = 1; j <= y.size(); ++j) {
            std::size_t sub = prev[j - 1] + (x[i - 1] == y[j - 1] ? 0 : 1);
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, sub});
        }
        std::swap(prev, cur);
    }
    return prev[y.size()];
}

bool within_one_edit(const std::u32string& a, const std::u32string& b) {
    const auto& shorter = a.size() <= b.size() ? a : b;
    const auto& longer = a.size() <= b.size() ? b : a;
    const auto extra = longer.size() - shorter.size();
    if (extra > 1) return false;

    const auto mismatch = std::mismatch(shorter.begin(), shorter.end(), longer.begin());
    if (mismatch.first == shorter.end()) return true;
    return std::equal(mismatch.first + (extra == 0), shorter.end(), mismatch.second + 1);
}

}  // namespace text
