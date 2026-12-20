// Puts the screen of a real phone on the in-game phone. The pictures come from the
// phone link program (phone_link.cpp) through shared memory. A ReShade add-on that
//  - finds the phone's screen among the color targets that the game draws into,
//  - copies our newest picture over it, at the moment when the game finishes
//    drawing it and before the game reads it,
//  - changes between the game's phone and ours with a held button, and has a hide key (buttons.h),
//  - sends the player's mouse to the link program while the player controls the real
//    phone, and keeps it from the game (game_input.h),
//  - rings and shows a card when the real phone gets a call or a message.
// It reads no game memory. While the switch is off, it copies nothing and blocks nothing.
#include <windows.h>
#include <d3d12.h>
#include <xinput.h>

#define ImTextureID ImU64
#include <imgui.h>
#include <reshade.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>

#include "buttons.h"
#include "game_input.h"
#include "label.h"
#include "link.h"
#include "phone_switch.h"
#include "places.h"
#include "ring.h"

extern "C" {
__declspec(dllexport) const char *NAME = "Vice Real Phone";
__declspec(dllexport) const char *DESCRIPTION = "A real phone screen on the in-game phone. Hold T.";
extern const size_t kBarrierSlot;
}

namespace {
namespace api = reshade::api;

// --- log -----------------------------------------------------------------------------------

FILE *g_log = nullptr;
std::mutex g_log_lock;
int g_lines = 0;

void say(const char *fmt, ...) {
    std::lock_guard lock(g_log_lock);
    if (!g_log || ++g_lines > 5000) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::fprintf(g_log, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list args;
    va_start(args, fmt);
    std::vfprintf(g_log, fmt, args);
    va_end(args);
    std::fputc('\n', g_log);
    std::fflush(g_log);
}

// --- our pictures --------------------------------------------------------------------------

constexpr UINT kPitch = (kPictureW * 4 + 255) & ~255u;
// One picture at most is made per present, so a picture that the card still reads
// is never overwritten: that needs 16 frames in flight.
// ponytail: no fence. Add one if a runner ever queues that many frames.
constexpr int kPictures = 16;

struct Pictures {
    ID3D12Device *device = nullptr;
    ID3D12Resource *buffer[kPictures] = {};
    uint8_t *data[kPictures] = {};
};
std::mutex g_pictures_lock;         // held to write into a picture, and to make or free them
Pictures g_pictures;
std::atomic<int> g_newest{-1};      // the newest complete picture
std::atomic<uint32_t> g_made{0};
std::atomic<bool> g_fresh{false};   // our picture was turned on: forget the old one
Link *g_link = nullptr;

// The pointer on the phone's screen: x, y, pressed, visible. Packed, so that it changes at once.
constexpr uint32_t pack(int x, int y, bool pressed) { return uint32_t(x) | uint32_t(y) << 12 | uint32_t(pressed) << 30 | 1u << 31; }
std::atomic<uint32_t> g_pointer{0};

void draw_pointer(uint8_t *out, uint32_t pointer) {
    const int cx = int(pointer & 0xfff), cy = int(pointer >> 12 & 0xfff);
    const uint32_t inner = pointer >> 30 & 1 ? 0xff008cffu : 0xffffffffu;  // orange while pressed
    for (int y = std::max(cy - 10, 0); y <= std::min(cy + 10, kPictureH - 1); ++y)
        for (int x = std::max(cx - 10, 0); x <= std::min(cx + 10, kPictureW - 1); ++x) {
            const int d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
            if (d <= 100) reinterpret_cast<uint32_t *>(out + size_t(y) * kPitch)[x] = d <= 49 ? inner : 0xff000000u;
        }
}
HANDLE g_present_event = nullptr;

// Shown while no phone is linked.
bool draw_notice(uint8_t *out) {
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), kPictureW, -kPictureH, 1, 32, BI_RGB};
    HDC dc = CreateCompatibleDC(nullptr);
    uint8_t *pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void **>(&pixels), nullptr, 0);
    HFONT font = CreateFontA(-34, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Segoe UI");
    if (pixels) {
        SelectObject(dc, bitmap);
        SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(230, 230, 230));
        RECT area{40, 340, kPictureW - 40, kPictureH};
        DrawTextA(dc, "No phone is linked.\n\nStart the phone link program, and look at its window.", -1, &area,
                  DT_CENTER | DT_WORDBREAK);
        GdiFlush();
        for (size_t i = 3; i < kPictureBytes; i += 4) pixels[i] = 255;  // gray text: the color order does not matter
        for (int y = 0; y < kPictureH; ++y) std::memcpy(out + size_t(y) * kPitch, pixels + size_t(y) * kPictureW * 4, size_t(kPictureW) * 4);
    }
    DeleteDC(dc);
    DeleteObject(font);
    if (bitmap) DeleteObject(bitmap);
    return pixels != nullptr;
}

