#include "text_utils.hpp"

#include <algorithm>

namespace text {

namespace {

char32_t ToLowerCodePoint(char32_t iCodePoint)
{
    if (iCodePoint >= U'A' && iCodePoint <= U'Z') {
        return iCodePoint + 32;
    }
    if (iCodePoint >= 0x410 && iCodePoint <= 0x42F) {
        return iCodePoint + 32; // А-Я
    }
    if (iCodePoint >= 0x400 && iCodePoint <= 0x40F) {
        return iCodePoint + 80; // Ѐ-Џ
    }
    return iCodePoint;
}

bool IsCyrillic(char32_t iCodePoint)
{
    return iCodePoint >= 0x430 && iCodePoint <= 0x45F;
}

} // namespace

std::u32string DecodeUtf8(const std::string& iText)
{
    std::u32string out;
    std::size_t i = 0;
    while (i < iText.size()) {
        unsigned char c = static_cast<unsigned char>(iText[i]);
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
        bool ok = i + len <= iText.size();
        for (std::size_t k = 1; ok && k < len; ++k) {
            unsigned char cc = static_cast<unsigned char>(iText[i + k]);
            if ((cc & 0xC0) != 0x80) {
                ok = false;
            } else {
                cp = (cp << 6) | (cc & 0x3F);
            }
        }
        if (!ok || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) || (cp >= 0xD800 && cp <= 0xDFFF) ||
            cp > 0x10FFFF) {
            out.push_back(0xFFFD);
            ++i;
            continue;
        }
        out.push_back(cp);
        i += len;
    }
    return out;
}

std::string EncodeUtf8(const std::u32string& iCodePoints)
{
    std::string out;
    for (char32_t cp : iCodePoints) {
        if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) {
            cp = 0xFFFD;
        }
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

std::size_t GetLength(const std::string& iText)
{
    return DecodeUtf8(iText).size();
}

std::string ToLower(const std::string& iText)
{
    std::u32string w = DecodeUtf8(iText);
    for (char32_t& c : w) {
        c = ToLowerCodePoint(c);
    }
    return EncodeUtf8(w);
}

std::vector<std::string> Tokenize(const std::string& iText)
{
    std::vector<std::string> tokens;
    std::u32string cur;
    auto flush = [&]() {
        if (!cur.empty()) {
            tokens.push_back(EncodeUtf8(cur));
            cur.clear();
        }
    };
    for (char32_t c : DecodeUtf8(iText)) {
        c = ToLowerCodePoint(c);
        if (c == 0x451) {
            c = 0x435; // ё -> е
        }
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

std::string Stem(const std::string& iToken)
{
    static const std::vector<std::u32string> ru = {
        U"ами", U"ями", U"ого", U"его", U"ому", U"ему", U"ыми", U"ими", U"ых", U"их", U"ым", U"им",
        U"ов",  U"ев",  U"ей",  U"ом",  U"ем",  U"ах",  U"ях",  U"ую",  U"юю", U"ая", U"яя", U"ое",
        U"ее",  U"ые",  U"ие",  U"ый",  U"ий",  U"ой",  U"ам",  U"ям",  U"ою", U"ею", U"ия", U"ья",
        U"ть",  U"ти",  U"ют",  U"ут",  U"ет",  U"ит",  U"ал",  U"ял",  U"ла", U"ли", U"ло", U"а",
        U"я",   U"у",   U"ю",   U"ы",   U"и",   U"е",   U"о",   U"ь",   U"й"};
    static const std::vector<std::u32string> en = {U"ing", U"ed", U"s"};

    std::u32string w = DecodeUtf8(iToken);
    if (w.empty()) {
        return iToken;
    }
    const std::vector<std::u32string>& suffixes = IsCyrillic(w[0]) ? ru : en;

    std::size_t best = 0;
    for (const std::u32string& suf : suffixes) {
        if (suf.size() <= best || w.size() < suf.size() + 3) {
            continue;
        }
        if (w.compare(w.size() - suf.size(), suf.size(), suf) != 0) {
            continue;
        }
        if (suf == U"s" && w[w.size() - 2] == U's') {
            continue; // class, process
        }
        best = suf.size();
    }
    w.erase(w.size() - best);
    return EncodeUtf8(w);
}

std::vector<std::string> GetNormalizedTerms(const std::string& iText)
{
    std::vector<std::string> terms = Tokenize(iText);
    for (std::string& t : terms) {
        t = Stem(t);
    }
    return terms;
}

std::size_t GetEditDistance(const std::string& iFirst, const std::string& iSecond)
{
    std::u32string x = DecodeUtf8(iFirst);
    std::u32string y = DecodeUtf8(iSecond);
    std::vector<std::size_t> prev(y.size() + 1), cur(y.size() + 1);
    for (std::size_t j = 0; j <= y.size(); ++j) {
        prev[j] = j;
    }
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

bool IsWithinOneEdit(const std::u32string& iFirst, const std::u32string& iSecond)
{
    const auto& shorter = iFirst.size() <= iSecond.size() ? iFirst : iSecond;
    const auto& longer = iFirst.size() <= iSecond.size() ? iSecond : iFirst;
    const auto extra = longer.size() - shorter.size();
    if (extra > 1) {
        return false;
    }

    const auto mismatch = std::mismatch(shorter.begin(), shorter.end(), longer.begin());
    if (mismatch.first == shorter.end()) {
        return true;
    }
    return std::equal(mismatch.first + (extra == 0), shorter.end(), mismatch.second + 1);
}

} // namespace text
