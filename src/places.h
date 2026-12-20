// Where a card stands at the top right. All Vice City mods in one game share this list, so that
// no card covers another one: each card stands below the older ones, from whichever mod.
#pragma once
#include <windows.h>

#include <string>

struct CardPlace {          // all zero: free
    volatile LONG64 until;  // GetTickCount64 when the card goes away. A place in the past is free.
    volatile LONG64 since;  // when it came: the older card is higher
    float height;           // with the gap below it, in lines of a 1080 screen
    float spare;
};
constexpr int kPlaces = 16;

inline CardPlace *card_places() {
    static CardPlace own[kPlaces];  // if there is no shared list
    static CardPlace *const places = [] {
        const std::wstring name = L"Local\\ViceCityModCards." + std::to_wstring(GetCurrentProcessId());
        // Open until the game ends.
        const HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof own, name.c_str());
        void *p = map ? MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof own) : nullptr;
        return p ? static_cast<CardPlace *>(p) : own;
    }();
    return places;
}

// One card. Call hold() in each frame while it shows, and leave() after that.
struct CardSpot {
    int place = -1;
    LONG64 until = 0, since = 0;  // since 0: the card does not show

    // Returns the top of the card, in lines of a 1080 screen.
    float hold(LONG64 now, float height, float top) {
        CardPlace *const all = card_places();
        if (!since) since = now;
        // It ends soon by itself, if the game stops to draw. Then another mod can have taken the place.
        const LONG64 next = now + 1000;
        if (place >= 0 && InterlockedCompareExchange64(&all[place].until, next, until) != until) place = -1;
        for (int i = 0; i < kPlaces && place < 0; ++i) {
            const LONG64 old = all[i].until;
            if (old <= now && InterlockedCompareExchange64(&all[i].until, next, old) == old) place = i;
        }
        until = next;
        if (place >= 0) all[place].since = since, all[place].height = height;
        for (int i = 0; i < kPlaces; ++i)
            if (i != place && all[i].until > now && (all[i].since < since || (all[i].since == since && i < place))) top += all[i].height;
        return top;
    }
    void leave() {
        if (place >= 0) InterlockedCompareExchange64(&card_places()[place].until, 0, until);
        *this = {};
    }
};