void make_pictures() {
    int next = 0;
    uint32_t seen = 0, drawn = 0;
    bool notice = false, linked = false;
    for (;;) {
        WaitForSingleObject(g_present_event, INFINITE);
        if (g_fresh.exchange(false)) seen = 0, notice = false;
        std::lock_guard lock(g_pictures_lock);
        uint8_t *const to = g_pictures.data[next];
        if (!to) continue;
        const bool live = g_link && g_link->live();
        if (live != linked) say("phone link %s", live ? "works" : "is off");
        linked = live;
        if (live) {
            notice = false;
            const uint32_t pointer = g_pointer;
            if (pointer != drawn) seen = 0;  // the same picture again, with the pointer in its new place
            if (!g_link->read(seen, to, kPitch)) continue;  // nothing new
            if (pointer) draw_pointer(to, pointer);
            drawn = pointer;
        } else {
            seen = 0;
            if (notice || !draw_notice(to)) continue;
            notice = true;
        }
        ++g_made;
        g_newest.store(next, std::memory_order_release);
        next = (next + 1) % kPictures;
    }
}

void free_pictures() {
    std::lock_guard lock(g_pictures_lock);
    g_newest = -1;
    for (auto *b : g_pictures.buffer)
        if (b) b->Release();
    g_pictures = {};
}

void create_pictures(ID3D12Device *device) {
    std::lock_guard lock(g_pictures_lock);
    if (g_pictures.device) return;
    g_pictures.device = device;
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = UINT64(kPitch) * kPictureH, desc.Height = 1, desc.DepthOrArraySize = 1, desc.MipLevels = 1;
    desc.SampleDesc.Count = 1, desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const D3D12_RANGE no_read{0, 0};
    for (int i = 0; i < kPictures; ++i) {
        const HRESULT made = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                             D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                             IID_PPV_ARGS(&g_pictures.buffer[i]));
        if (FAILED(made) || FAILED(g_pictures.buffer[i]->Map(0, &no_read, reinterpret_cast<void **>(&g_pictures.data[i]))))
            return say("cannot make picture buffer %d (%lx)", i, made);
    }
    static std::once_flag once;
    std::call_once(once, [] {
        g_link = open_link();
        if (g_link) g_link->game = GetCurrentProcessId();
        else say("cannot open the shared memory (error %lu)", GetLastError());
        g_present_event = CreateEventA(nullptr, FALSE, FALSE, nullptr);
        std::thread(make_pictures).detach();  // the module is pinned, so the code stays loaded
    });
}

// --- the phone's screen among the game's targets -------------------------------------------

std::shared_mutex g_lock;                              // the maps below, and the buffers while they are recorded
std::unordered_map<uint64_t, bool> g_targets;          // by native resource: is it the phone's screen?
std::atomic<uint32_t> g_frame{100};
std::atomic<uint32_t> g_phone_frame{0};                // the last frame that drew the phone's screen
std::atomic<bool> g_android{false};
std::atomic<uint32_t> g_painted{0};

void add_target(api::device *device, api::resource resource) {
    const api::resource_desc desc = device->get_resource_desc(resource);
    const auto &t = desc.texture;
    const auto format = uint32_t(t.format);
    const bool flat = desc.type == api::resource_type::texture_2d && t.samples == 1 && t.depth_or_layers == 1;
    const bool rgba = format >= DXGI_FORMAT_R8G8B8A8_TYPELESS && format <= DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    const bool phone = flat && rgba && t.levels == 1 && t.width == UINT(kPictureW) && t.height == UINT(kPictureH);
    {
        std::unique_lock lock(g_lock);
        if (!g_targets.emplace(resource.handle, phone).second) return;
        // Another runner can use another size: log everything that looks like a phone.
        static std::set<std::tuple<uint32_t, uint32_t, uint32_t>> told;
        if (flat && t.width >= 256 && t.height * 10 >= t.width * 15 && told.emplace(t.width, t.height, format).second)
            say("portrait target %ux%u format %u, %u mips%s", t.width, t.height, format, t.levels,
                phone ? ": the phone" : "");
    }
    if (phone) {
        g_phone_frame.store(g_frame, std::memory_order_relaxed);
        create_pictures(reinterpret_cast<ID3D12Device *>(device->get_native()));
    }
}

void on_bind(api::command_list *list, uint32_t count, const api::resource_view *views, api::resource_view) {
    api::device *device = list->get_device();
    if (device->get_api() != api::device_api::d3d12) return;
    for (uint32_t i = 0; i < count; ++i) {
        if (!views[i].handle) continue;
        const api::resource resource = device->get_resource_from_view(views[i]);
        if (!resource.handle) continue;
        bool known = false;
        {
            std::shared_lock lock(g_lock);
            if (auto t = g_targets.find(resource.handle); t != g_targets.end()) {
                known = true;
                if (t->second) g_phone_frame.store(g_frame, std::memory_order_relaxed);
            }
        }
        if (!known) add_target(device, resource);
    }
}

