#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <string>
#include <vector>

namespace dc {
enum Rule { English, Russian, Brazilian, International, Thai, Italian, Turkish, Portuguese, Frisian, Chess };
inline int sizeOf(Rule r) { return r == International || r == Frisian ? 10 : 8; }
inline bool shortKing(Rule r) { return r == English || r == Italian; }
using Cells = std::array<signed char, 100>;
// Positions use screen coordinates. Positive men go up, negative men down.
struct Position {
    Rule rule = Russian;
    Cells c{};
    int turn = 1;
    int castle = 0, ep = -1;
    bool flipped = false;
    int last[2] = {-1, -1}, streak[2] = {};
    int n() const { return sizeOf(rule); }
};
inline Position initial(Rule r, int turn = 1) {
    Position b;
    b.rule = r;
    b.turn = turn;
    int n = b.n(), layers = r == Thai ? 2 : n / 2 - 1;
    for (int y = 0; y < layers; ++y)
        for (int x = 0; x < n; ++x) {
            if (r == Turkish ? y > 0 : ((x + y) % 2 != (r == Italian || r == Portuguese))) {
                int p = y * n + x;
                b.c[p] = -1;
                b.c[n * n - 1 - p] = 1;
            }
        }
    return b;
}
struct Move {
    int from = 0, len = 0, kills = 0, kings = 0, firstKing = 99, finalPiece = 0;
    bool promotion = false;
    std::array<unsigned char, 50> path{}, taken{};
    int to() const { return path[len - 1]; }
};
using Moves = std::vector<Move>;
inline Position play(Position b, const Move &m) {
    int i = b.turn < 0;
    if (b.rule == Frisian) {
        bool quietKing = !m.kills && std::abs(b.c[m.from]) == 2;
        b.streak[i] = quietKing ? (b.last[i] == m.from ? b.streak[i] + 1 : 1) : 0;
        b.last[i] = quietKing ? m.to() : -1;
    }
    b.c[m.from] = 0;
    for (int j = 0; j < m.kills; j++)
        b.c[m.taken[j]] = 0;
    b.c[m.to()] = m.finalPiece;
    b.turn = -b.turn;
    return b;
}
class Generator {
    Position b;
    Rule r;
    int s, n, best = -1;
    Moves out;
    static constexpr int dx[] = {-1, 1, -1, 1, -1, 1, 0, 0};
    static constexpr int dy[] = {-1, -1, 1, 1, 0, 0, -1, 1};
    int step(int p, int d) const {
        int f = r == Frisian && d >= 4 ? 2 : 1;
        int x = p % n + dx[d] * f, y = p / n + dy[d] * f;
        return x < 0 || y < 0 || x >= n || y >= n ? -1 : y * n + x;
    }
    bool crown(int p) const { return p / n == (s == 1 ? 0 : n - 1); }
    bool flies(int piece) const { return std::abs(piece) == 2 && !shortKing(r); }
    int priority(const Move &m) const {
        int royal = movingKing;
        switch (r) {
        case Brazilian:
        case International:
        case Turkish:
            return m.kills;
        case Portuguese:
            return m.kills * 100 + m.kings;
        case Italian:
            return m.kills * 100000 + royal * 10000 + m.kings * 100 + (99 - m.firstKing);
        case Frisian:
            return ((m.kills + m.kings) * 100 - m.kings) * 2 + royal;
        default:
            return 0;
        }
    }
    bool movingKing = false;
    void jump(int pos, int piece, int prev, Move &m) {
        bool more = false;
        for (int d = (r == Turkish ? 4 : 0); d < (r == Turkish || r == Frisian ? 8 : 4); ++d) {
            if (r == Turkish && prev >= 0 && (prev ^ 1) == d)
                continue;
            if (piece == s && dy[d] == s &&
                !(r == Russian || r == Brazilian || r == International || r == Frisian))
                continue;
            int q = step(pos, d);
            if (flies(piece))
                while (q >= 0 && !b.c[q])
                    q = step(q, d);
            if (q < 0 || b.c[q] * s >= 0 || std::abs(b.c[q]) > 2)
                continue;
            if (r == Italian && piece == s && std::abs(b.c[q]) == 2)
                continue;
            int land = step(q, d);
            if (land < 0 || b.c[land])
                continue;
            more = true;
            int victim = b.c[q], oldFirst = m.firstKing;
            // Captured pieces usually remain blockers until the chain ends.
            b.c[q] = (r == Thai || r == Turkish) ? 0 : 3 * s;
            if (std::abs(victim) == 2) {
                if (m.kings == 0)
                    m.firstKing = m.kills;
                ++m.kings;
            }
            m.taken[m.kills++] = q;
            while (land >= 0 && !b.c[land]) {
                m.path[m.len++] = land;
                jump(land, r == Russian && crown(land) ? s * 2 : piece, d, m);
                --m.len;
                if (!flies(piece) || r == Thai)
                    break;
                land = step(land, d);
            }
            --m.kills;
            m.kings -= std::abs(victim) == 2;
            m.firstKing = oldFirst;
            b.c[q] = victim;
        }
        if (!more && m.kills) {
            m.finalPiece = crown(pos) ? 2 * s : piece;
            int score = priority(m);
            if (score > best) {
                best = score;
                out.clear();
            }
            if (score == best)
                out.push_back(m);
        }
    }

