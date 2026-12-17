// The memory that the phone link program and the add-on in the game share.
// It holds the three newest pictures of the phone's screen, the touches on their way to
// the phone, and the names for calls and messages on their way to the game. Touches and
// these names are erased when the other side took them.
#pragma once
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>

constexpr int kPictureW = 512, kPictureH = 1024;  // the in-game phone's texture
constexpr size_t kPictureBytes = size_t(kPictureW) * kPictureH * 4;

struct Input {
    enum Kind : int32_t { None, Down, Up, Move, Scroll, Key, Back };
    int32_t kind;
    int32_t x, y;   // in pixels of the in-game phone's screen
    int32_t value;  // Scroll: notches up x 100, Key: Android key code
    int32_t side;   // Scroll: notches right x 100
};

struct Alert {
    enum Kind : int32_t { None, Message, Ringing, InCall, CallEnded };
    int32_t kind;
    char app[28], name[96];  // UTF-8, with a zero at the end
};

// A queue with one writer and one reader. A full queue drops what is new.
template <class T, uint32_t N> struct Queue {
    std::atomic<uint32_t> written, taken;
    T item[N];

    void put(const T &i) {
        const uint32_t n = written.load(std::memory_order_relaxed);
        if (n - taken.load(std::memory_order_acquire) >= N) return;
        item[n % N] = i;
        written.store(n + 1, std::memory_order_release);
    }
    bool take(T &i) {
        const uint32_t n = taken.load(std::memory_order_relaxed);
        if (n == written.load(std::memory_order_acquire)) return false;
        i = item[n % N];
        item[n % N] = {};
        taken.store(n + 1, std::memory_order_release);
        return true;
    }
};

struct Link {
    std::atomic<uint64_t> alive;     // GetTickCount64 of the link program, only while pictures come in
    std::atomic<uint32_t> game;      // process id of the game
    std::atomic<uint32_t> frame;     // number of the newest complete picture, 0: none
    char phone[64];                  // the phone's own name in UTF-8, written before the first picture
    uint8_t picture[3][kPictureBytes];  // RGBA, picture n is in place n % 3

    Queue<Input, 256> inputs;  // from the add-on
    Queue<Alert, 16> alerts;   // from the link program

    bool live() const { return frame && GetTickCount64() - alive < 2000; }

    // Link program: fill this, then call publish().
    uint8_t *next() { return picture[(frame + 1) % 3]; }
    void publish() {
        frame.store(frame + 1, std::memory_order_release);
        alive = GetTickCount64();
    }

    // Add-on: copies the newest picture if it is not number `seen`, rows `pitch` apart.
    bool read(uint32_t &seen, uint8_t *out, size_t pitch) const {
        for (int tries = 0; tries < 4; ++tries) {
            const uint32_t n = frame.load(std::memory_order_acquire);
            if (!n || n == seen) return false;
            for (int y = 0; y < kPictureH; ++y)
                std::memcpy(out + y * pitch, picture[n % 3] + size_t(y) * kPictureW * 4, size_t(kPictureW) * 4);
            std::atomic_thread_fence(std::memory_order_acquire);
            // Its place is written again only after two newer pictures are complete.
            if (frame.load(std::memory_order_relaxed) - n < 2) {
                seen = n;
                return true;
            }
        }
        return false;
    }
};

// The first of the two programs makes it, filled with zeros. It goes away with the last one.
inline Link *open_link() {
    const HANDLE map = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Link), "Local\\ViceRealPhone.4");
    return map ? static_cast<Link *>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Link))) : nullptr;
}
