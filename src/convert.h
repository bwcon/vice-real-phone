// Turns one decoded video picture (NV12) into the in-game phone's picture (RGBA):
// as large as fits, in the middle, black around it.
#pragma once
#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <cstring>

struct Nv12 {
    const uint8_t *y, *uv;
    int stride, w, h;
    bool bt709;  // else BT.601, both with the limited range of video
};

struct Fit {
    int left, top, w, h;
};

// Where a video of w x h is on the phone's screen of W x H.
inline Fit fit(int vw, int vh, int W, int H) {
    int w = W, h = int(int64_t(vh) * W / vw);
    if (h > H) h = H, w = int(int64_t(vw) * H / vh);
    // One pixel of difference is not worth a blurred picture.
    if (std::abs(w - vw) <= 2 && std::abs(h - vh) <= 2 && vw <= W && vh <= H) w = vw, h = vh;
    return {(W - w) / 2, (H - h) / 2, w, h};
}

inline void to_phone(const Nv12 &in, uint8_t *out, int W, int H) {
    const auto [left, top, w, h] = fit(in.w, in.h, W, H);
    const bool same = w == in.w && h == in.h;
    const int rv = in.bt709 ? 459 : 409, gu = in.bt709 ? -55 : -100, gv = in.bt709 ? -136 : -208, bu = in.bt709 ? 541 : 516;

    auto *to = reinterpret_cast<uint32_t *>(out);
    std::fill(to, to + size_t(W) * H, 0xff000000u);
    const auto clamp = [](int v) { return uint32_t(v < 0 ? 0 : v > 255 ? 255 : v); };
    for (int row = 0; row < h; ++row) {
        // 16.16 positions of pixel centers in the video
        const int64_t sy = same ? int64_t(row) << 16 : std::max<int64_t>(0, (int64_t(2 * row + 1) * in.h << 15) / h - 32768);
        const int y0 = int(sy >> 16), y1 = std::min(y0 + 1, in.h - 1), fy = int(sy >> 8 & 255);
        const uint8_t *a = in.y + size_t(y0) * in.stride, *b = in.y + size_t(y1) * in.stride;
        const uint8_t *c = in.uv + size_t(y0 / 2) * in.stride;
        uint32_t *line = to + size_t(top + row) * W + left;
        for (int col = 0; col < w; ++col) {
            int x0 = col, luma;
            if (same) {
                luma = a[col];
            } else {
                const int64_t sx = std::max<int64_t>(0, (int64_t(2 * col + 1) * in.w << 15) / w - 32768);
                x0 = int(sx >> 16);
                const int x1 = std::min(x0 + 1, in.w - 1), fx = int(sx >> 8 & 255);
                luma = ((a[x0] * (256 - fx) + a[x1] * fx) * (256 - fy) + (b[x0] * (256 - fx) + b[x1] * fx) * fy) >> 16;
            }
            const int y = 298 * (luma - 16) + 128, u = c[x0 & ~1] - 128, v = c[x0 | 1] - 128;
            line[col] = 0xff000000u | clamp((y + rv * v) >> 8) | clamp((y + gu * u + gv * v) >> 8) << 8 |
                        clamp((y + bu * u) >> 8) << 16;
        }
    }
}
