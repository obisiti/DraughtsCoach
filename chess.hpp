#pragma once
#include "engine.hpp"
namespace dc::chess {
// Screen coordinates. Positive pieces always belong to the bottom player.
enum Kind { Empty, Pawn, Knight, Bishop, Rook, Queen, King };
inline constexpr int values[] = {0, 100, 320, 330, 500, 925, 20000};
inline int home(int side) { return side > 0 ? 56 : 0; }
inline int startKing(const Position &b, int s) { return home(s) + (b.flipped ? 3 : 4); }
inline int rightFor(int side, int dir) { return 1 << ((side < 0 ? 2 : 0) + (dir > 0)); }
inline Position start(bool flipped = false) {
    Position b;
    b.rule = Chess;
    b.flipped = flipped;
    b.castle = 15;
    b.turn = flipped ? -1 : 1;
    const int row[] = {Rook, Knight, Bishop, Queen, King, Bishop, Knight, Rook};
    for (int x = 0; x < 8; ++x) {
        b.c[x] = -(b.c[56 + x] = row[flipped ? 7 - x : x]);
        b.c[8 + x] = -Pawn;
        b.c[48 + x] = Pawn;
    }
    return b;
}
inline int at(int x, int y) { return unsigned(x) < 8 && unsigned(y) < 8 ? 8 * y + x : -1; }
inline constexpr int dx[] = {1, -1, 0, 0, 1, -1, 1, -1, 1, -1, 1, -1, 2, -2, 2, -2};
inline constexpr int dy[] = {0, 0, 1, -1, 1, -1, -1, 1, 2, 2, -2, -2, 1, 1, -1, -1};
inline bool attacked(const Position &b, int square, int side) {
    int x = square % 8, y = square / 8;
    for (int d = 0; d < 16; d++) {
        for (int k = 1;; k++) {
            int p = at(x + dx[d] * k, y + dy[d] * k);
            if (p < 0)
                break;
            int piece = b.c[p] * side;
            if (d >= 8) {
                if (piece == Knight)
                    return true;
                break;
            }
            if (!piece)
                continue;
            if (piece == Queen || piece == (d < 4 ? Rook : Bishop) ||
                (k == 1 && (piece == King || (d >= 4 && piece == Pawn && dy[d] == side))))
                return true;
            break;
        }
    }
    return false;
}
inline bool check(const Position &b, int s) {
    auto p = std::find(b.c.begin(), b.c.begin() + 64, s * King);
    return p == b.c.begin() + 64 || attacked(b, int(p - b.c.begin()), -s);
}
inline Position make(Position b, const Move &m) {
    int s = b.turn, f = m.from, t = m.to(), piece = b.c[f] * s;
    b.ep = -1;
    if (piece == Pawn && std::abs(t - f) == 16)
        b.ep = (f + t) / 2;
    if (piece == King) {
        b.castle &= ~(rightFor(s, -1) | rightFor(s, 1));
        if (std::abs(f - t) == 2) {
            int d = t > f ? 1 : -1;
            b.c[home(s) + (d > 0 ? 7 : 0)] = 0;
            b.c[f + d] = s * Rook;
        }
    }
    for (int a : {1, -1})
        for (int d : {-1, 1}) {
            int corner = home(a) + (d > 0 ? 7 : 0);
            if (f == corner || t == corner)
                b.castle &= ~rightFor(a, d);
        }
    return play(b, m);
}
inline Moves moves(const Position &b, bool capturesOnly = false) {
    Moves out;
    out.reserve(40);
    int s = b.turn;
    for (int f = 0; f < 64; f++) {
        int kind = b.c[f] * s;
        if (kind <= 0)
            continue;
        int x = f % 8, y = f / 8;
        auto emit = [&](int t, int cap = -1, int promotion = 0) {
            if (t < 0 || b.c[t] * s > 0 || b.c[t] == -s * King)
                return;
            if (b.c[t])
                cap = t;
            if (capturesOnly && cap < 0 && !promotion)
                return;
            Move m;
            m.from = f;
            m.len = 1;
            m.path[0] = t;
            m.promotion = promotion != 0;
            m.finalPiece = s * (promotion ? promotion : kind);
            if (cap >= 0) {
                m.kills = 1;
                m.taken[0] = cap;
            }
            auto next = make(b, m);
            if (!check(next, s))
                out.push_back(m);
        };
        if (kind == Pawn) {
            auto pawn = [&](int t, int cap = -1) {
                if (t / 8 == 0 || t / 8 == 7)
                    for (int p : {Queen, Rook, Bishop, Knight})
                        emit(t, cap, p);
                else
                    emit(t, cap);
            };
            int t = at(x, y - s);
            if (t >= 0 && !b.c[t]) {
                pawn(t);
                if (y == (s == 1 ? 6 : 1) && !b.c[t - 8 * s])
                    emit(t - 8 * s);
            }
            for (int d : {-1, 1}) {
                int q = at(x + d, y - s);
                if (q < 0)
                    continue;
                if (b.c[q] * s < 0)
                    pawn(q);
                else if (q == b.ep && !b.c[q] && b.c[q + s * 8] == -s * Pawn)
                    pawn(q, q + s * 8);
            }
            continue;
        }
        for (int d = kind == Knight   ? 8
                     : kind == Bishop ? 4
                                      : 0;
             d < (kind == Knight ? 16
                  : kind == Rook ? 4
                                 : 8);
             ++d) {
            for (int k = 1;; k++) {
                int t = at(x + dx[d] * k, y + dy[d] * k);
                if (t < 0 || b.c[t] * s > 0)
                    break;
                emit(t);
                if (b.c[t] || kind == Knight || kind == King)
                    break;
            }
        }
        if (!capturesOnly && kind == King && f == startKing(b, s) && !check(b, s)) {
            for (int d : {-1, 1}) {
                int rook = home(s) + (d > 0 ? 7 : 0);
                if (!(b.castle & rightFor(s, d)) || b.c[rook] != s * Rook)
                    continue;
                bool clear = true;
                for (int q = f + d; q != rook; q += d)
                    if (b.c[q])
                        clear = false;
                if (clear && !attacked(b, f + d, -s))
                    emit(f + 2 * d);
            }
        }
    }
    return out;
}
inline bool valid(const Position &b) {
    for (int s : {1, -1}) {
        if (std::count(b.c.begin(), b.c.begin() + 64, s * King) != 1)
            return false;
        if (std::count(b.c.begin(), b.c.begin() + 64, s * Pawn) > 8)
            return false;
        for (int x = 0; x < 8; x++)
            if (b.c[x] == s * Pawn || b.c[56 + x] == s * Pawn)
                return false;
    }
    return !check(b, -b.turn);
}
inline bool track(Position &b, const Cells &obs, const Cells &types) {
    if (matches(b, obs))
        return true;
    auto first = moves(b);
    auto fits = [&](const Position &after, const Move &m) {
        if (!matches(after, obs))
            return false;
        if (!m.promotion)
            return true;
        int k = std::abs(types[m.to()]);
        return std::abs(m.finalPiece) == (k >= Knight && k <= Queen ? k : Queen);
    };
    for (auto &m : first) {
        auto a = make(b, m);
        if (fits(a, m)) {
            b = a;
            return true;
        }
    }
    for (auto &m : first) {
        auto a = make(b, m);
        int diff = 0;
        for (int i = 0; i < 64; i++)
            diff += ((a.c[i] > 0) - (a.c[i] < 0)) != obs[i];
        if (diff > 4)
            continue;
        for (auto &r : moves(a)) {
            auto after = make(a, r);
            if (fits(after, r)) {
                b = after;
                return true;
            }
        }
    }
    return false;
}
class Engine {
    using Clock = std::chrono::steady_clock;
    Clock::time_point end;
    const std::atomic<int> *generation = nullptr;
    int ticket = 0;
    unsigned long long nodes = 0;
    bool stopped = false;
    int fav = -1;
    static int eval(const Position &b) {
        int value = 0;
        for (int i = 0; i < 64; i++)
            if (int piece = b.c[i]) {
                int k = std::abs(piece), s = piece > 0 ? 1 : -1, y = i / 8, x = i % 8;
                int adv = s > 0 ? 7 - y : y, center = 14 - std::abs(2 * x - 7) - std::abs(2 * y - 7);
                int bonus = k == Pawn     ? adv * 6 + center * 2
                            : k == Knight ? center * 5
                            : k == Bishop ? center * 3
                            : k == King   ? (-center * 3 + (adv == 0 && (x <= 2 || x >= 5) ? 30 : 0))
                            : k == Rook   ? adv * 2
                                          : center;
                value += s * (values[k] + bonus);
            }
        return value * b.turn;
    }
    int visit(const Position &b, int d, int alpha, int beta, int ply, Moves &line) {
        if ((++nodes & 255) == 0 && (Clock::now() >= end || (generation && *generation != ticket)))
            stopped = true;
        if (stopped)
            return 0;
        bool inCheck = check(b, b.turn);
        bool tactical = d <= 0 && !inCheck;
        if (d <= -6)
            return eval(b);
        int best = -32000;
        auto ms = moves(b, tactical);
        if (ms.empty() && (!tactical || moves(b).empty()))
            return inCheck ? -30000 + ply : 0;
        if (tactical) {
            best = eval(b);
            if (best >= beta)
                return best;
            alpha = std::max(alpha, best);
        }
        auto rank = [&](const Move &m) {
            int v = m.kills ? 10 * values[std::abs(b.c[m.taken[0]])] - values[std::abs(b.c[m.from])] / 10 : 0;
            return v + (m.promotion ? values[std::abs(m.finalPiece)] * 10 : 0) +
                   (ply == 0 && m.from * 64 + m.to() == fav ? 30000 : 0);
        };
        std::sort(ms.begin(), ms.end(), [&](const Move &a, const Move &b) { return rank(a) > rank(b); });
        for (auto &m : ms) {
            Moves tail;
            int v = -visit(make(b, m), d - 1, -beta, -alpha, ply + 1, tail);
            if (stopped)
                return 0;
            if (v > best) {
                best = v;
                if (ply < 3) {
                    line = {m};
                    line.insert(line.end(), tail.begin(), tail.end());
                }
            }
            alpha = std::max(alpha, v);
            if (alpha >= beta)
                break;
        }
        return best;
    }

