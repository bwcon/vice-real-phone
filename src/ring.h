// The sound of the real phone in the game: short bell notes, made here, so there is no sound file.
#pragma once
#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

struct Note {
    float start, pitch;
};

inline std::vector<uint8_t> make_wav(float seconds, std::initializer_list<Note> notes) {
    constexpr int rate = 44100;
    std::vector<float> sound(size_t(seconds * rate));
    for (const Note &n : notes)
        for (size_t i = size_t(n.start * rate); i < sound.size(); ++i) {
            const float t = float(i) / rate - n.start, w = 6.2831853f * n.pitch * t;
            sound[i] += std::min(t * 400, 1.0f) * (std::exp(-t * 7) * std::sin(w) + 0.35f * std::exp(-t * 22) * std::sin(w * 3.93f));
        }
    const uint32_t bytes = uint32_t(sound.size() * 2);
    std::vector<uint8_t> wav(44 + bytes);
    const auto put = [&](size_t at, auto v) { std::memcpy(&wav[at], &v, sizeof v); };
    std::memcpy(&wav[0], "RIFF", 4), put(4, 36 + bytes), std::memcpy(&wav[8], "WAVEfmt ", 8);
    put(16, uint32_t(16)), put(20, uint16_t(1)), put(22, uint16_t(1)), put(24, uint32_t(rate)), put(28, uint32_t(rate * 2));
    put(32, uint16_t(2)), put(34, uint16_t(16)), std::memcpy(&wav[36], "data", 4), put(40, bytes);
    for (size_t i = 0; i < sound.size(); ++i) put(44 + i * 2, int16_t(std::clamp(sound[i] * 0.3f, -1.0f, 1.0f) * 32000));
    return wav;
}

inline void play_ring() {
    static const auto wav = make_wav(2.4f, {{0.00f, 1046.5f}, {0.12f, 1318.5f}, {0.24f, 1568.0f}, {0.36f, 1318.5f},
                                            {0.72f, 1046.5f}, {0.84f, 1318.5f}, {0.96f, 1568.0f}, {1.08f, 2093.0f}});
    PlaySoundA(reinterpret_cast<const char *>(wav.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_LOOP | SND_NODEFAULT);
}
inline void play_message() {
    static const auto wav = make_wav(0.7f, {{0.00f, 1568.0f}, {0.11f, 2093.0f}});
    PlaySoundA(reinterpret_cast<const char *>(wav.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}
inline void stop_sound() { PlaySoundA(nullptr, nullptr, 0); }