  public:
    explicit Generator(const Position &p) : b(p), r(p.rule), s(p.turn), n(p.n()) {}
    Moves generate() {
        Move m;
        bool men = false;
        for (int p = 0; p < n * n; ++p)
            if (b.c[p] * s > 0) {
                int piece = b.c[p];
                movingKing = piece != s;
                men |= piece == s;
                m.from = p;
                b.c[p] = 0;
                jump(p, piece, -1, m);
                b.c[p] = piece;
            }
        if (!out.empty())
            return std::move(out);
        int i = s < 0;
        for (int p = 0; p < n * n; ++p)
            if (b.c[p] * s > 0) {
                if (r == Frisian && men && b.streak[i] >= 3 && b.last[i] == p)
                    continue;
                for (int d = (r == Turkish ? 4 : 0); d < (r == Turkish ? 8 : 4); ++d) {
                    if (b.c[p] == s && dy[d] == s)
                        continue;
                    for (int q = step(p, d); q >= 0 && !b.c[q]; q = step(q, d)) {
                        m.from = p;
                        m.len = 1;
                        m.path[0] = q;
                        m.finalPiece = crown(q) ? s * 2 : b.c[p];
                        out.push_back(m);
                        if (!flies(b.c[p]))
                            break;
                    }
                }
            }
        return std::move(out);
    }
};
inline Moves legal(const Position &b) { return Generator(b).generate(); }
inline bool matches(const Position &b, const Cells &obs) {
    for (int i = 0; i < b.n() * b.n(); i++)
        if ((b.c[i] > 0) - (b.c[i] < 0) != obs[i])
            return false;
    return true;
}
// A browser may remove victims immediately or keep them until the last jump.
inline int partialJump(const Position &b, const Move &m, const Cells &obs) {
    if (m.kills < 2)
        return 0;
    Position removed = b;
    removed.c[m.from] = 0;
    for (int j = 0; j < m.kills - 1; ++j) {
        removed.c[m.taken[j]] = 0;
        auto at = removed;
        at.c[m.path[j]] = b.c[m.from];
        if (matches(at, obs))
            return j + 1;
        at = b;
        at.c[m.from] = 0;
        at.c[m.path[j]] = b.c[m.from];
        if (m.path[j] != m.from && matches(at, obs))
            return j + 1;
    }
    return 0;
}
// Only accept a complete legal move, or a pair when a fast reply was missed.
inline bool follow(Position &b, const Cells &obs) {
    if (matches(b, obs))
        return true;
    Moves ms = legal(b);
    for (auto &m : ms) {
        auto next = play(b, m);
        if (matches(next, obs)) {
            b = next;
            return true;
        }
    }
    for (auto &m : ms) {
        auto next = play(b, m);
        for (auto &reply : legal(next)) {
            auto after = play(next, reply);
            if (matches(after, obs)) {
                b = after;
                return true;
            }
        }
    }
    return false;
}
struct Result {
    Moves line;
    int score = 0, depth = 0;
    unsigned long long nodes = 0;
};
class Search {
    using Clock = std::chrono::steady_clock;
    Clock::time_point until;
    const std::atomic<int> *generation = nullptr;
    int ticket = 0;
    unsigned long long nodes = 0;
    bool stopped = false;
    struct Entry {
        uint64_t key = 0;
        int depth = 0, score = 0, flag = 0, hint = 0;
    };
    std::vector<Entry> tt;
    static int eval(const Position &b) {
        int v = 0, n = b.n();
        for (int i = 0; i < n * n; ++i)
            if (int p = b.c[i]) {
                int x = i % n, y = i / n, s = p > 0 ? 1 : -1;
                int adv = s > 0 ? n - 1 - y : y;
                int center = std::min({x, y, n - 1 - x, n - 1 - y});
                int value = std::abs(p) == 2
                                ? (shortKing(b.rule) ? 177 : 305) + center * 4
                                : 100 + adv * 3 + center * 2 + (adv == 0 ? 6 : 0) + (adv == n - 2 ? 12 : 0);
                v += s * value;
            }
        return v * b.turn;
    }
    static uint64_t key(const Position &b) {
        uint64_t h = 1 + (b.turn > 0);
        for (int i = 0; i < b.n() * b.n(); ++i)
            if (b.c[i])
                h = (h * 1000003u) ^ (i * 5 + b.c[i] + 3);
        if (b.rule == Frisian)
            for (int i = 0; i < 2; ++i)
                h = h * 1021 + (b.last[i] + 1) * 5 + b.streak[i];
        return h ^ (h >> 23);
    }
    int visit(const Position &b, int depth, int alpha, int beta, int ply, Moves &line) {
        if ((++nodes & 255) == 0 && (Clock::now() >= until || (generation && *generation != ticket)))
            stopped = true;
        if (stopped)
            return 0;
        uint64_t k = key(b);
        auto &e = tt[k % tt.size()];
        bool hit = e.key == k && e.flag;
        if (ply >= 3 && hit && e.depth >= depth && std::abs(e.score) < 28000 &&
            (e.flag == 1 || (e.flag == 2 && e.score >= beta) || (e.flag == 3 && e.score <= alpha)))
            return e.score;
        auto ms = legal(b);
        if (ms.empty())
            return -30000 + ply;
        if (depth <= 0 && !ms.front().kills)
            return eval(b);
        int start = alpha, value = -31000, hint = hit ? e.hint : -1, choice = -1;
        auto rank = [&](const Move &m) {
            return (m.from * 100 + m.to() == hint ? 10000 : 0) + m.kills * 80 + m.kings * 60 +
                   (b.c[m.from] != m.finalPiece ? 65 : 0) - std::abs(2 * (m.to() % b.n()) - b.n() + 1);
        };
        std::sort(ms.begin(), ms.end(), [&](const Move &a, const Move &b) { return rank(a) > rank(b); });
        for (auto &m : ms) {
            Moves tail;
            int score = -visit(play(b, m), depth - 1, -beta, -alpha, ply + 1, tail);
            if (stopped)
                return 0;
            if (score > value) {
                value = score;
                choice = m.from * 100 + m.to();
                if (ply < 3) {
                    line = {m};
                    line.insert(line.end(), tail.begin(), tail.end());
                }
            }
            alpha = std::max(alpha, value);
            if (alpha >= beta)
                break;
        }
        e = {k, depth, value, value <= start ? 3 : (value >= beta ? 2 : 1), choice};
        return value;
    }

  public:
    Result run(const Position &b, int ms = 1000, const std::atomic<int> *g = nullptr, int id = 0,
               int limit = 16) {
        tt.assign(1 << 17, {});
        generation = g;
        ticket = id;
        stopped = false;
        nodes = 0;
        until = Clock::now() + std::chrono::milliseconds(ms);
        Result result;
        for (int d = 1; d <= limit && Clock::now() < until; ++d) {
            Moves line;
            int v = visit(b, d, -31000, 31000, 0, line);
            if (stopped)
                break;
            result = {std::move(line), v, d, nodes};
            if (std::abs(v) > 28000)
                break;
        }
        return result;
    }
};
} // namespace dc
