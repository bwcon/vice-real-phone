// Draws a card for the top right of the game, in the look of the menus of HUD Meters and
// Mission Replay: dark glass with round corners, a bar in two colors, and gray key caps.
// Sizes are in points: 1080 points are the height of the game's picture.
#pragma once
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

constexpr float kCardW = 520, kCardEdge = 40, kCardGap = 12;
constexpr int kBarTop[3] = {255, 61, 139}, kBarBottom[3] = {90, 123, 255}, kBarWarn[3] = {255, 176, 32};  // pink to blue, amber

struct Label {
    int w = 0, h = 0;
    float dot_x = 0, dot_y = 0, dot_r = 0;  // the place of the blinking dot after the title
    std::vector<uint32_t> pixels;
};

// Marks inside a line: a gap, the start of a new group, and a key cap around the name of a button.
#define GAP "\001"
#define GROUP "\002"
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

// Our own font is inside this file (font.rc). Only this process sees it.
inline bool card_font() {
    static const bool ok = [] {
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&card_font), &self);
        const HRSRC found = FindResourceW(self, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(10));  // RT_RCDATA
        const HGLOBAL data = found ? LoadResource(self, found) : nullptr;
        DWORD count = 0;
        return data && AddFontMemResourceEx(LockResource(data), SizeofResource(self, found), nullptr, &count) && count;
    }();
    return ok;
}

// Writes on a large black picture. Sizes are in its pixels, and `mid` is the middle of a capital letter.
struct Pen {
    enum Face { Own, Windows, Icons };
    const HDC dc = CreateCompatibleDC(nullptr);
    std::map<std::pair<int, int>, HFONT> fonts;