void on_destroy_resource(api::device *, api::resource resource) {
    {
        // Most resources are not targets: look first without stopping the others.
        std::shared_lock lock(g_lock);
        if (!g_targets.count(resource.handle)) return;
    }
    std::unique_lock lock(g_lock);
    g_targets.erase(resource.handle);
}

void on_destroy_device(api::device *device) {
    if (reinterpret_cast<ID3D12Device *>(device->get_native()) != g_pictures.device) return;
    std::unique_lock lock(g_lock);
    g_targets.clear();
    free_pictures();
}

// --- the copy ------------------------------------------------------------------------------

// ReShade reports a barrier after it was recorded and without its layouts. We
// need the moment before, when the target is still writable, so the call itself
// is hooked in the function table of the native command list. Direct3D gives each
// list its own table (inside the list), but the function in all of them is the same.
using BarrierFn = void(STDMETHODCALLTYPE *)(ID3D12GraphicsCommandList7 *, UINT32, const D3D12_BARRIER_GROUP *);
std::atomic<BarrierFn> g_barrier{nullptr};  // the real function
std::mutex g_hook_lock;

// Only barriers and a copy: these change no pipeline and no binding, so the
// runner's own record of the list's state stays true.
void paint(ID3D12GraphicsCommandList7 *list, ID3D12Resource *screen) {
    // A 3D build must give both eyes the same picture: choose it here by the eye's frame number.
    const int newest = g_newest.load(std::memory_order_acquire);
    if (newest < 0) return;
    const BarrierFn barrier = g_barrier.load(std::memory_order_acquire);
    D3D12_TEXTURE_BARRIER b{D3D12_BARRIER_SYNC_RENDER_TARGET, D3D12_BARRIER_SYNC_COPY,
                            D3D12_BARRIER_ACCESS_RENDER_TARGET, D3D12_BARRIER_ACCESS_COPY_DEST,
                            D3D12_BARRIER_LAYOUT_RENDER_TARGET, D3D12_BARRIER_LAYOUT_COPY_DEST,
                            screen, {0xffffffff}, D3D12_TEXTURE_BARRIER_FLAG_NONE};
    D3D12_BARRIER_GROUP group{D3D12_BARRIER_TYPE_TEXTURE, 1};
    group.pTextureBarriers = &b;
    barrier(list, 1, &group);

    const D3D12_TEXTURE_COPY_LOCATION to{screen, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION from{g_pictures.buffer[newest], D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    from.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, kPictureW, kPictureH, 1, kPitch};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);

    std::swap(b.SyncBefore, b.SyncAfter);
    std::swap(b.AccessBefore, b.AccessAfter);
    std::swap(b.LayoutBefore, b.LayoutAfter);
    barrier(list, 1, &group);
    g_painted.fetch_add(1, std::memory_order_relaxed);
}

void STDMETHODCALLTYPE hooked_barrier(ID3D12GraphicsCommandList7 *list, UINT32 count, const D3D12_BARRIER_GROUP *groups) {
    if (g_android.load(std::memory_order_relaxed)) {
        std::shared_lock lock(g_lock);
        for (UINT32 g = 0; g < count; ++g) {
            if (groups[g].Type != D3D12_BARRIER_TYPE_TEXTURE) continue;
            for (UINT32 i = 0; i < groups[g].NumBarriers; ++i) {
                const D3D12_TEXTURE_BARRIER &b = groups[g].pTextureBarriers[i];
                if (b.LayoutBefore != D3D12_BARRIER_LAYOUT_RENDER_TARGET || b.LayoutAfter == D3D12_BARRIER_LAYOUT_RENDER_TARGET)
                    continue;
                if (b.SyncBefore == D3D12_BARRIER_SYNC_SPLIT || b.AccessBefore == D3D12_BARRIER_ACCESS_NO_ACCESS) continue;
                if (auto t = g_targets.find(reinterpret_cast<uint64_t>(b.pResource)); t != g_targets.end() && t->second)
                    paint(list, b.pResource);
            }
        }
    }
    g_barrier.load(std::memory_order_acquire)(list, count, groups);
}

