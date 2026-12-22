#pragma once
#include "chess.hpp"
#include <cmath>

namespace dc {
struct Image {
    int w, h;
    std::vector<uint32_t> px;
    Image(int w = 0, int h = 0) : w(w), h(h), px(w * h) {}
    int lum(int x, int y) const {
        auto p = px[y * w + x];
        return (int(p & 255) * 2 + int((p >> 8) & 255) * 7 + int((p >> 16) & 255) * 3) / 12;
    }
};
struct Box {
    int x = 0, y = 0, len = 0;
};
struct Axis {
    int start, len, score;
};
inline std::vector<Axis> axes(const std::vector<int> &strength, int n, int bound) {
    int size = int(strength.size());
    std::vector<int> peaks;
    for (int i = 1; i < size - 1; i++)
        if (strength[i] >= 12 && strength[i] >= strength[i - 1] && strength[i] > strength[i + 1])
            peaks.push_back(i);
    std::sort(peaks.begin(), peaks.end(), [&](int a, int b) { return strength[a] > strength[b]; });
    if (peaks.size() > 160)
        peaks.resize(160);
    std::vector<Axis> result;
    for (int a : peaks)
        for (int b : peaks) {
            double pitch = double(b - a) / (n - 2);
            int start = std::lround(a - pitch), len = std::lround(n * pitch);
            int margin = std::max(5, len / 60);
            if (pitch < 18 || start < -margin || len > bound + margin || start + len > size + margin)
                continue;
            int score = 0, good = 0;
            for (int i = 0; i <= n; ++i) {
                int k = std::lround(start + i * pitch), m = 0;
                for (int j = std::max(0, k - 2); j <= std::min(size - 1, k + 2); ++j)
                    m = std::max(m, strength[j]);
                score += std::min(m, len / 2);
                good += m >= len / 12;
            }
            if (good >= n - 2)
                result.push_back({std::max(0, start), len, score});
        }
    std::sort(result.begin(), result.end(), [](Axis a, Axis b) { return a.score > b.score; });
    if (result.size() > 50)
        result.resize(50);
    return result;
}
inline int sample(const Image &im, Box b, int n, int i, double u, double v) {
    int x = b.x + int((i % n + u) * b.len / n), y = b.y + int((i / n + v) * b.len / n);
    return im.lum(std::clamp(x, 0, im.w - 1), std::clamp(y, 0, im.h - 1));
}
inline int background(const Image &im, Box b, int n, int i) {
    int v[4], k = 0;
    for (double x : {0.083, 0.917})
        for (double y : {0.083, 0.917})
            v[k++] = sample(im, b, n, i, x, y);
    std::sort(v, v + 4);
    return (v[1] + v[2]) / 2;
}
inline int gridQuality(const Image &im, Box b, int n) {
    int light[2] = {}, value[100];
    for (int i = 0; i < n * n; ++i) {
        value[i] = background(im, b, n, i);
        light[(i + i / n) & 1] += value[i];
    }
    for (int &v : light)
        v = v * 2 / (n * n);
    int delta = std::abs(light[0] - light[1]), good = 0;
    if (delta < 15)
        return 0;
    for (int i = 0; i < n * n; ++i)
        good += std::abs(value[i] - light[(i + i / n) & 1]) < std::max(11, delta / 2);
    return good * 100 / (n * n);
}
inline Box locate(const Image &im, int n) {
    std::vector<int> xs(im.w), ys(im.h);
    for (int y = 2; y < im.h; ++y)
        for (int x = 2; x < im.w; ++x) {
            int l = im.lum(x, y);
            xs[x] += 2 * (std::abs(l - im.lum(x - 1, y)) >= 10);
            xs[x - 1] += std::abs(l - im.lum(x - 2, y)) >= 15;
            ys[y] += 2 * (std::abs(l - im.lum(x, y - 1)) >= 10);
            ys[y - 1] += std::abs(l - im.lum(x, y - 2)) >= 15;
        }
    auto xx = axes(xs, n, im.h), yy = axes(ys, n, im.w);
    Box found;
    int best = 0;
    for (auto x : xx)
        for (auto y : yy) {
            if (std::abs(x.len - y.len) > std::max(7, x.len / 70))
                continue;
            Box b{x.start, y.start, std::min({(x.len + y.len) / 2, im.w - x.start, im.h - y.start})};
            int q = gridQuality(im, b, n);
            int score = q * 100 + (x.score + y.score) / 4 + b.len;
            if (q >= 78 && score > best) {
                best = score;
                found = b;
            }
        }
    return found;
}
struct Reading {
    Cells types{};
    Cells pieces{};
    bool valid = false;
};
inline Reading readBoard(const Image &im, Box b, Rule rule, bool darkBelow) {
    Reading out;
    int n = sizeOf(rule);
    if (b.len < n * 18 || gridQuality(im, b, n) < 78)
        return out;
    int parity[2] = {}, counts[2] = {};
    for (int i = 0; i < n * n; ++i) {
        int base = background(im, b, n, i), ring[16], diff = 0;
        for (int j = 0; j < 16; ++j) {
            double a = 6.28318530718 * j / 16;
            int v = sample(im, b, n, i, .5 + .275 * std::cos(a), .5 + .275 * std::sin(a));
            ring[j] = v;
            diff += std::abs(v - base) >= 22;
        }
        if (diff < 9)
            continue;
        std::sort(ring, ring + 16);
        int v = (ring[7] + ring[8]) / 2;
        if (std::abs(v - base) < 21)
            continue;
        int type = v > 135 ? 1 : -1;
        if (v > 95 && v < 175)
            type = v > base ? 1 : -1;
        out.pieces[i] = darkBelow ? -type : type;
        ++counts[type > 0];
        ++parity[(i + i / n) & 1];
    }
    int limit = rule == Turkish ? 16 : (rule == Thai ? 8 : (n == 10 ? 20 : 12));
    if (counts[0] > limit || counts[1] > limit)
        return out;
    if (rule != Turkish && parity[0] && parity[1]) {
        // Ignore small marks or move indicators on the unused colour.
        if (std::min(parity[0], parity[1]) > 2 || std::max(parity[0], parity[1]) < 6)
            return out;
        for (int i = 0; i < n * n; ++i)
            if (((i + i / n) & 1) == (parity[1] < parity[0]))
                out.pieces[i] = 0;
    }
    out.valid = counts[0] + counts[1] > 0;
    return out;
}
} // namespace dc