    Pen() { SetBkMode(dc, TRANSPARENT), SetTextAlign(dc, TA_BASELINE); }
    ~Pen() {
        DeleteDC(dc);
        for (const auto &f : fonts) DeleteObject(f.second);
    }
    void use(Face face, int em) {
        HFONT &f = fonts[{face, em}];
        if (!f) f = CreateFontW(-em, 0, 0, 0, face == Icons ? FW_BOLD : FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0,
                                face == Own ? L"Saira Condensed SemiBold" : face == Windows ? L"Segoe UI Semibold" : L"Segoe MDL2 Assets");
        SelectObject(dc, f);
    }
    GLYPHMETRICS ink(wchar_t c) {
        GLYPHMETRICS m{};
        const MAT2 same{{0, 1}, {0, 0}, {0, 0}, {0, 1}};
        if (GetGlyphOutlineW(dc, c, GGO_METRICS, &m, 0, nullptr, &same) == GDI_ERROR) m = {};
        return m;
    }
    // Plain text. Names can have letters that our font does not have: then all of it is in a font of Windows.
    int text(const std::wstring &s, int em, int x, int mid, COLORREF color, bool draw) {
        use(Own, em);
        std::vector<WORD> glyphs(s.size() + 1);
        const bool own = card_font() && GetGlyphIndicesW(dc, s.c_str(), int(s.size()), glyphs.data(), GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR &&
                         std::find(glyphs.begin(), glyphs.end(), WORD(0xffff)) == glyphs.end();
        if (!own) use(Windows, em = em * 85 / 100);
        SIZE size{};
        GetTextExtentPoint32W(dc, s.c_str(), int(s.size()), &size);
        SetTextColor(dc, color);
        if (draw) TextOutW(dc, x, mid + int(ink(L'H').gmBlackBoxY) / 2, s.c_str(), int(s.size()));
        return size.cx;
    }
    int icon(wchar_t c, int em, int x, int mid, bool draw) {  // placed by its ink: the empty part around each icon is different
        use(Icons, em);
        const GLYPHMETRICS m = ink(c);
        SetTextColor(dc, c == 0xe717 ? RGB(80, 255, 130) : c == 0xe778 ? RGB(255, 90, 100) : RGB(255, 255, 255));
        if (draw) TextOutW(dc, x - m.gmptGlyphOrigin.x, mid - int(m.gmBlackBoxY) / 2 + m.gmptGlyphOrigin.y, &c, 1);
        return int(m.gmBlackBoxX);
    }
    int cap(const std::wstring &name, int em, int x, int mid, bool draw) {
        const int cap_em = em * 17 / 22, side = em * 10 / 22, width = text(name, cap_em, 0, 0, 0, false) + 2 * side;
        if (draw) {
            SelectObject(dc, GetStockObject(NULL_PEN)), SelectObject(dc, GetStockObject(DC_BRUSH));
            SetDCBrushColor(dc, RGB(61, 61, 61));  // white, 24%
            RoundRect(dc, x, mid - em * 15 / 22, x + width, mid + em * 15 / 22, em * 10 / 22, em * 10 / 22);
            text(name, cap_em, x + side, mid, RGB(255, 255, 255), true);
        }
        return width;
    }
    // A part of a line with its marks and icons. Returns the width.
    int part(const std::wstring &s, int em, int left, int mid, COLORREF color, bool draw) {
        const auto special = [](wchar_t c) { return (c > 0 && c < 5) || (c >= 0xe700 && c < 0xe800); };
        int x = left;
        for (size_t a = 0, b; a < s.size(); a = b) {
            b = a + 1;
            if (s[a] == 3) {
                b = std::min(s.find(L'\4', a), s.size());
                x += cap(s.substr(a + 1, b - a - 1), em, x, mid, draw), ++b;
            } else if (s[a] == 1) {
                x += em * 8 / 22;
            } else if (special(s[a])) {
                if (s[a] >= 0xe700) x += icon(s[a], em, x, mid, draw);
            } else {
                while (b < s.size() && !special(s[b])) ++b;
                x += text(s.substr(a, b - a), em, x, mid, color, draw);
            }
        }
        return x - left;
    }
};

// `lines[0]` is the title. A line with GROUP has key hints, and the other lines are dim. Text is UTF-8.
// `scale`: pixels of the game's picture for one point. A line that is too long goes on in the next row.
inline Label make_label(const std::vector<std::string> &lines, float scale, bool warn = false) {
    constexpr int k = 4;  // drawn 4 times larger and made smaller: smooth and even letters
    const auto large = [&](float points) { return int(std::lround(points * scale * k)); };
    struct Row {
        std::vector<std::pair<int, std::wstring>> parts;  // with their place from the left
        float size, mid;
        COLORREF color;
    };
    std::vector<Row> rows;
    Pen pen;
    Label label;
    float y = 14;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].empty()) continue;
        const std::wstring line = wide(lines[i]);
        const bool keys = line.find(L'\2') != std::wstring::npos;
        const int most = large(kCardW - 64);
        float size = i == 0 ? 26.0f : 22.0f;
        // "HOLD" at the start is for all key hints: they get a little smaller if that keeps them in one row.
        const auto row_width = [&] { return pen.part(line, large(size), 0, 0, 0, false) + int(std::count(line.begin() + 1, line.end(), L'\2')) * large(size * 0.8f); };
        if (keys)
            while (size > 17 && row_width() > most) size -= 0.5f;
        const float step = i == 0 ? 32.0f : keys ? 38.0f : 28.0f;
        const int em = large(size), between = keys ? large(size * 0.8f) : pen.part(L"n n", em, 0, 0, 0, false) - pen.part(L"nn", em, 0, 0, 0, false);
        const COLORREF color = i == 0 || keys ? RGB(255, 255, 255) : RGB(158, 158, 158);  // white, 62%
        if (keys) y += 4;
        int x = 0;
        const auto add_row = [&] { rows.push_back({{}, size, y + step / 2, color}), y += step, x = 0; };
        add_row();
        for (size_t a = 0, b; a < line.size(); a = b + 1) {
            b = std::min(line.find(keys ? L'\2' : L' ', a), line.size());
            std::wstring part = line.substr(a, b - a);
            while (!part.empty()) {
                int width = pen.part(part, em, 0, 0, 0, false);
                if (x && x + width > most) add_row();
                size_t fits = part.size();
                if (!keys)  // a word without spaces that is longer than a row
                    while (width > most && fits > 1) {
                        fits -= fits > 2 && IS_LOW_SURROGATE(part[fits - 1]) ? 2 : 1;
                        width = pen.part(part.substr(0, fits), em, 0, 0, 0, false);
                    }
                rows.back().parts.push_back({x, part.substr(0, fits)});
                if (i == 0) label.dot_x = 36 * scale + float(x + width) / k + 14 * scale, label.dot_y = rows.back().mid * scale, label.dot_r = 5 * scale;
                x += width + between;
                part.erase(0, fits);
            }
        }
    }
    const float points = y + 14;
    label.w = int(std::lround(kCardW * scale)), label.h = int(std::lround(points * scale));
    label.pixels.assign(size_t(label.w) * label.h, 0);

    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), label.w * k, -label.h * k, 1, 32, BI_RGB};
    uint8_t *drawn = nullptr;  // on black: the brightest of its colors is the coverage
    const HBITMAP bitmap = CreateDIBSection(pen.dc, &info, DIB_RGB_COLORS, reinterpret_cast<void **>(&drawn), nullptr, 0);
    if (!drawn) return label;
    const HGDIOBJ before = SelectObject(pen.dc, bitmap);
    for (const Row &r : rows)
        for (const auto &[x, part] : r.parts) pen.part(part, large(r.size), large(36) + x, large(r.mid), r.color, true);
    GdiFlush();

    std::vector<float> ink(label.pixels.size() * 3);
    for (int row = 0; row < label.h * k; ++row)
        for (int x = 0; x < label.w * k; ++x)
            for (int c = 0; c < 3; ++c)  // a bitmap has blue first
                ink[(size_t(row / k) * label.w + x / k) * 3 + c] += drawn[(size_t(row) * label.w * k + x) * 4 + 2 - c] / (255.0f * k * k);
    SelectObject(pen.dc, before), DeleteObject(bitmap);

    // How much of a pixel is in a box with round corners. `in`: that much smaller on each side.
    const auto round_box = [](float px, float py, float x, float y0, float w, float h, float r, float in = 0) {
        const float dx = std::fabs(px - x - w / 2) - w / 2 + r, dy = std::fabs(py - y0 - h / 2) - h / 2 + r;
        const float away = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - r;
        return std::clamp(0.5f - away - in, 0.0f, 1.0f);
    };
    const float w = float(label.w), h = float(label.h), bar_h = h - 24 * scale;
    for (int row = 0; row < label.h; ++row)
        for (int x = 0; x < label.w; ++x) {
            const float px = float(x) + 0.5f, py = float(row) + 0.5f;
            const float glass = round_box(px, py, 0, 0, w, h, 12 * scale);
            const float edge = glass - round_box(px, py, 0, 0, w, h, 12 * scale, std::max(scale, 1.0f));
            const float bar = round_box(px, py, 14 * scale, 12 * scale, 6 * scale, bar_h, 3 * scale);
            const float down = std::clamp((py - 12 * scale) / bar_h, 0.0f, 1.0f);
            const float *const text = &ink[(size_t(row) * label.w + x) * 3];
            float color[3] = {28, 22, 30}, all = glass * 0.9f;
            for (float &c : color) c *= all;
            const auto over = [&](float a, const float (&add)[3]) {  // `add` is already times `a`
                for (int c = 0; c < 3; ++c) color[c] = color[c] * (1 - a) + add[c];
                all = all * (1 - a) + a;
            };
            const float light = 255 * 0.14f * edge;
            over(0.14f * edge, {light, light, light});
            float shade[3];
            for (int c = 0; c < 3; ++c) shade[c] = bar * (warn ? float(kBarWarn[c]) : float(kBarTop[c]) + float(kBarBottom[c] - kBarTop[c]) * down);
            over(bar, shade);
            over(std::min(std::max({text[0], text[1], text[2]}), 1.0f), {255 * text[0], 255 * text[1], 255 * text[2]});
            if (all <= 0) continue;
            uint32_t pixel = uint32_t(std::lround(all * 255)) << 24;
            for (int c = 0; c < 3; ++c) pixel |= uint32_t(std::clamp(std::lround(color[c] / all), 0l, 255l)) << 8 * c;
            label.pixels[size_t(row) * label.w + x] = pixel;
        }
    return label;
}