// Runs when a list is made and at each reset, so a new table is never missed.
void hook_list(api::command_list *list) {
    if (list->get_device()->get_api() != api::device_api::d3d12) return;
    auto *base = reinterpret_cast<ID3D12GraphicsCommandList *>(list->get_native());
    ID3D12GraphicsCommandList7 *list7 = nullptr;
    if (!base || FAILED(base->QueryInterface(IID_PPV_ARGS(&list7)))) return;
    void **slot = *reinterpret_cast<void ***>(list7) + kBarrierSlot;
    list7->Release();
    const auto hook = reinterpret_cast<void *>(&hooked_barrier);
    if (*slot == hook) return;
    std::lock_guard lock(g_hook_lock);
    if (*slot == hook) return;
    const auto found = reinterpret_cast<BarrierFn>(*slot);
    if (const BarrierFn known = g_barrier; known && known != found) {
        static bool told = false;
        if (!told) say("a second barrier function exists: its lists are not hooked");
        told = true;
        return;
    }
    DWORD before;
    if (!VirtualProtect(slot, sizeof(void *), PAGE_EXECUTE_READWRITE, &before))
        return say("cannot hook the barrier call (error %lu)", GetLastError());
    g_barrier.store(found, std::memory_order_release);
    InterlockedExchangePointer(slot, hook);
    VirtualProtect(slot, sizeof(void *), before, &before);
}

// --- buttons, touches and text -------------------------------------------------------------

PhoneSwitch g_switch;  // present thread only
bool g_open = false;
uint64_t g_label_until = 0;  // the text shows a moment after "hide", also without the in-game phone
// The player's buttons, from the ini file. Present thread only.
Buttons g_keys, g_pad;
bool g_pad_here = false, g_new_buttons = false;
std::string g_ini;

bool g_auto = false;  // the self-test: everything is on, with no buttons and no focus

std::mutex g_send_lock;
std::atomic<bool> g_capture{false};     // the mouse goes to the real phone
std::atomic<bool> g_mouse_down{false};
std::atomic<int> g_px{kPictureW / 2}, g_py{kPictureH / 2};

void send(Input::Kind kind, int value = 0, int side = 0) {
    std::lock_guard lock(g_send_lock);
    // Nobody listens if no phone is linked: drop it.
    if (g_link && g_link->live()) g_link->inputs.put({kind, g_px, g_py, value, side});
}

// Windows that had the focus while the player used the phone.
struct Window {
    HWND handle;
    WNDPROC original;
};
Window g_windows[4];
std::atomic<int> g_window_count{0};

// True: the message was for the phone, and the game does not get it.
bool phone_message(UINT message, WPARAM w) {
    if (!g_capture) return false;
    switch (message) {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: return g_mouse_down = true;
        case WM_LBUTTONUP: return g_mouse_down = false;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK: return send(Input::Back), true;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONDBLCLK: return true;
        case WM_MOUSEWHEEL: return send(Input::Scroll, GET_WHEEL_DELTA_WPARAM(w) * 100 / WHEEL_DELTA), true;
        default: return false;
    }
}

LRESULT CALLBACK window_hook(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (phone_message(message, w)) return 0;
    for (int i = 0; i < g_window_count; ++i)
        if (g_windows[i].handle == window) return CallWindowProcW(g_windows[i].original, window, message, w, l);
    return DefWindowProcW(window, message, w, l);
}

void watch_window(HWND window) {
    const int n = g_window_count;
    for (int i = 0; i < n; ++i)
        if (g_windows[i].handle == window) return;
    if (!window || n == int(std::size(g_windows))) return;
    g_windows[n] = {window, reinterpret_cast<WNDPROC>(GetWindowLongPtrW(window, GWLP_WNDPROC))};
    g_window_count = n + 1;
    SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&window_hook));
}

int pad_buttons() {
    using GetState = DWORD(WINAPI *)(DWORD, XINPUT_STATE *);
    static const auto get = reinterpret_cast<GetState>(
        reinterpret_cast<void *>(GetProcAddress(LoadLibraryA("xinput1_4.dll"), "XInputGetState")));
    static uint64_t again = 0;  // asking for a pad that is not there is slow
    const uint64_t now = GetTickCount64();
    XINPUT_STATE state{};
    if (!get || now < again) return 0;
    g_pad_here = get(0, &state) == ERROR_SUCCESS;
    if (g_pad_here)
        return state.Gamepad.wButtons | (state.Gamepad.bLeftTrigger > 128 ? kLeftTrigger : 0) | (state.Gamepad.bRightTrigger > 128 ? kRightTrigger : 0);
    again = now + 2000;
    return 0;
}

