#pragma once
#include "vision.hpp"
namespace dc {
struct Profile {
    // Width and area of foreground in horizontal bands, independent of square size.
    int color = 0;
    std::array<int, 20> features{};
};
inline Profile profile(const Image &im, Box b, int i) {
    Profile p;
    auto rgb = [&](double u, double v) {
        int x = b.x + int((i % 8 + u) * b.len / 8), y = b.y + int((i / 8 + v) * b.len / 8);
        return im.px[std::clamp(y, 0, im.h - 1) * im.w + std::clamp(x, 0, im.w - 1)];
    };
    int base[3]{};
    for (int k = 0; k < 3; k++) {
        int corner[16], index = 0;
        for (double u : {.065, .105, .895, .935})
            for (double v : {.075, .125, .875, .925})
                corner[index++] = (rgb(u, v) >> (8 * k)) & 255;
        std::sort(corner, corner + 16);
        base[k] = (corner[7] + corner[8]) / 2;
    }
    int bright = 0, dim = 0, contrast = 0, mid = 0;
    for (int y = 0; y < 40; ++y) {
        int minX = 32, maxX = -1, area = 0;
        for (int x = 0; x < 32; ++x) {
            double u = (x + 4.5) / 40., v = (y + .5) / 40.;
            auto c = rgb(u, v);
            int delta = 0, low = 255, hi = 0;
            for (int k = 0; k < 3; k++) {
                int ch = int((c >> (8 * k)) & 255);
                delta = std::max(delta, std::abs(ch - base[k]));
                low = std::min(low, ch);
                hi = std::max(hi, ch);
            }
            if (delta < 29 || (y < 3 && (x < 5 || x > 26)) || (y >= 34 && (x < 4 || x > 27)))
                continue;
            minX = std::min(x, minX);
            maxX = std::max(x, maxX);
            ++area;
            if (x >= 7 && x < 25 && y >= 9 && y < 32) {
                bright += hi >= 180 && low >= 135;
                dim += hi <= 145;
                contrast += delta >= 57;
                ++mid;
            }
        }
        p.features[y / 4] += area;
        p.features[10 + y / 4] += std::max(0, maxX - minX + 1);
    }
    if (mid >= 65 && (contrast >= 18 || mid >= 145))
        p.color = bright * 2 > dim ? 1 : -1;
    return p;
}
} // namespace dc
namespace dc {
// Typical foreground areas and spans, in bands 1..8 of ten.
// The first and last bands are ignored to avoid grid lines and coordinates.
inline int classify(const Profile &p) {
    constexpr int templates[][16] = {
        {0, 4, 38, 44, 40, 33, 50, 67, 0, 4, 39, 46, 42, 34, 52, 68},
        {0, 16, 53, 73, 86, 72, 66, 64, 0, 20, 55, 75, 90, 86, 70, 69},
        {6, 14, 38, 54, 47, 34, 35, 60, 6, 14, 40, 55, 50, 35, 37, 62},
        {2, 27, 68, 53, 45, 46, 59, 67, 2, 36, 70, 57, 46, 49, 62, 72},
        {5, 24, 44, 68, 66, 52, 44, 60, 6, 46, 88, 83, 68, 58, 50, 69},
        {14, 12, 70, 104, 90, 60, 56, 70, 16, 12, 74, 105, 92, 62, 56, 74},
        {0, 38, 46, 45, 44, 44, 76, 65, 0, 38, 46, 45, 44, 45, 76, 65},
        {41, 74, 90, 100, 79, 72, 92, 70, 42, 74, 90, 104, 90, 72, 92, 70},
        {24, 45, 65, 78, 78, 68, 93, 71, 24, 52, 72, 81, 78, 68, 93, 71},
        {53, 81, 70, 64, 68, 71, 93, 70, 62, 81, 70, 64, 68, 71, 93, 70},
        {60, 84, 109, 99, 86, 76, 90, 71, 66, 119, 120, 99, 86, 76, 90, 71},
        {44, 82, 121, 104, 111, 86, 93, 71, 44, 85, 121, 124, 113, 86, 93, 71},
        {0, 13, 42, 39, 47, 30, 54, 81, 0, 13, 44, 42, 51, 36, 58, 82},
        {8, 44, 70, 87, 89, 70, 68, 88, 8, 46, 74, 92, 104, 82, 73, 90},
        {16, 23, 45, 62, 74, 72, 65, 92, 18, 28, 54, 72, 80, 76, 70, 94},
        {0, 54, 76, 64, 59, 62, 68, 91, 0, 71, 80, 67, 63, 68, 73, 92},
        {28, 52, 85, 99, 91, 76, 62, 89, 42, 67, 120, 119, 98, 84, 74, 91},
        {18, 40, 82, 122, 98, 105, 83, 92, 18, 40, 83, 122, 123, 108, 83, 92},
    };
    int best = 1000000, kind = 0;
    for (int j = 0; j < 18; ++j) {
        int cost = 0;
        for (int k = 0; k < 16; k++) {
            int d = p.features[k % 8 + 1 + 10 * (k / 8)] - templates[j][k];
            cost += std::min(d * d, 1800);
        }
        if (cost < best) {
            best = cost;
            kind = j % 6 + 1;
        }
    }
    return kind;
}
inline Reading readChess(const Image &im, Box b, bool dark) {
    Reading r;
    if (b.len < 144 || gridQuality(im, b, 8) < 74)
        return r;
    int count[2] = {};
    for (int i = 0; i < 64; i++) {
        auto p = profile(im, b, i);
        if (!p.color)
            continue;
        int s = dark ? -p.color : p.color;
        r.pieces[i] = s;
        r.types[i] = classify(p) * s;
        ++count[s > 0];
    }
    r.valid = count[0] && count[1] && count[0] <= 16 && count[1] <= 16;
    return r;
}
inline Reading observe(const Image &im, Box b, Rule r, bool dark) {
    if (!im.w || !im.h || b.len < 1)
        return {};
    return r == Chess ? readChess(im, b, dark) : readBoard(im, b, r, dark);
}
inline Position recognizeChess(const Reading &r, bool dark, int turn) {
    auto b = chess::start(dark);
    if (matches(b, r.pieces))
        return b;
    // Known opening moves also preserve castling rights and en passant.
    if (chess::track(b, r.pieces, r.types))
        return b;
    b.c = r.types;
    b.turn = turn;
    b.castle = 0;
    b.ep = -1;
    return b;
}
} // namespace dc