  public:
    Result run(const Position &b, int ms, const std::atomic<int> *g = nullptr, int id = 0) {
        generation = g;
        ticket = id;
        end = Clock::now() + std::chrono::milliseconds(ms);
        Result r;
        if (!valid(b))
            return r;
        for (int d = 1; d <= 10 && Clock::now() < end; ++d) {
            Moves line;
            int v = visit(b, d, -32000, 32000, 0, line);
            if (stopped)
                break;
            r = {std::move(line), v, d, nodes};
            if (std::abs(v) >= 29000 || r.line.empty())
                break;
            fav = r.line.front().from * 64 + r.line.front().to();
        }
        return r;
    }
};
} // namespace dc::chess

namespace dc::chess {
// FEN uses white's view. Rotate only the board and side-dependent metadata.
inline bool fen(const std::string &text, bool dark, Position &dst) {
    Position b;
    b.rule = Chess;
    b.flipped = dark;
    size_t cursor = 0;
    auto word = [&]() {
        while (cursor < text.size() && text[cursor] == ' ')
            ++cursor;
        size_t from = cursor;
        while (cursor < text.size() && text[cursor] > ' ')
            ++cursor;
        return text.substr(from, cursor - from);
    };
    int x = 0, y = 0;
    for (char c : word()) {
        if (c == '/') {
            if (x != 8 || ++y > 7)
                return false;
            x = 0;
            continue;
        }
        if (c >= '1' && c <= '8') {
            x += c - '0';
            if (x > 8)
                return false;
            continue;
        }
        const std::string kinds = "PNBRQKpnbrqk";
        auto index = kinds.find(c);
        if (index == std::string::npos || x >= 8)
            return false;
        int pos = y * 8 + x++;
        b.c[dark ? 63 - pos : pos] = ((index < 6) != dark ? 1 : -1) * int(index % 6 + 1);
    }
    if (y != 7 || x != 8)
        return false;
    auto side = word(), rights = word(), ep = word();
    if ((side != "b" && side != "w") || rights.empty() || ep.empty())
        return false;
    b.turn = ((side == "w") != dark) ? 1 : -1;
    if (rights != "-")
        for (char c : rights) {
            if (std::string("KQkq").find(c) == std::string::npos)
                return false;
            int s = ((c < 'a') != dark) ? 1 : -1, d = ((c == 'k' || c == 'K') != dark) ? 1 : -1;
            b.castle |= rightFor(s, d);
        }
    if (ep != "-") {
        if (ep.size() != 2 || ep[0] < 'a' || ep[0] > 'h' || ep[1] != (side == "w" ? '6' : '3'))
            return false;
        int q = (8 - (ep[1] - '0')) * 8 + ep[0] - 'a';
        b.ep = dark ? 63 - q : q;
    }
    if (!valid(b))
        return false;
    dst = b;
    return true;
}
} // namespace dc::chess