// Moves the pointer with the mouse and sends touches. Present thread, once per frame.
void use_phone(bool capture) {
    static bool touching = false, captured = false;
    static float x = kPictureW / 2.0f, y = kPictureH / 2.0f;
    static POINT cursor{};
    const int raw_x = game_input::g_mouse_x.exchange(0), raw_y = game_input::g_mouse_y.exchange(0);
    POINT at{};
    GetCursorPos(&at);
    if (!capture) {
        if (touching) send(Input::Up);
        touching = captured = false;
        g_mouse_down = false;
        g_pointer = 0;
        return;
    }
    if (!captured) cursor = at;
    captured = true;

    // On the game's own menus the runner does not read raw motion: use the cursor there.
    const bool raw = GetTickCount64() - game_input::g_raw_seen < 250;
    x = std::clamp(x + (raw ? raw_x : at.x - cursor.x) * 0.5f, 0.0f, kPictureW - 1.0f);
    y = std::clamp(y + (raw ? raw_y : at.y - cursor.y) * 0.5f, 0.0f, kPictureH - 1.0f);
    cursor = at;
    const bool moved = int(x) != g_px || int(y) != g_py;
    g_px = int(x), g_py = int(y);

    const bool touch = g_mouse_down;
    if (touch != touching) send(touch ? Input::Down : Input::Up);
    else if (touch && moved) send(Input::Move);
    touching = touch;
    g_pointer = pack(g_px, g_py, touch);
}

// After the phone, the game gets the mouse when its buttons are up.
bool still_held() {
    for (const int button : game_input::kMouseButtons)
        if (GetAsyncKeyState(button) & 0x8000) return true;
    return false;
}

// Reads the ini file at the start, and again when the player saved it. True: it was read.
bool update_ini(uint64_t now) {
    static uint64_t next = 0;
    static FILETIME saved{};
    if (now < next) return false;
    next = now + 1000;
    WIN32_FILE_ATTRIBUTE_DATA file{};
    if (GetFileAttributesExA(g_ini.c_str(), GetFileExInfoStandard, &file) && CompareFileTime(&file.ftLastWriteTime, &saved) == 0) return false;
    for (const std::string &line : load_buttons(g_ini, g_keys, g_pad)) say("vice-real-phone.ini: unknown button in %s", line.c_str());
    say("vice-real-phone.ini is read");
    if (!GetFileAttributesExA(g_ini.c_str(), GetFileExInfoStandard, &file)) next = UINT64_MAX;  // cannot be written: keep the defaults
    saved = file.ftLastWriteTime;
    return true;
}

std::string upper(std::string s) {  // the name of a button, as on the key caps of the other mods
    for (char &c : s) c = c >= 'a' && c <= 'z' ? char(c - 32) : c;
    return s;
}

// The key hint of an action: its buttons, then what they do. Empty: it has none.
std::string hint(Action a, const char *what, const char *before = "HOLD" GAP) {
    const std::string &key = g_keys.combo[a].text, &pad = g_pad.combo[a].text;
    if (key.empty() && pad.empty()) return "";
    return GROUP + std::string(before) + (key.empty() ? "" : BUTTON(upper(key)) + GAP) +
           (pad.empty() ? "" : BUTTON(upper(pad)) + GAP) + what;
}

// One part of the bottom row of a call: the gamepad's button if there is one and a gamepad is there.
std::string call_button(Action a, const char *icon, const char *what) {
    const std::string &key = g_keys.combo[a].text, &pad = g_pad.combo[a].text;
    const std::string &name = key.empty() || (g_pad_here && !pad.empty()) ? pad : key;
    return name.empty() ? "" : GROUP BUTTON(upper(name)) + GAP + icon + GAP + what;
}

std::string call_row(const std::string &parts) { return parts.empty() ? "" : GROUP "HOLD" GAP + parts.substr(1); }

// --- calls and messages --------------------------------------------------------------------

// android.view.KeyEvent. While a phone rings, Android uses volume down to silence the ring only.
constexpr int kAnswer = 5, kHangUp = 6, kVolumeDown = 25;

// What the card shows now. Present thread only.
struct Card {
    Alert::Kind kind = Alert::None;
    std::vector<std::string> lines;
    uint64_t until = 0;  // 0: until the call changes
    uint32_t number = 0;
};
Card g_card;
bool g_in_call = false;  // hang up works, also after the card is gone

void buzz(bool on) {  // the controller shakes with the ring
    using SetState = DWORD(WINAPI *)(DWORD, XINPUT_VIBRATION *);
    static const auto set = reinterpret_cast<SetState>(
        reinterpret_cast<void *>(GetProcAddress(LoadLibraryA("xinput1_4.dll"), "XInputSetState")));
    static bool before = false;
    if (!set || on == before) return;
    before = on;
    XINPUT_VIBRATION v{WORD(on ? 30000 : 0), WORD(on ? 20000 : 0)};
    set(0, &v);
}

void show_card(Alert::Kind kind, std::vector<std::string> lines, uint64_t until) {
    if (g_card.kind == Alert::Ringing) stop_sound();
    g_card = {kind, std::move(lines), until, g_card.number + 1};
}

