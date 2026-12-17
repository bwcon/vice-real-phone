// Which keys and gamepad buttons do what. The player can change them in vice-real-phone.ini.
// A choice is one button, or buttons that are held together, such as "DPad Down+B".
#pragma once
#include <windows.h>
#include <xinput.h>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

enum Action { kPhone, kMouse, kHide, kAnswerCall, kDeclineCall, kDismissCall, kActions };
constexpr const char *kActionNames[kActions] = {"Phone", "Mouse", "Hide", "Answer", "Decline", "Dismiss"};

// The triggers are not buttons for Windows: these bits are ours.
constexpr int kLeftTrigger = 1 << 16, kRightTrigger = 1 << 17;

constexpr char kDefaultIni[] =
    "; Buttons of Vice Real Phone. Save this file, and the game uses the change at once.\r\n"
    ";\r\n"
    "; Put a + between buttons that you hold together: Ctrl+H, or DPad Down+B.\r\n"
    "; Leave a line empty after the = to use no button for it.\r\n"
    "; If a name is not known, the normal button of that line is used.\r\n"
    ";\r\n"
    "; Phone    hold: the real phone or the game's phone\r\n"
    "; Mouse    hold: the mouse controls the real phone or the game\r\n"
    "; Hide     press: hide everything, also calls and messages\r\n"
    "; Answer   hold: answer a call\r\n"
    "; Decline  hold: decline a call, or hang up\r\n"
    "; Dismiss  hold: silence a call, but do not hang up\r\n"
    "\r\n"
    "; Names: A to Z, 0 to 9, F1 to F24, Num 0 to Num 9, Ctrl, Shift, Alt, Insert, Delete, Home, End,\r\n"
    "; PgUp, PgDn, Up, Down, Left, Right, Space, Tab, Enter, Backspace, Caps Lock, Pause\r\n"
    "[Keyboard]\r\n"
    "Phone=T\r\n"
    "Mouse=Insert\r\n"
    "Hide=End\r\n"
    "Answer=PgUp\r\n"
    "Decline=PgDn\r\n"
    "Dismiss=Delete\r\n"
    "\r\n"
    "; Names: A, B, X, Y, LB, RB, LT, RT, LS, RS (press the stick), Start, Back,\r\n"
    "; DPad Up, DPad Down, DPad Left, DPad Right\r\n"
    "; The game also gets these buttons. Choose buttons that do no harm in the game.\r\n"
    "[Gamepad]\r\n"
    "Phone=DPad Up\r\n"
    "Mouse=\r\n"
    "Hide=LS+RS\r\n"
    "Answer=\r\n"
    "Decline=\r\n"
    "Dismiss=\r\n";
constexpr const char *kDefaultKeys[kActions] = {"T", "Insert", "End", "PgUp", "PgDn", "Delete"};
constexpr const char *kDefaultPad[kActions] = {"DPad Up", "", "LS+RS", "", "", ""};

struct Button {
    std::string name;
    int code;
};

inline const std::vector<Button> &keyboard_names() {
    static const std::vector<Button> all = [] {
        std::vector<Button> b = {
            {"Ctrl", VK_CONTROL}, {"Shift", VK_SHIFT}, {"Alt", VK_MENU},   {"Insert", VK_INSERT},   {"Delete", VK_DELETE},
            {"Home", VK_HOME},    {"End", VK_END},     {"PgUp", VK_PRIOR}, {"PgDn", VK_NEXT}, {"Up", VK_UP},
            {"Down", VK_DOWN},    {"Left", VK_LEFT},   {"Right", VK_RIGHT}, {"Space", VK_SPACE},    {"Tab", VK_TAB},
            {"Enter", VK_RETURN}, {"Backspace", VK_BACK}, {"Caps Lock", VK_CAPITAL}, {"Pause", VK_PAUSE},
            {"Page Up", VK_PRIOR}, {"Page Down", VK_NEXT}};  // also understood, the first name shows
        for (char c = 'A'; c <= 'Z'; ++c) b.push_back({std::string(1, c), c});
        for (char c = '0'; c <= '9'; ++c) b.push_back({std::string(1, c), c}), b.push_back({std::string("Num ") + c, VK_NUMPAD0 + c - '0'});
        for (int f = 1; f <= 24; ++f) b.push_back({"F" + std::to_string(f), VK_F1 + f - 1});
        return b;
    }();
    return all;
}

