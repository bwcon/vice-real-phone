// Keeps the mouse from the game while it controls the real phone.
// The controller and the keyboard always stay with the game.
// The runners read mouse buttons with GetAsyncKeyState and motion with GetRawInputData.
// Both are answered with "nothing" while g_block is true. Clicks and wheel also come as
// window messages: real_phone.cpp takes those.
#pragma once
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>

namespace game_input {

inline std::atomic<bool> g_block{false};
inline std::atomic<int> g_mouse_x{0}, g_mouse_y{0};       // motion since the last take
inline std::atomic<uint64_t> g_raw_seen{0};               // when the runner last read raw motion

constexpr int kMouseButtons[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};

// Puts `hook` in a slot of a function table, and keeps what was there.
template <class F> void patch(void **slot, F hook, std::atomic<F> &original) {
    DWORD before;
    if (!VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &before)) return;
    original = reinterpret_cast<F>(*slot);
    InterlockedExchangePointer(slot, reinterpret_cast<void *>(hook));
    VirtualProtect(slot, sizeof(void *), before, &before);
}

// The slot that the program's calls of an imported function go through.
inline void **import_slot(HMODULE program, const char *function) {
    auto *base = reinterpret_cast<uint8_t *>(program);
    const auto *nt = reinterpret_cast<IMAGE_NT_HEADERS *>(base + reinterpret_cast<IMAGE_DOS_HEADER *>(base)->e_lfanew);
    const auto &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return nullptr;
    for (auto *d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base + dir.VirtualAddress); d->Name; ++d) {
        if (!d->OriginalFirstThunk) continue;
        auto *name = reinterpret_cast<IMAGE_THUNK_DATA *>(base + d->OriginalFirstThunk);
        auto *slot = reinterpret_cast<IMAGE_THUNK_DATA *>(base + d->FirstThunk);
        for (; name->u1.AddressOfData; ++name, ++slot)
            if (!IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) &&
                !std::strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME *>(base + name->u1.AddressOfData)->Name, function))
                return reinterpret_cast<void **>(&slot->u1.Function);
    }
    return nullptr;
}

using KeyFn = SHORT(WINAPI *)(int);
using RawFn = UINT(WINAPI *)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
inline std::atomic<KeyFn> g_key{nullptr};
inline std::atomic<RawFn> g_raw{nullptr};

inline SHORT WINAPI key_hook(int vk) {
    if (g_block)
        for (const int button : kMouseButtons)
            if (vk == button) return 0;
    return g_key.load()(vk);
}

inline UINT WINAPI raw_hook(HRAWINPUT input, UINT command, LPVOID data, PUINT size, UINT header) {
    const UINT result = g_raw.load()(input, command, data, size, header);
    if (data && command == RID_INPUT && result != UINT(-1) && result >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE)) {
        auto *raw = static_cast<RAWINPUT *>(data);
        if (raw->header.dwType == RIM_TYPEMOUSE && g_block) {
            RAWMOUSE &m = raw->data.mouse;
            g_raw_seen = GetTickCount64();
            if (!(m.usFlags & MOUSE_MOVE_ABSOLUTE)) g_mouse_x += m.lLastX, g_mouse_y += m.lLastY;
            m = {};
        }
    }
    return result;
}

// Once only: if another mod hooks after us, hooking again would make a circle.
inline void install() {
    const HMODULE program = GetModuleHandleA(nullptr);
    if (void **slot = import_slot(program, "GetAsyncKeyState")) patch(slot, &key_hook, g_key);
    if (void **slot = import_slot(program, "GetRawInputData")) patch(slot, &raw_hook, g_raw);
}

}  // namespace game_input