void update_alerts(uint64_t now, const std::function<bool(Action)> &pressed) {
    static uint64_t ring_start = 0;
    static bool dismissed = false;  // no more card and ring for this call
    std::string title;  // such as "Sam's Galaxy S23"
    if (g_link) title.assign(g_link->phone, strnlen(g_link->phone, sizeof g_link->phone));
    if (title.empty()) title = "Your real phone";
    Alert a;
    // A message waits while the phone rings or another card shows.
    const auto busy = [&] { return g_card.kind != Alert::None && g_card.until > now; };
    static std::deque<Alert> messages;
    while (g_link && g_link->alerts.take(a)) {
        a.app[sizeof a.app - 1] = a.name[sizeof a.name - 1] = 0;
        const std::string name = a.name[0] ? a.name : "Unknown number", app = a.app;
        const std::string from = app.empty() || app == "Phone" ? title : app + ", " + title;
        // The log gets no names.
        say("alert: %s%s", a.kind == Alert::Message ? "message" : a.kind == Alert::Ringing ? "ringing" : a.kind == Alert::InCall ? "in a call" : "call ended",
            g_switch.hidden ? " (hidden)" : "");
        if (a.kind == Alert::Message) {
            if (!g_switch.hidden && messages.size() < 8) messages.push_back(a);
        } else if (a.kind == Alert::Ringing) {
            g_in_call = false;
            const bool again = g_card.kind == Alert::Ringing;  // the name came a moment later
            if (g_switch.hidden || dismissed) continue;
            show_card(Alert::Ringing, {name + " is calling", from,
                                       call_row(call_button(kAnswerCall, ICON_ANSWER, "ANSWER") + call_button(kDeclineCall, ICON_HANG_UP, "DECLINE") +
                                                call_button(kDismissCall, ICON_DISMISS, "DISMISS"))}, 0);
            play_ring();
            if (!again) ring_start = now;
        } else if (a.kind == Alert::InCall) {
            g_in_call = true, dismissed = false;
            if (!g_switch.hidden) show_card(Alert::InCall, {"In a call with " + name, from,
                                                          call_row(call_button(kDeclineCall, ICON_HANG_UP, "HANG UP") + call_button(kDismissCall, ICON_DISMISS, "DISMISS"))}, now + 8000);
        } else {
            g_in_call = dismissed = false;
            if (g_card.kind == Alert::Ringing || g_card.kind == Alert::InCall) show_card(Alert::None, {}, 0);
        }
    }
    if (g_switch.hidden) {
        messages.clear();
        if (g_card.kind != Alert::None) show_card(Alert::None, {}, 0);
    }
    if (g_card.until && now >= g_card.until) show_card(Alert::None, {}, 0);
    if (!messages.empty() && g_card.kind != Alert::Ringing && !busy()) {
        const Alert &m = messages.front();
        show_card(Alert::Message, {m.name, std::string(m.app) + ", " + title, hint(kPhone, "", "OPEN YOUR PHONE AND HOLD" GAP)}, now + 6000);
        messages.pop_front();
        play_message();
    }

    static Hold dismiss;  // silences the ring here and on the phone, and the caller waits on
    if (dismiss.update(now, g_card.kind == Alert::Ringing || g_card.kind == Alert::InCall, pressed(kDismissCall))) {
        dismissed = g_card.kind == Alert::Ringing;
        if (dismissed) send(Input::Key, kVolumeDown);
        show_card(Alert::None, {}, 0);
    }

    const bool ringing = g_card.kind == Alert::Ringing;
    buzz(ringing && ((now - ring_start) % 2400 < 350 || ((now - ring_start) % 2400 > 700 && (now - ring_start) % 2400 < 1050)));
    static Hold answer, hang_up;
    if (answer.update(now, ringing, pressed(kAnswerCall) || (g_auto && ringing && now - ring_start > 50))) send(Input::Key, kAnswer);
    if (hang_up.update(now, ringing || g_in_call, pressed(kDeclineCall))) send(Input::Key, kHangUp);
}