inline const std::vector<Button> &gamepad_names() {
    static const std::vector<Button> all = {
        {"A", XINPUT_GAMEPAD_A}, {"B", XINPUT_GAMEPAD_B}, {"X", XINPUT_GAMEPAD_X}, {"Y", XINPUT_GAMEPAD_Y},
        {"LB", XINPUT_GAMEPAD_LEFT_SHOULDER}, {"RB", XINPUT_GAMEPAD_RIGHT_SHOULDER}, {"LT", kLeftTrigger}, {"RT", kRightTrigger},
        {"LS", XINPUT_GAMEPAD_LEFT_THUMB}, {"RS", XINPUT_GAMEPAD_RIGHT_THUMB}, {"Start", XINPUT_GAMEPAD_START}, {"Back", XINPUT_GAMEPAD_BACK},
        {"DPad Up", XINPUT_GAMEPAD_DPAD_UP}, {"DPad Down", XINPUT_GAMEPAD_DPAD_DOWN},
        {"DPad Left", XINPUT_GAMEPAD_DPAD_LEFT}, {"DPad Right", XINPUT_GAMEPAD_DPAD_RIGHT}};
    return all;
}

struct Combo {
    std::vector<int> codes;  // empty: no button
    std::string text;        // for the player, such as "DPad Down + B"
};

// False if a name is not known.
inline bool parse_combo(const std::string &text, const std::vector<Button> &names, Combo &combo) {
    const auto plain = [](const std::string &s) {  // "D-Pad down" is "DPad Down"
        std::string p;
        for (const char c : s)
            if (c != ' ' && c != '\t' && c != '-' && c != '_') p += c >= 'A' && c <= 'Z' ? char(c + 32) : c;
        return p;
    };
    combo = {};
    if (plain(text).empty()) return true;
    for (size_t a = 0; a <= text.size();) {
        const size_t b = std::min(text.find('+', a), text.size());
        const std::string name = plain(text.substr(a, b - a));
        const auto found = std::find_if(names.begin(), names.end(), [&](const Button &n) { return plain(n.name) == name; });
        if (found == names.end()) return false;
        const auto shown = std::find_if(names.begin(), names.end(), [&](const Button &n) { return n.code == found->code; });
        if (std::find(combo.codes.begin(), combo.codes.end(), found->code) == combo.codes.end())
            combo.codes.push_back(found->code), combo.text += (combo.text.empty() ? "" : " + ") + shown->name;
        a = b + 1;
    }
    return true;
}

// One device: the keyboard or the gamepad.
struct Buttons {
    Combo combo[kActions];

    // A larger choice wins: with "B" and "DPad Down+B", the two buttons together are not "B".
    bool held(int action, const std::function<bool(int)> &down) const {
        const auto all_down = [&](const Combo &c) { return !c.codes.empty() && std::all_of(c.codes.begin(), c.codes.end(), down); };
        const std::vector<int> &mine = combo[action].codes;
        if (!all_down(combo[action])) return false;
        for (const Combo &other : combo)
            if (other.codes.size() > mine.size() && all_down(other) && std::all_of(mine.begin(), mine.end(), [&](int code) {
                    return std::find(other.codes.begin(), other.codes.end(), code) != other.codes.end();
                }))
                return false;
        return true;
    }
};

// Makes the file if there is none. Returns the lines with a name that is not known.
inline std::vector<std::string> load_buttons(const std::string &path, Buttons &keys, Buttons &pad) {
    if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
        if (FILE *f = nullptr; fopen_s(&f, path.c_str(), "wb") == 0) std::fputs(kDefaultIni, f), std::fclose(f);
    std::vector<std::string> wrong;
    const auto load = [&](const char *section, Buttons &to, const char *const *defaults, const std::vector<Button> &names) {
        for (int i = 0; i < kActions; ++i) {
            char text[200];
            GetPrivateProfileStringA(section, kActionNames[i], defaults[i], text, sizeof text, path.c_str());
            if (parse_combo(text, names, to.combo[i])) continue;
            wrong.push_back(std::string(section) + ", " + kActionNames[i]);
            parse_combo(defaults[i], names, to.combo[i]);
        }
    };
    load("Keyboard", keys, kDefaultKeys, keyboard_names());
    load("Gamepad", pad, kDefaultPad, gamepad_names());
    return wrong;
}
