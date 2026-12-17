// The small text block at the top right of the game, in the style of Mission Replay:
// a title, then dimmer lines. Sizes and colors are those of its drawStatus(). An alert also
// gets the dark box with the pink edge of its notes.
#pragma once
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

struct Label {
    int w = 0, h = 0;
    float dot_x = 0, dot_y = 0, dot_r = 0;  // the place of the blinking dot after the title
    std::vector<uint32_t> pixels;
};

// Marks inside a line: a gap, a wide gap, and a frame around the name of a button.
#define GAP "\001"
#define WIDE_GAP "\002"
#define BUTTON(name) "\003" + (name) + "\004"
// Characters of the Windows icon font. They can stand in any line.
#define ICON_ANSWER "\xee\x9c\x97"   // U+E717, a green phone
#define ICON_HANG_UP "\xee\x9d\xb8"  // U+E778, a red phone
#define ICON_DISMISS "\xee\x9c\x91"  // U+E711, a cross

inline std::wstring wide(const std::string &utf8) {
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), int(utf8.size()), nullptr, 0)), L' ');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), int(utf8.size()), w.data(), int(w.size()));
    return w;
}

// `lines[0]` is the title. Text is UTF-8. `screen` is the height of the game's picture in pixels.
inline Label make_label(const std::vector<std::string> &lines, int screen, bool box = false) {
    const auto size = [&](size_t i) { return std::max(int(std::lround(screen * (i == 0 ? 0.016 : i == 1 ? 0.014 : 0.013))), 9); };
    const auto row = [&](size_t i) { return size(i) + int(std::lround(screen * (i == 0 ? 0.004 : 0.005))); };
    constexpr int k = 4;  // drawn 4 times larger and made smaller: smooth and even letters
    const HDC dc = CreateCompatibleDC(nullptr);
    SetTextColor(dc, RGB(255, 255, 255));
    SetBkMode(dc, TRANSPARENT);
    const auto font = [&](size_t i, bool icon) {
        return CreateFontW(-size(i) * k, 0, 0, 0, icon ? FW_BOLD : FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0,
                           icon ? L"Segoe MDL2 Assets" : L"Segoe UI");
    };
    // Measures a line or draws it, with its top at `y`. Returns the width. All in pixels of the large picture.
    const auto line = [&](const std::wstring &s, int em, HFONT letters, HFONT icons, int left, int y, bool draw) {
        const int middle = y + em * 53 / 100;  // of a capital letter
        int x = left, frame = left;
        for (size_t a = 0, b; a < s.size(); a = b) {
            const wchar_t c = s[a];
            b = a + 1;
            if (c == 1) x += em * 45 / 100;
            else if (c == 2) x += em * 150 / 100;
            else if (c == 3) frame = x, x += em * 40 / 100;
            else if (c == 4) {
                x += em * 40 / 100;
                if (draw) RoundRect(dc, frame, middle - em * 70 / 100, x, middle + em * 76 / 100, em / 2, em / 2);
            } else if (c >= 0xe700 && c < 0xe800) {  // placed by its ink: the empty part around each icon is different
                SelectObject(dc, icons);
                SetTextColor(dc, c == 0xe717 ? RGB(80, 255, 130) : c == 0xe778 ? RGB(255, 90, 100) : RGB(255, 255, 255));
                GLYPHMETRICS ink{};
                const MAT2 same{{0, 1}, {0, 0}, {0, 0}, {0, 1}};
                TEXTMETRICW font_size{};
                GetTextMetricsW(dc, &font_size);
                if (GetGlyphOutlineW(dc, c, GGO_METRICS, &ink, 0, nullptr, &same) == GDI_ERROR) continue;
                const int top = middle - int(ink.gmBlackBoxY) / 2 - (font_size.tmAscent - ink.gmptGlyphOrigin.y);
                if (draw) TextOutW(dc, x - ink.gmptGlyphOrigin.x, top, &c, 1);
                x += int(ink.gmBlackBoxX);
            } else {
                while (b < s.size() && s[b] > 4 && !(s[b] >= 0xe700 && s[b] < 0xe800)) ++b;
                SelectObject(dc, letters);
                SetTextColor(dc, RGB(255, 255, 255));
                SIZE size{};
                GetTextExtentPoint32W(dc, &s[a], int(b - a), &size);
                if (draw) TextOutW(dc, x, y - em / 5, &s[a], int(b - a));
                x += size.cx;
            }
        }
        return x - left;
    };
    const int pad = box ? int(std::lround(screen * 0.011)) : 0, edge = box ? std::max(int(std::lround(screen * 0.003)), 2) : 0;
    std::vector<HFONT> fonts, icon_fonts;
    std::vector<std::wstring> text;
    std::vector<int> framed;  // a line with frames needs more room above it
    Label label;
    for (size_t i = 0; i < lines.size(); ++i) {
        fonts.push_back(font(i, false)), icon_fonts.push_back(font(i, true));
        text.push_back(wide(lines[i]));
        framed.push_back(text[i].find(L'\3') != std::wstring::npos ? size(i) * 6 / 10 : 0);
        const int width = (line(text[i], size(i) * k, fonts[i], icon_fonts[i], 0, 0, false) + k - 1) / k;
        if (i == 0) label.dot_r = size(0) * 0.24f, label.dot_x = width + size(0) * 1.2f, label.dot_y = size(0) * 0.62f;
        label.w = std::max(label.w, width + (i == 0 && !box ? size(0) * 2 : 0));
        label.h += row(i) + framed[i];
    }
    label.w += 4 + 2 * pad + edge, label.h += 4 + 2 * pad;

    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), label.w * k, -label.h * k, 1, 32, BI_RGB};
    uint8_t *drawn = nullptr;  // text on black: the brightest of its colors is the coverage
    const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void **>(&drawn), nullptr, 0);
    label.pixels.assign(size_t(label.w) * label.h, 0);
    if (drawn) {
        const HPEN pen = CreatePen(PS_SOLID | PS_INSIDEFRAME, k + k / 2, RGB(150, 150, 150));
        SelectObject(dc, bitmap), SelectObject(dc, pen), SelectObject(dc, GetStockObject(NULL_BRUSH));
        for (size_t i = 0, y = size_t(pad); i < lines.size(); y += size_t(row(i)), ++i) {
            y += size_t(framed[i]);
            line(text[i], size(i) * k, fonts[i], icon_fonts[i], k * (1 + pad + edge), int(y) * k, true);
        }
        GdiFlush();
        SelectObject(dc, GetStockObject(BLACK_PEN)), DeleteObject(pen);
        std::vector<float> coverage(size_t(label.w) * label.h), colors(coverage.size() * 3);
        for (int y = 0; y < label.h * k; ++y)
            for (int x = 0; x < label.w * k; ++x)
                for (int c = 0; c < 3; ++c)  // a bitmap has blue first
                    colors[(size_t(y / k) * label.w + x / k) * 3 + c] += drawn[(size_t(y) * label.w * k + x) * 4 + 2 - c] / (255.0f * k * k);
        for (size_t i = 0; i < coverage.size(); ++i) coverage[i] = std::max({colors[i * 3], colors[i * 3 + 1], colors[i * 3 + 2]});
        const auto cover = [&](int x, int y) { return x < 0 || y < 0 ? 0.0f : coverage[size_t(y) * label.w + x]; };
        size_t n = 0;
        for (int y = 0, end = row(0) + pad; y < label.h; ++y) {
            if (y >= end && n + 1 < lines.size()) ++n, end += row(n) + framed[n];
            const float strength = box ? 0.88f : n < 2 ? 0.75f : 0.52f;
            for (int x = 0; x < label.w; ++x) {
                const float a = cover(x, y) * strength;
                // A soft shadow keeps the text readable in front of a bright wall.
                const float shadow = std::max(cover(x - 1, y - 1), cover(x - 2, y - 2) * 0.5f) * 0.55f * strength;
                const float under = box ? (x < edge ? 1.0f : 0.91f) : shadow;  // what is behind the text
                const float all = a + under * (1 - a);
                if (all <= 0) continue;
                const float back[3] = {box ? x < edge ? 255.0f : 20.0f : 0.0f, box ? x < edge ? 60.0f : 16.0f : 0.0f,
                                       box ? x < edge ? 150.0f : 30.0f : 0.0f};
                uint32_t pixel = uint32_t(std::lround(all * 255)) << 24;
                for (int c = 0; c < 3; ++c) pixel |= uint32_t(std::lround((255 * strength * colors[(size_t(y) * label.w + x) * 3 + c] + back[c] * under * (1 - a)) / all)) << 8 * c;
                label.pixels[size_t(y) * label.w + x] = pixel;
            }
        }
    }
    DeleteDC(dc);
    if (bitmap) DeleteObject(bitmap);
    for (HFONT f : fonts) DeleteObject(f);
    for (HFONT f : icon_fonts) DeleteObject(f);
    return label;
}
