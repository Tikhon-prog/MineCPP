#pragma once

// Built-in 3x5 pixel font (upper case letters, digits, common punctuation) for
// the HUD, debug screen and menus. Lower case is drawn as upper case. Nothing
// is read from the Minecraft jar, so text works without any assets.

#include <array>
#include <cstddef>
#include <string_view>

namespace minecpp {

inline constexpr int kGlyphWidth = 3;
inline constexpr int kGlyphHeight = 5;

struct Glyph {
    std::array<bool, kGlyphWidth * kGlyphHeight> on{};   // row-major, row 0 = top

    [[nodiscard]] bool pixel(int x, int y) const {
        if (x < 0 || x >= kGlyphWidth || y < 0 || y >= kGlyphHeight) return false;
        return on[static_cast<std::size_t>(y * kGlyphWidth + x)];
    }
    [[nodiscard]] bool blank() const {
        for (const bool p : on) if (p) return false;
        return true;
    }
};

namespace detail {

struct GlyphSource {
    char c;
    const char* rows;   // 15 characters, '1' = lit, three per row
};

inline constexpr GlyphSource kGlyphSources[] = {
    {' ', "000000000000000"},
    {'0', "111101101101111"}, {'1', "010110010010111"}, {'2', "111001111100111"}, {'3', "111001111001111"},
    {'4', "101101111001001"}, {'5', "111100111001111"}, {'6', "111100111101111"}, {'7', "111001010010010"},
    {'8', "111101111101111"}, {'9', "111101111001111"},
    {'A', "010101111101101"}, {'B', "110101110101110"}, {'C', "011100100100011"}, {'D', "110101101101110"},
    {'E', "111100110100111"}, {'F', "111100110100100"}, {'G', "011100101101011"}, {'H', "101101111101101"},
    {'I', "111010010010111"}, {'J', "001001001101010"}, {'K', "101101110101101"}, {'L', "100100100100111"},
    {'M', "101111111101101"}, {'N', "110101101101101"}, {'O', "010101101101010"}, {'P', "110101110100100"},
    {'Q', "010101101110011"}, {'R', "110101110101101"}, {'S', "011100010001110"}, {'T', "111010010010010"},
    {'U', "101101101101111"}, {'V', "101101101101010"}, {'W', "101101111111101"}, {'X', "101101010101101"},
    {'Y', "101101010010010"}, {'Z', "111001010100111"},
    {'.', "000000000000010"}, {',', "000000000010100"}, {':', "000010000010000"}, {';', "000010000010100"},
    {'-', "000000111000000"}, {'+', "000010111010000"}, {'=', "000111000111000"}, {'/', "001001010100100"},
    {'(', "001010010010001"}, {')', "100010010010100"}, {'[', "011010010010011"}, {']', "110010010010110"},
    {'!', "010010010000010"}, {'?', "111001010000010"}, {'%', "101001010100101"}, {'_', "000000000000111"},
    {'*', "000101010101000"}, {'\'', "010010000000000"}, {'<', "001010100010001"}, {'>', "100010001010100"},
    {'#', "101111101111101"}, {'|', "010010010010010"},
};

inline Glyph make_glyph(const char* rows) {
    Glyph g;
    for (int i = 0; i < kGlyphWidth * kGlyphHeight; ++i) g.on[static_cast<std::size_t>(i)] = rows[i] == '1';
    return g;
}

inline const std::array<Glyph, 128>& glyph_table() {
    static const std::array<Glyph, 128> table = [] {
        std::array<Glyph, 128> t{};
        for (const GlyphSource& source : kGlyphSources) {
            t[static_cast<std::size_t>(source.c)] = make_glyph(source.rows);
        }
        // Lower case shares the upper case shapes.
        for (char c = 'a'; c <= 'z'; ++c) {
            t[static_cast<std::size_t>(c)] = t[static_cast<std::size_t>(c - 'a' + 'A')];
        }
        // Anything else (control and non-ASCII bytes) shows as '?'.
        for (std::size_t i = 0; i < t.size(); ++i) {
            const char c = static_cast<char>(i);
            const bool known = c == ' ' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
            if (known) continue;
            bool listed = false;
            for (const GlyphSource& source : kGlyphSources) listed = listed || source.c == c;
            if (!listed) t[i] = t[static_cast<std::size_t>('?')];
        }
        return t;
    }();
    return table;
}

}  // namespace detail

inline const Glyph& glyph_for(char c) {
    const auto index = static_cast<unsigned char>(c);
    return detail::glyph_table()[index < 128 ? index : static_cast<unsigned char>('?')];
}

// Width in font pixels of `text` (one blank column between glyphs).
inline int text_width(std::string_view text) {
    if (text.empty()) return 0;
    return static_cast<int>(text.size()) * (kGlyphWidth + 1) - 1;
}

}  // namespace minecpp