void on_present(api::command_queue *, api::swapchain *swapchain, const api::rect *, const api::rect *, uint32_t,
                const api::rect *) {
    if (swapchain->get_device()->get_api() != api::device_api::d3d12) return;
    const uint32_t frame = g_frame.fetch_add(1) + 1;
    const bool open = frame - g_phone_frame < 30;
    if (open != g_open) say("frame %u: the phone's screen %s", frame, open ? "starts" : "stops");
    g_open = open;
    static std::once_flag hooked;
    std::call_once(hooked, game_input::install);

    const HWND front = GetForegroundWindow();
    DWORD owner = 0;
    GetWindowThreadProcessId(front, &owner);
    const bool focus = owner == GetCurrentProcessId();
    const int pad = focus ? pad_buttons() : 0;
    const auto pressed = [&](Action a) {
        return focus && (g_keys.held(a, [](int k) { return (GetAsyncKeyState(k) & 0x8000) != 0; }) ||
                         g_pad.held(a, [&](int b) { return (pad & b) != 0; }));
    };

    const PhoneSwitch before = g_switch;
    const uint64_t now = GetTickCount64();
    g_new_buttons |= update_ini(now);
    g_switch.update(now, open, pressed(kPhone), pressed(kMouse), pressed(kHide));
    if (g_auto) g_switch.android = g_switch.control = open;
    if (g_switch.android && !before.android) g_newest = -1, g_fresh = true;
    g_android = g_switch.android;
    if (before.android != g_switch.android || before.hidden != g_switch.hidden || before.control != g_switch.control)
        say("frame %u: %s%s%s, %u copies and %u pictures so far", frame, g_switch.android ? "the real phone" : "the game's phone",
            g_switch.control ? " with control" : "", g_switch.hidden ? " (hidden)" : "", g_painted.load(), g_made.load());

    // If the link ends or the window loses the focus, the game has the mouse back at once.
    const bool capture = g_switch.control && (focus || g_auto) && g_link && g_link->live();
    static uint64_t released = 0;
    if (capture) {
        watch_window(focus ? front : static_cast<HWND>(swapchain->get_hwnd()));
        released = now;
    }
    if (capture != g_capture)
        say("the mouse goes to the %s (button hook %d, raw mouse hook %d)", capture ? "real phone" : "game",
            game_input::g_key != nullptr, game_input::g_raw != nullptr);
    g_capture = capture;
    use_phone(capture);
    if (game_input::g_block || capture)
        game_input::g_block = capture || (focus && now - released < 1500 && still_held());

    if (before.hidden != g_switch.hidden) g_label_until = now + 3000;
    update_alerts(now, pressed);

    // Pictures are made only while somebody can see them.
    if (g_switch.android && g_present_event) SetEvent(g_present_event);
}

// --- the cards at the top right -----------------------------------------------------------

struct Shown {
    float scale = 0;  // that it was made for
    float w = 0, h = 0, dot_x = 0, dot_y = 0, dot_r = 0;
    api::resource texture{};
    api::resource_view view{};
};
enum Text { Off, Control, Watch, Hidden, NoLink, kTexts };
Shown g_shown[kTexts], g_shown_card;

void free_label(api::device *device, Shown &s) {
    if (s.view.handle) device->destroy_resource_view(s.view);
    if (s.texture.handle) device->destroy_resource(s.texture);
    s = {};
}

void make_shown(api::effect_runtime *runtime, Shown &s, const std::vector<std::string> &lines, float scale, bool warn) {
    api::device *device = runtime->get_device();
    if (s.texture.handle) runtime->get_command_queue()->wait_idle();  // rare: a new card, or a new resolution
    free_label(device, s);
    s.scale = scale;
    const Label label = make_label(lines, scale, warn);
    const api::subresource_data data{const_cast<uint32_t *>(label.pixels.data()), uint32_t(label.w) * 4, 0};
    const api::resource_desc desc(uint32_t(label.w), uint32_t(label.h), 1, 1, api::format::r8g8b8a8_unorm, 1,
                                  api::memory_heap::default_, api::resource_usage::shader_resource);
    if (!device->create_resource(desc, &data, api::resource_usage::shader_resource, &s.texture) ||
        !device->create_resource_view(s.texture, api::resource_usage::shader_resource,
                                      api::resource_view_desc(api::format::r8g8b8a8_unorm), &s.view))
        return say("cannot make a card"), free_label(device, s), void(s.scale = scale);
    s.w = float(label.w), s.h = float(label.h), s.dot_x = label.dot_x, s.dot_y = label.dot_y, s.dot_r = label.dot_r;
}

// A card on the screen: it comes in from the right, and moves up when an older card goes away.
struct Slot {
    CardSpot spot;
    float y = -1;
    uint64_t at = 0;

    void draw(const Shown &s, float width, float lines, uint64_t now, uint64_t until, uint32_t dot) {
        // `lines`: pixels for one line of a 1080 screen. A narrow picture has smaller cards, but the same lines.
        const float top = spot.hold(LONG64(now), (s.h + kCardGap * s.scale) / lines, kCardEdge * s.scale / lines) * lines;
        y = y < 0 ? top : y + (top - y) * (1 - std::exp(-float(std::min<uint64_t>(now - at, 100)) * 0.022f));
        at = now;
        const float in = std::min(1.0f, float(now - uint64_t(spot.since)) / 250), late = (1 - in) * (1 - in) * (1 - in);
        const float seen = until ? std::min(in, float(until > now ? until - now : 0) / 300) : in;
        const float left = std::floor(width - s.w - (kCardEdge - 36 * late) * s.scale), up = std::floor(y + 0.5f);
        ImDrawList *const list = ImGui::GetBackgroundDrawList(nullptr);
        if (s.view.handle) list->AddImage(s.view.handle, ImVec2(left, up), ImVec2(left + s.w, up + s.h), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(seen * 255)));
        if (dot) list->AddCircleFilled(ImVec2(left + s.dot_x, up + s.dot_y), s.dot_r, dot);
    }
    void leave() { spot.leave(), y = -1; }
};

