#include "vision.hpp"
#include <cassert>
#include <iostream>
using namespace dc;
Position sacrifice() {
    Position b;
    for (int i : {14, 28, 30})
        b.c[i] = -1;
    for (int i : {44, 46, 55})
        b.c[i] = 1;
    return b;
}
Image render(Position b, Box area, bool invert) {
    Image im(1240, 880);
    int n = b.n();
    for (int y = 0; y < area.len; ++y)
        for (int x = 0; x < area.len; ++x) {
            double u = (x + .5) * n / area.len, v = (y + .5) * n / area.len;
            int p = int(v) * n + int(u), base = (int(u) + int(v)) % 2 ? 132 : 193;
            int val = base + int(5 * sin(x / 3.2)) + int(3 * cos(y / 4.5));
            if (b.c[p] && std::hypot(u - int(u) - .5, v - int(v) - .5) < .398)
                val = (b.c[p] > 0) != invert ? 228 : 42;
            im.px[(area.y + y) * im.w + area.x + x] = val * 0x010101;
        }
    return im;
}
int main() {
    int cases = 0;
    for (int r = 0; r < 9; ++r) {
        auto b = initial(Rule(r));
        assert(legal(b).size() == size_t(r == Turkish ? 8 : b.n() - 1));
        for (int len : {299, 484, 697, 720})
            for (bool inverted : {false, true}) {
                Box area{237, 119, len};
                auto im = render(b, area, inverted);
                auto box = locate(im, b.n());
                assert(std::abs(box.x - area.x) <= 2 && std::abs(box.y - area.y) <= 2 &&
                       std::abs(box.len - len) <= 3);
                auto seen = readBoard(im, box, b.rule, inverted);
                assert(seen.valid && matches(b, seen.pieces));
                ++cases;
            }
        for (int k = 0; k < 120; ++k) {
            auto moves = legal(b);
            if (moves.empty())
                break;
            auto next = play(b, moves[rand() % moves.size()]);
            Cells c = next.c;
            for (auto &p : c)
                p = (p > 0) - (p < 0);
            assert(follow(b, c) && matches(b, c));
        }
    }
    assert(!locate(Image(700, 500), 8).len);
    auto b = sacrifice();
    auto r = Search().run(b, 1500);
    assert(r.score > 29000 && r.line.size() == 3 && r.line[0].from == 46 && r.line[0].to() == 37);
    assert(r.line[1].kills == 1 && r.line[2].kills == 3);
    auto after = play(play(b, r.line[0]), r.line[1]);
    assert(follow(b, after.c) && b.c == after.c);
    auto part = after.c;
    part[55] = 0;
    part[37] = 1;
    assert(partialJump(after, r.line[2], part) == 1);
    part[46] = 0;
    assert(partialJump(after, r.line[2], part) == 1);
    part[30] = 0;
    part[37] = 0;
    part[23] = 1;
    assert(partialJump(after, r.line[2], part) == 2);
    b = {};
    b.c[17] = 1;
    b.c[10] = -1;
    b.c[21] = -1;
    assert(legal(b)[0].kills == 2 && legal(b)[0].finalPiece == 2);
    b.rule = Brazilian;
    assert(legal(b)[0].kills == 1);
    b.rule = Italian;
    b.c[10] = -2;
    assert(!legal(b)[0].kills);
    b.rule = Portuguese;
    assert(legal(b)[0].kills == 1);
    b = {};
    b.rule = Thai;
    b.c[35] = 2;
    b.c[26] = b.c[44] = -1;
    assert(legal(b)[0].kills == 2 && legal(b)[0].to() == 53);
    b.rule = Russian;
    assert(legal(b)[0].kills == 1);
    b.rule = English;
    assert(legal(b).size() == 2);
    b = {};
    b.rule = Frisian;
    b.c[41] = 1;
    b.c[43] = -1;
    assert(legal(b)[0].kills == 1 && legal(b)[0].to() == 45);
    b.c[43] = 0;
    b.c[52] = 2;
    b.last[0] = 52;
    b.streak[0] = 3;
    for (auto &m : legal(b))
        assert(m.from != 52);
    b = {};
    b.rule = Turkish;
    b.c[34] = 2;
    b.c[35] = b.c[33] = -1;
    for (auto &m : legal(b))
        assert(m.kills == 1);
    std::cout << "OK: 9 variants, " << cases << " images, tracking, sacrifice, captures, promotion\n";
}