void on_overlay(api::effect_runtime *runtime) {
    static Slot status, alert;
    const uint64_t now = GetTickCount64();
    const bool label = g_open || now < g_label_until, card = g_card.kind != Alert::None;
    if (!label) status.leave();
    if (!card) alert.leave();
    if (!label && !card) return;
    uint32_t width = 0, height = 0;
    runtime->get_screenshot_width_and_height(&width, &height);
    if (!width || !height) return;
    const float lines = float(height) / 1080, scale = lines * std::min(1.0f, float(width) / lines / 1536);
    if (g_new_buttons)
        for (Shown &s : g_shown) s.scale = 0;  // the texts name the buttons: make them again
    g_new_buttons = false;
    if (label) {
        const Text text = g_switch.hidden                                   ? Hidden
                          : g_switch.android && !(g_link && g_link->live()) ? NoLink
                          : g_switch.control                                ? Control
                          : g_switch.android                                ? Watch
                                                                            : Off;
        Shown &s = g_shown[text];
        if (s.scale != scale) {
            const std::string hide = hint(kHide, "HIDE", "");
            const std::vector<std::string> texts[kTexts] = {
                {"Real Phone", "", hint(kPhone, "YOUR PHONE") + hide},
                {"Real Phone", "The mouse moves on your phone", hint(kMouse, "MOUSE TO THE GAME") + hide},
                {"Real Phone", "The mouse moves in the game", hint(kMouse, "MOUSE TO THE PHONE") + hide},
                {"Real Phone is hidden", "No calls and no messages show", hint(kHide, "SHOW AGAIN", "")},
                {"No phone is linked", "Start the phone link program"}};
            make_shown(runtime, s, texts[text], scale, text == NoLink);
        }
        // Blinks while the real phone shows: pink if the mouse controls it, red if not.
        const uint32_t dot = now % 1000 >= 500 ? 0 : text == Control ? IM_COL32(255, 61, 139, 255) : text == Watch ? IM_COL32(255, 48, 48, 200) : 0;
        status.draw(s, float(width), lines, now, g_open ? 0 : g_label_until, dot);
    }
    if (card) {
        static uint32_t made = 0;
        if (made != g_card.number || g_shown_card.scale != scale) make_shown(runtime, g_shown_card, g_card.lines, scale, false);
        if (made != g_card.number && g_card.kind == Alert::Message) alert.leave();  // each message comes in as a new card
        made = g_card.number;
        alert.draw(g_shown_card, float(width), lines, now, g_card.until, 0);
    }
}

void on_destroy_runtime(api::effect_runtime *runtime) {
    for (Shown &s : g_shown) free_label(runtime->get_device(), s);
    free_label(runtime->get_device(), g_shown_card);
}

void open_files(HMODULE module) {
    char path[MAX_PATH];
    GetModuleFileNameA(module, path, MAX_PATH);
    std::string log(path);
    log = log.substr(0, log.find_last_of('\\') + 1) + "vice-real-phone.log";
    g_ini = log.substr(0, log.size() - 3) + "ini";
    // Appended and shared: a restart, or the launcher with the same ReShade, must not lose a test.
    g_log = _fsopen(log.c_str(), "a", _SH_DENYNO);
    SYSTEMTIME t;
    GetLocalTime(&t);
    if (g_log) std::fprintf(g_log, "\n=== %04d-%02d-%02d, process %lu\n", t.wYear, t.wMonth, t.wDay, GetCurrentProcessId());
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        if (!reshade::register_addon(module)) return FALSE;
        // The hooked function tables point into this file: it must stay loaded.
        HMODULE pinned;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                           reinterpret_cast<LPCSTR>(&hooked_barrier), &pinned);
        open_files(module);
        g_auto = GetEnvironmentVariableA("VICE_REAL_PHONE_AUTO", nullptr, 0) > 0;
        say("version 1.1.0");
        reshade::register_event<reshade::addon_event::init_command_list>(&hook_list);
        reshade::register_event<reshade::addon_event::reset_command_list>(&hook_list);
        reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(&on_bind);
        reshade::register_event<reshade::addon_event::destroy_resource>(&on_destroy_resource);
        reshade::register_event<reshade::addon_event::destroy_device>(&on_destroy_device);
        reshade::register_event<reshade::addon_event::present>(&on_present);
        reshade::register_event<reshade::addon_event::reshade_overlay>(&on_overlay);
        reshade::register_event<reshade::addon_event::destroy_effect_runtime>(&on_destroy_runtime);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_android = false;
        reshade::unregister_addon(module);
    }
    return TRUE;
}
