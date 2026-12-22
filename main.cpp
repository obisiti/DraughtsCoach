#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include "chessvision.hpp"
#include <thread>
#include <mutex>
#include <condition_variable>
#include <cwctype>
using namespace dc;
using std::to_wstring;
using std::wstring;
constexpr int MW = 524, MH = 636, SIDE = 360, AW = 400, AH = 538;
constexpr COLORREF bg = RGB(17, 23, 33), panel = RGB(32, 43, 59), ink = RGB(242, 246, 250),
                   sub = RGB(169, 185, 203), mint = RGB(105, 231, 191), deep = RGB(12, 45, 43),
                   red = RGB(255, 66, 79), green = RGB(27, 232, 137), keyColor = RGB(255, 0, 255);
const wchar_t *rules[] = {L"Английские",  L"Русские",  L"Бразильские",   L"Международные", L"Тайские",
                          L"Итальянские", L"Турецкие", L"Португальские", L"Фризские"};
HWND mainWin, mirror, overlay, selectWin, sourceWin;
Rule previousDraughts = Russian;

bool hasFen = false;
Position preset;
int attempts = 0;
bool foundGrid = false;

Box region;
POINT anchor{}, cursorPos{};
bool dragging = false, live = false, paused = false, hidden = false, separate = false, dark = false,
     waiting = false, busy = false;
bool scanPending = false, manualPending = false, overlayExcluded = false;
int speed = 1, hotErrors = 0;
Rule rule = Russian;
bool isChess() { return rule == Chess; }
Position board;
Result hint;
Cells lastRead{};
int repeats = 0, progress = 0;
wstring status = L"Откройте партию в браузере. Ваша сторона должна быть снизу.";
std::atomic<int> generation{0};
constexpr UINT READY = WM_APP + 10;
struct Worker {
    std::mutex lock;
    std::condition_variable cv;
    Position request;
    int id = 0, time = 0, done = -1;
    bool pending = false, quit = false;
    Result result;
    std::thread thread;
    void start() {
        thread = std::thread([this] {
            std::unique_lock<std::mutex> l(lock);
            for (;;) {
                cv.wait(l, [&] { return pending || quit; });
                if (quit)
                    return;
                int ticket = id, budget = time;
                auto p = request;
                pending = false;
                l.unlock();
                auto r = p.rule == Chess ? chess::Engine{}.run(p, budget, &generation, ticket)
                                         : Search().run(p, budget, &generation, ticket);
                l.lock();
                if (ticket == generation && !quit) {
                    result = std::move(r);
                    done = ticket;
                    PostMessage(mainWin, READY, ticket, 0);
                }
            }
        });
    }
    void submit() {
        std::lock_guard<std::mutex> l(lock);
        request = board;
        id = generation.load();
        time = speed == 0 ? 280 : speed == 1 ? 1100 : 3500;
        pending = true;
        cv.notify_one();
    }
    void finish() {
        {
            std::lock_guard<std::mutex> l(lock);
            quit = true;
            ++generation;
            cv.notify_one();
        }
        if (thread.joinable())
            thread.join();
    }
} worker;
void fill(HDC dc, RECT r, COLORREF c) {
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}
void rounded(HDC dc, int x, int y, int w, int h, COLORREF c, int radius = 13) {
    auto pen = SelectObject(dc, GetStockObject(NULL_PEN)), br = SelectObject(dc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, c);
    RoundRect(dc, x, y, x + w + 1, y + h + 1, radius, radius);
    SelectObject(dc, pen);
    SelectObject(dc, br);
}
void label(HDC dc, RECT r, const wstring &s, int height = 16, COLORREF color = ink, bool center = false,
           int weight = FW_NORMAL) {
    auto f = CreateFontW(-height, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0,
                         L"Segoe UI");
    auto old = SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, s.c_str(), -1, &r,
              DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS | (center ? DT_CENTER : DT_LEFT));
    SelectObject(dc, old);
    DeleteObject(f);
}
void stroke(HDC dc, int x, int y, int u, int v, int width, COLORREF color) {
    auto pen = CreatePen(PS_SOLID, width, color);
    auto old = SelectObject(dc, pen);
    MoveToEx(dc, x, y, nullptr);
    LineTo(dc, u, v);
    SelectObject(dc, old);
    DeleteObject(pen);
}
void disk(HDC dc, int x, int y, int rad, COLORREF c) {
    auto p = SelectObject(dc, GetStockObject(NULL_PEN)), b = SelectObject(dc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, c);
    Ellipse(dc, x - rad, y - rad, x + rad + 1, y + rad + 1);
    SelectObject(dc, p);
    SelectObject(dc, b);
}
void frame(HDC dc, RECT r, int thick, COLORREF color) {
    auto p = CreatePen(PS_SOLID, thick, color);
    auto old = SelectObject(dc, p), br = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, r.left, r.top, r.right, r.bottom);
    SelectObject(dc, br);
    SelectObject(dc, old);
    DeleteObject(p);
}
struct Button {
    RECT r;
    int id;
};
std::vector<Button> buttons;
void button(HDC dc, int id, int x, int y, int w, int h, const wstring &text, bool on = false, int font = 16) {
    RECT r{x, y, x + w, y + h};
    buttons.push_back({r, id});
    rounded(dc, x, y, w, h, on ? mint : panel);
    label(dc, r, text, font, on ? deep : ink, true, FW_SEMIBOLD);
}
wstring notation(const Move &m) {
    auto name = [](int p) {
        int n = board.n();
        if (dark)
            p = n * n - 1 - p;
        return wstring(1, L'a' + p % n) + to_wstring(n - p / n);
    };
    auto s = name(m.from);
    for (int j = 0; j < m.len; ++j)
        s += (m.kills ? L" × " : L" – ") + name(m.path[j]);
    if (m.promotion) {
        s += L" = ";
        s += L"  КСЛФ"[std::abs(m.finalPiece)];
    }
    return s;
}
bool showHint() {
    return live && !paused && !hidden && !waiting && !busy && board.turn == 1 && !hint.line.empty();
}
wstring headline() {
    if (!live)
        return status;
    if (paused)
        return L"Пауза  ·  F9 для продолжения";
    if (waiting)
        return status;
    if (hidden)
        return L"Подсказки скрыты  ·  F6 для показа";
    if (isChess() && !chess::valid(board))
        return L"Уточните фигуры или очередь хода";
    if (busy)
        return L"Идёт расчёт…";
    if (board.turn < 0) {
        if (isChess() && chess::moves(board).empty())
            return chess::check(board, -1) ? L"Мат" : L"Пат";
        return L"Ход соперника";
    }
    if (hint.line.empty()) {
        if (isChess())
            return chess::check(board, board.turn) ? L"Мат" : L"Пат";
        return L"Нет доступных ходов";
    }
    return L"Ваш ход   " + notation(hint.line.front());
}
void paintMain(HDC dc) {
    buttons.clear();
    fill(dc, {0, 0, MW, MH}, bg);
    disk(dc, 44, 41, 20, mint);
    disk(dc, 44, 41, 15, deep);
    disk(dc, 44, 41, 11, mint);
    label(dc, {78, 17, 370, 61}, L"DraughtsCoach", 29, ink, false, FW_BOLD);
    label(dc, {365, 20, 500, 60}, sizeOf(rule) == 8 ? L"Доска 8 × 8" : L"Доска 10 × 10", 16, sub, true);
    auto title = [&](int y, const wchar_t *s) {
        label(dc, {24, y, 506, y + 23}, s, 15, sub, false, FW_SEMIBOLD);
    };
    button(dc, 30, 24, 71, 234, 36, L"Шашки", !isChess(), 17);
    button(dc, 31, 266, 71, 234, 36, L"Шахматы", isChess(), 17);
    if (isChess()) {
        label(dc, {24, 114, 500, 141}, L"Обычные шахматы   ·   Chess.com и Draughts.io", 16, ink, false,
              FW_SEMIBOLD);
        label(dc, {24, 141, 500, 167}, L"Лучше начать с первого хода. Для другой позиции доступен FEN.", 14,
              sub);
        button(dc, 32, 24, 178, 234, 40, hasFen ? L"Сбросить FEN" : L"Вставить FEN", hasFen);
        label(dc, {273, 178, 501, 218}, hasFen ? L"Позиция загружена" : L"Из буфера обмена", 15, sub, true);
    } else {
        for (int i = 0; i < 9; ++i)
            button(dc, i, 24 + 161 * (i % 3), 117 + 39 * (i / 3), 154, 33, rules[i], rule == i, 15);
    }
    title(242, L"Где показывать ход");
    button(dc, 10, 24, 270, 234, 38, L"Поверх браузера", !separate);
    button(dc, 11, 266, 270, 234, 38, L"Отдельное окно", separate);
    title(321, isChess() ? L"Мои фигуры внизу" : L"Мои шашки внизу");
    label(dc, {266, 321, 498, 344}, L"Сейчас ходят", 15, sub, false, FW_SEMIBOLD);
    for (int i = 0; i < 2; ++i) {
        button(dc, 12 + i, 24 + i * 120, 349, 114, 36, i ? L"Чёрные" : L"Белые", dark == i);
        button(dc, 14 + i, 266 + i * 120, 349, 114, 36, i ? L"Соперник" : L"Я", (board.turn < 0) == i);
    }
    title(398, L"Время на расчёт хода");
    const wchar_t *times[] = {L"Быстро · 0,3 с", L"Обычно · 1,1 с", L"Глубже · 3,5 с"};
    for (int i = 0; i < 3; i++)
        button(dc, 16 + i, 24 + i * 161, 426, 154, 36, times[i], speed == i, 15);
    label(dc, {24, 471, 500, 496}, headline(), 15, live && !waiting ? mint : ink);
    label(dc, {24, 495, 500, 519},
          live ? (isChess() ? L"Для сверки фигур нажмите F8. Исправление — щелчком по клетке."
                            : L"Дамки в начале разбора отмечаются щелчком в отдельном окне.")
               : L"Держите доску целиком на экране. Можно выделить её вручную.",
          14, sub);
    button(dc, 20, 24, 532, 268, 46, L"Найти доску", true, 18);
    button(dc, 21, 300, 532, 200, 46, L"Выделить вручную");
    label(dc, {12, 586, 512, 622},
          hotErrors ? L"Часть клавиш занята. Используйте F6–F9 в этом окне."
                    : L"F6  Подсказки      F7  Поиск      F8  Режим      F9  Пауза",
          15, sub, true);
}
void drawMove(HDC dc, int x, int y, int side) {
    if (!showHint())
        return;
    auto &m = hint.line[0];
    int n = board.n(), s = side / n, w = std::max(3, s / 14);
    auto pt = [&](int p) -> POINT {
        return {x + (2 * (p % n) + 1) * side / (2 * n), y + (2 * (p / n) + 1) * side / (2 * n)};
    };
    auto mark = [&](int p, COLORREF c) {
        auto a = pt(p);
        int r = (s - w) / 2 - 2;
        frame(dc, {a.x - r, a.y - r, a.x + r, a.y + r}, w, c);
    };
    int origin = progress ? m.path[progress - 1] : m.from;
    mark(origin, green);
    POINT a = pt(origin);
    for (int j = progress; j < m.len; ++j) {
        int p = m.path[j];
        auto b = pt(p);
        mark(p, red);
        double len = std::hypot(b.x - a.x, b.y - a.y);
        double u = (b.x - a.x) / len, v = (b.y - a.y) / len;
        int tx = b.x - int(u * s * .18), ty = b.y - int(v * s * .18);
        for (int k : {2, 0}) {
            COLORREF c = k ? bg : red;
            stroke(dc, a.x + int(s * .18 * u), a.y + int(s * .18 * v), tx, ty, w + k, c);
            for (int d : {-1, 1})
                stroke(dc, tx, ty, tx - int((u * .22 + d * v * .14) * s),
                       ty - int((v * .22 - d * u * .14) * s), w + k, c);
        }
        a = b;
    }
    if (m.len > 1)
        for (int j = progress; j < m.len; ++j) {
            auto b = pt(m.path[j]);
            int r = std::max(8, s / 6);
            disk(dc, b.x, b.y, r, red);
            label(dc, {b.x - r, b.y - r, b.x + r, b.y + r}, to_wstring(j + 1), r + 4, ink, true, FW_BOLD);
        }
}
void paintMirror(HDC dc) {
    fill(dc, {0, 0, AW, AH}, bg);
    label(dc, {20, 6, 380, 46}, headline(), 19, mint, false, FW_SEMIBOLD);
    int n = board.n(), s = SIDE / n, parity = 1;
    if (rule != Turkish && !isChess())
        for (int i = 0; i < n * n; ++i)
            if (board.c[i]) {
                parity = (i + i / n) & 1;
                break;
            }
    for (int i = 0; i < n * n; ++i) {
        int x = 20 + (i % n) * s, y = 48 + (i / n) * s;
        bool dim = ((i + i / n) & 1) == parity;
        fill(dc, {x, y, x + s, y + s}, dim ? RGB(86, 116, 122) : RGB(218, 229, 220));
        if (!board.c[i])
            continue;
        bool white = (board.c[i] > 0) != dark;
        if (isChess()) {
            wchar_t glyph = wchar_t(0x265F - (std::abs(board.c[i]) - 1));

            auto f = CreateFontW(-s * 4 / 5, 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                 ANTIALIASED_QUALITY, 0, L"Segoe UI Symbol");
            auto old = SelectObject(dc, f);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, bg);
            for (int j = -1; j <= 1; j++)
                for (int k = -1; k <= 1; k++) {
                    RECT r{x + j, y + k, x + s + j, y + s + k};
                    DrawTextW(dc, &glyph, 1, &r, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                }
            SetTextColor(dc, white ? RGB(255, 251, 238) : RGB(29, 38, 53));
            RECT r{x, y, x + s, y + s};
            DrawTextW(dc, &glyph, 1, &r, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
            SelectObject(dc, old);
            DeleteObject(f);
            continue;
        }
        int a = x + s / 2, b = y + s / 2;
        disk(dc, a, b + 1, s * 2 / 5, RGB(14, 29, 39));
        disk(dc, a, b, s * 2 / 5 - 1, white ? RGB(255, 247, 222) : RGB(29, 36, 49));
        disk(dc, a, b, s * 2 / 5 - 5, white ? RGB(222, 212, 190) : RGB(69, 83, 98));
        disk(dc, a, b, s * 2 / 5 - 6, white ? RGB(255, 247, 222) : RGB(29, 36, 49));
        if (std::abs(board.c[i]) == 2)
            label(dc, {x, y, x + s, y + s}, L"Д", s / 2, white ? deep : mint, true, FW_BOLD);
    }
    drawMove(dc, 20, 48, SIDE);
    if (showHint()) {
        if (hint.line.size() > 1)
            label(dc, {20, 416, 380, 440}, L"Ответ соперника   " + notation(hint.line[1]), 16);
        if (hint.line.size() > 2)
            label(dc, {20, 441, 380, 465}, L"Продолжение   " + notation(hint.line[2]), 16);
        label(dc, {20, 468, 380, 492},
              L"Глубина " + to_wstring(hint.depth) + L"   ·   Позиций " + to_wstring(hint.nodes), 14, sub);
    }
    label(dc, {12, 499, 388, 528},
          isChess() ? L"ЛКМ — тип фигуры   ·   ПКМ — цвет   ·   F9 — пауза"
                    : L"Клик по шашке — дамка     ·     F9 — пауза",
          14, sub, true);
}
RECT desktop() {
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    return {x, y, x + GetSystemMetrics(SM_CXVIRTUALSCREEN), y + GetSystemMetrics(SM_CYVIRTUALSCREEN)};
}
Image capture(RECT area) {
    int w = area.right - area.left, h = area.bottom - area.top;
    if (w < 1 || h < 1 || 1LL * w * h > 40000000)
        return {};
    HDC screen = GetDC(nullptr), temp = CreateCompatibleDC(screen);
    BITMAPINFO info{};
    auto &hdr = info.bmiHeader;
    hdr.biSize = sizeof(hdr);
    hdr.biWidth = w;
    hdr.biHeight = -h;
    hdr.biPlanes = 1;
    hdr.biBitCount = 32;
    hdr.biCompression = BI_RGB;
    void *bits = nullptr;
    auto bmp = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    Image im;
    if (bmp && bits) {
        auto old = SelectObject(temp, bmp);
        if (BitBlt(temp, 0, 0, w, h, screen, area.left, area.top, SRCCOPY)) {
            GdiFlush();
            im.w = w;
            im.h = h;
            im.px.assign((uint32_t *)bits, (uint32_t *)bits + size_t(w) * h);
        }
        SelectObject(temp, old);
    }
    if (bmp)
        DeleteObject(bmp);
    DeleteDC(temp);
    ReleaseDC(nullptr, screen);
    return im;
}
BOOL CALLBACK collect(HWND win, LPARAM data) {
    if (!IsWindowVisible(win) || IsIconic(win))
        return TRUE;
    wchar_t cls[100]{}, title[256]{};
    GetClassNameW(win, cls, 100);
    GetWindowTextW(win, title, 256);

    wstring name = title;
    std::transform(name.begin(), name.end(), name.begin(), [](wchar_t c) { return std::towlower(c); });
    auto &wins = *reinterpret_cast<std::vector<HWND> *>(data);
    bool titled = name.find(L"draughts") != wstring::npos || name.find(L"шаш") != wstring::npos ||
                  name.find(L"chess") != wstring::npos || name.find(L"шахмат") != wstring::npos;
    if (win == mainWin || win == mirror || win == overlay || win == selectWin)
        return TRUE;
    if (!titled && wcsncmp(cls, L"Chrome_WidgetWin_", wcslen(L"Chrome_WidgetWin_")) &&
        wcscmp(cls, L"MozillaWindowClass") && wcscmp(cls, L"ApplicationFrameWindow") &&
        name.find(L"firefox") == wstring::npos && name.find(L"chrome") == wstring::npos &&
        name.find(L"opera") == wstring::npos && name.find(L"edge") == wstring::npos &&
        name.find(L"браузер") == wstring::npos)
        return TRUE;
    if (titled || win == GetForegroundWindow())
        wins.insert(wins.begin(), win);
    else
        wins.push_back(win);
    return TRUE;
}
RECT boxRect() { return {region.x, region.y, region.x + region.len, region.y + region.len}; }
void refresh() {
    if (mainWin) {
        auto caption = live ? L"DraughtsCoach  ·  " + headline() : wstring(L"DraughtsCoach");
        SetWindowTextW(mainWin, caption.c_str());
    }
    InvalidateRect(mainWin, nullptr, FALSE);
    InvalidateRect(mirror, nullptr, FALSE);
    if (!live || !separate)
        ShowWindow(mirror, SW_HIDE);
    else if (!IsWindowVisible(mirror))
        ShowWindow(mirror, SW_SHOWNOACTIVATE);
    if (!separate && live && !paused && !hidden && !waiting) {
        SetWindowPos(overlay, HWND_TOPMOST, region.x, region.y, region.len, region.len,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(overlay, nullptr, FALSE);
    } else
        ShowWindow(overlay, SW_HIDE);
}
void analyse() {
    progress = 0;
    ++generation;
    hint = {};
    busy = live && board.turn == 1 && !paused && !waiting && (!isChess() || chess::valid(board));
    if (busy)
        worker.submit();
    refresh();
}
void stop(const wstring &text) {
    live = false;
    status = text;
    waiting = paused = false;
    analyse();
}
void placeMirror() {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT r = boxRect(), m{};
    GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &mi);
    GetWindowRect(mirror, &m);
    int w = m.right - m.left, h = m.bottom - m.top;
    auto a = mi.rcWork;
    int x = a.right - r.right >= r.left - a.left ? a.right - w - 6 : a.left + 6;
    int y = std::max<int>(a.top, std::min<int>(r.top, a.bottom - h));
    SetWindowPos(mirror, HWND_TOPMOST, x, y, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE);
}
bool connectBoard(Box b, HWND owner, Reading seen) {
    if (!seen.valid)
        return false;
    bool same = live && board.rule == rule && matches(board, seen.pieces);
    if (isChess()) {
        if (hasFen) {
            if (!matches(preset, seen.pieces))
                return false;
            board = preset;
            hasFen = false;
        } else if (!same) {
            if (!live || board.rule != Chess || !chess::track(board, seen.pieces, seen.types))
                board = recognizeChess(seen, dark, board.turn);
        }
        if (!chess::valid(board))
            separate = true;
    } else if (!same) {
        int turn = board.turn;
        board = {};
        board.turn = turn;
        board.rule = rule;
        board.c = seen.pieces;
        for (int i = 0; i < board.n(); ++i) {
            if (board.c[i] == 1)
                board.c[i] = 2;
            int k = board.n() * board.n() - 1 - i;
            if (board.c[k] == -1)
                board.c[k] = -2;
        }
    }
    region = b;
    sourceWin = owner;
    lastRead = seen.pieces;
    repeats = 0;
    paused = waiting = hidden = false;
    live = true;
    placeMirror();
    ShowWindow(mainWin, SW_SHOWMINNOACTIVE);
    analyse();
    return true;
}
void scan() {
    scanPending = false;
    bool manual = manualPending;
    int n = sizeOf(rule);
    DwmFlush();
    if (manualPending) {
        manualPending = false;
        auto im = capture(boxRect());
        HWND src =
            GetAncestor(WindowFromPoint({region.x + region.len / 2, region.y + region.len / 2}), GA_ROOT);
        foundGrid = im.w && gridQuality(im, {0, 0, region.len}, n) >= 74;
        if (im.w && connectBoard(region, src, observe(im, {0, 0, region.len}, rule, dark)))
            return;
    } else {
        std::vector<HWND> wins;

        EnumWindows(collect, (LPARAM)&wins);
        for (auto win : wins) {
            RECT rr{}, clip{}, desk = desktop();
            GetWindowRect(win, &rr);
            if (!IntersectRect(&clip, &rr, &desk) || clip.right - clip.left < n * 18 ||
                clip.bottom - clip.top < n * 18)
                continue;
            auto im = capture(clip);
            auto b = locate(im, n);
            if (!b.len)
                continue;
            foundGrid = true;
            auto seen = observe(im, b, rule, dark);
            b.x += clip.left;
            b.y += clip.top;
            HWND owner = GetAncestor(WindowFromPoint({b.x + b.len / 2, b.y + b.len / 2}), GA_ROOT);
            if (!owner || std::find(wins.begin(), wins.end(), owner) == wins.end())
                continue;
            if (connectBoard(b, owner, seen))
                return;
        }
    }
    if (!manual && ++attempts < 3) {
        scanPending = true;
        SetTimer(mainWin, 2, 480, nullptr);
        return;
    }
    stop(hasFen && foundGrid ? L"Сверьте FEN, цвет снизу и позицию на экране."
         : foundGrid         ? L"Сетка найдена. Проверьте вкладку, цвет фигур и тему."
                             : L"Сетка не найдена. Выделите доску вручную без рамки.");
    ShowWindow(mainWin, SW_RESTORE);
    SetForegroundWindow(mainWin);
}
void beginSearch(bool manual) {
    if (scanPending || IsWindowVisible(selectWin))
        return;
    ++generation;
    busy = false;
    hint = {};
    attempts = 0;
    foundGrid = false;
    ShowWindow(overlay, SW_HIDE);
    ShowWindow(mirror, SW_HIDE);
    ShowWindow(mainWin, SW_MINIMIZE);
    if (manual) {
        RECT d = desktop();
        dragging = false;
        SetWindowPos(selectWin, HWND_TOPMOST, d.left, d.top, d.right - d.left, d.bottom - d.top,
                     SWP_SHOWWINDOW);
        SetForegroundWindow(selectWin);
        SetFocus(selectWin);
    } else {
        scanPending = true;
        SetTimer(mainWin, 2, 330, nullptr);
    }
}
void lost(const wstring &msg) {
    if (waiting && status == msg)
        return;
    waiting = true;
    status = msg;
    ++generation;
    busy = false;
    hint = {};
    refresh();
}
void tick() {
    if (!live || paused || scanPending || IsWindowVisible(selectWin))
        return;
    HWND active = GetForegroundWindow();
    if (!IsWindow(sourceWin) || IsIconic(sourceWin) ||
        (active && active != sourceWin && active != mainWin && active != mirror && active != overlay)) {
        lost(L"Верните окно браузера. F7 — повторный поиск.");
        return;
    }
    bool suppress = !overlayExcluded && IsWindowVisible(overlay);
    if (suppress) {
        ShowWindow(overlay, SW_HIDE);
        DwmFlush();
    }
    auto im = capture(boxRect());
    auto seen = observe(im, {0, 0, region.len}, rule, dark);
    if (IsWindowVisible(overlay) && (!seen.valid || !matches(board, seen.pieces))) {
        // Some compositors include the transparent hint layer in a screen DC.
        ShowWindow(overlay, SW_HIDE);
        DwmFlush();
        suppress = true;
        auto clean = capture(boxRect());
        seen = observe(clean, {0, 0, region.len}, rule, dark);
    }
    if (!seen.valid) {
        repeats = 0;
        waiting = true;
        status = L"Покажите доску целиком. F7 — повторный поиск.";
        refresh();
        return;
    }
    if (matches(board, seen.pieces)) {
        if (progress) {
            progress = 0;
            refresh();
        }
        repeats = 0;
        if (waiting) {
            waiting = false;
            if (!hint.line.empty() || busy)
                refresh();
            else
                analyse();
        } else if (suppress)
            refresh();
        return;
    }
    if (!hint.line.empty()) {
        int j = partialJump(board, hint.line.front(), seen.pieces);
        if (j) {
            progress = j;
            repeats = 0;
            waiting = false;
            refresh();
            return;
        }
    }
    if (lastRead != seen.pieces) {
        lastRead = seen.pieces;
        repeats = 0;
    }
    ++repeats;
    if (repeats < 2) {
        waiting = true;
        status = L"Проверяю изменение позиции…";
        refresh();
        return;
    }
    if (repeats > 2)
        return;
    if (isChess() ? chess::track(board, seen.pieces, seen.types) : follow(board, seen.pieces)) {
        waiting = false;
        repeats = 0;
        analyse();
    } else
        lost(isChess() ? L"Проверьте позицию и очередь хода. F7 — сверка."
                       : L"Завершите взятие или нажмите F7 для сверки.");
}
void action(int id) {
    if (scanPending || IsWindowVisible(selectWin))
        return;
    if (id == 30 || id == 31) {
        if ((id == 31) == isChess())
            return;
        if (!isChess())
            previousDraughts = rule;
        rule = id == 31 ? Chess : previousDraughts;
        hasFen = false;
        board = {};
        board.rule = rule;
        board.turn = ((rule == English) != dark) ? -1 : 1;
        stop(L"Проверьте цвет снизу и нажмите «Найти доску».");
        return;
    }
    if (id == 32 && isChess()) {
        if (hasFen) {
            hasFen = false;
            stop(L"FEN сброшен. Используется позиция с экрана.");
            return;
        }
        std::string text;
        if (OpenClipboard(mainWin)) {
            HANDLE h = GetClipboardData(CF_UNICODETEXT);
            auto data = h ? (const wchar_t *)GlobalLock(h) : nullptr;
            if (data) {
                size_t limit = std::min<size_t>(GlobalSize(h) / sizeof(wchar_t), 256);
                for (size_t i = 0; i < limit && data[i] && data[i] < 128; i++)
                    text += char(data[i]);
                GlobalUnlock(h);
            }
            CloseClipboard();
        }
        if (!chess::fen(text, dark, preset)) {
            MessageBoxW(mainWin,
                        L"Скопируйте FEN с расстановкой, ходом, рокировкой и полем взятия на проходе.",
                        L"Не удалось прочитать FEN", MB_OK | MB_ICONINFORMATION);
            return;
        }
        hasFen = true;
        board.turn = preset.turn;
        stop(L"FEN принят. Нажмите «Найти доску» для сверки с экраном.");
        return;
    }
    if (id == 20 || id == 21) {
        beginSearch(id == 21);
        return;
    }
    if (id == 10 || id == 11) {
        separate = id == 11;
        if (separate && live)
            placeMirror();
        refresh();
        return;
    }
    if (id < 9 && int(rule) != id) {
        rule = Rule(id);
        board.turn = ((rule == English) != dark) ? -1 : 1;
        stop(L"Выбран новый вариант. Нажмите «Найти доску».");
        return;
    }
    if ((id == 12 || id == 13) && dark != (id == 13)) {
        dark = id == 13;
        hasFen = false;
        board.turn = ((rule == English) != dark) ? -1 : 1;
        stop(L"Выберите, чей сейчас ход, и нажмите «Найти доску».");
        return;
    }
    if (id == 14 || id == 15) {
        board.turn = id == 14 ? 1 : -1;
        if (hasFen && board.turn != preset.turn) {
            hasFen = false;
            status = L"Очередь изменена. FEN сброшен.";
        }
    }
    if (id >= 16 && id <= 18)
        speed = id - 16;
    analyse();
}
void key(int vk) {
    if (IsWindowVisible(selectWin) || scanPending)
        return;
    if (vk == VK_F6) {
        hidden = !hidden;
        refresh();
    }
    if (vk == VK_F7)
        beginSearch(false);
    if (vk == VK_F8)
        action(separate ? 10 : 11);
    if (vk == VK_F9 && live) {
        paused = !paused;
        analyse();
    }
}
RECT selection() {
    return {std::min(anchor.x, cursorPos.x), std::min(anchor.y, cursorPos.y), std::max(anchor.x, cursorPos.x),
            std::max(anchor.y, cursorPos.y)};
}
void cancelSelect() {
    dragging = false;
    ReleaseCapture();
    ShowWindow(selectWin, SW_HIDE);
    ShowWindow(mainWin, SW_RESTORE);
    analyse();
}
LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC screen = BeginPaint(h, &ps);
        RECT r{};
        GetClientRect(h, &r);
        if (r.right && r.bottom) {
            auto dc = CreateCompatibleDC(screen);
            auto bitmap = CreateCompatibleBitmap(screen, r.right, r.bottom);
            auto old = SelectObject(dc, bitmap);
            if (h == mainWin)
                paintMain(dc);
            else if (h == mirror)
                paintMirror(dc);
            else if (h == overlay) {
                fill(dc, r, keyColor);
                // Small corner marks confirm detection even before the first recommendation.
                int w = std::clamp(region.len / 28, 8, 24);
                for (int a : {0, 1})
                    for (int b : {0, 1}) {
                        int x = a ? region.len - 3 : 2, y = b ? region.len - 3 : 2;
                        stroke(dc, x, y, x + (a ? -w : w), y, 3, mint);
                        stroke(dc, x, y, x, y + (b ? -w : w), 3, mint);
                    }
                drawMove(dc, 0, 0, region.len);
            } else {
                fill(dc, r, RGB(14, 24, 45));
                if (dragging) {
                    RECT box = selection();
                    fill(dc, box, keyColor);
                    frame(dc, box, 5, mint);
                }
                label(dc, {0, 15, r.right, 70}, L"Выделите только клетки доски от угла до угла. Esc — отмена",
                      24, ink, true, FW_BOLD);
            }
            BitBlt(screen, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
            SelectObject(dc, old);
            DeleteObject(bitmap);
            DeleteDC(dc);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_NCHITTEST:
        if (h == overlay)
            return HTTRANSPARENT;
        break;
    case WM_RBUTTONDOWN:
        if (h != mirror || !isChess())
            break;
        [[fallthrough]];
    case WM_LBUTTONDOWN: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (h == selectWin) {
            anchor = cursorPos = p;
            dragging = true;
            SetCapture(h);
        }
        if (h == mainWin)
            for (auto b : buttons)
                if (PtInRect(&b.r, p)) {
                    action(b.id);
                    break;
                }
        if (h == mirror && live && p.x >= 20 && p.x < 380 && p.y >= 48 && p.y < 408) {
            int n = board.n(), i = (p.x - 20) * n / SIDE + ((p.y - 48) * n / SIDE) * n;
            auto &c = board.c[i];
            if (isChess()) {
                if (msg == WM_RBUTTONDOWN)
                    c = c ? -c : -1;
                else
                    c = (c < 0 ? -1 : 1) * ((std::abs(c) + 1) % 7);
                board.castle = 0;
                board.ep = -1;
                analyse();
            } else if (c) {
                c = std::abs(c) == 1 ? c * 2 : c / 2;
                analyse();
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (h == selectWin && dragging) {
            cursorPos = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            InvalidateRect(h, nullptr, FALSE);
        }
        break;
    case WM_LBUTTONUP:
        if (h == selectWin && dragging) {
            cursorPos = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            dragging = false;
            ReleaseCapture();
            RECT r = selection();
            int w = r.right - r.left, t = r.bottom - r.top;
            if (w < sizeOf(rule) * 18 || std::abs(w - t) > w / 12) {
                cancelSelect();
                return 0;
            }
            region = {int(r.left + desktop().left), int(r.top + desktop().top), (w + t) / 2};
            ShowWindow(h, SW_HIDE);
            scanPending = manualPending = true;
            SetTimer(mainWin, 2, 160, nullptr);
        }
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE && h == selectWin)
            cancelSelect();
        else if (!(lp & (1LL << 30)))
            key(int(wp));
        return 0;
    case WM_HOTKEY:
        key(int(wp));
        return 0;
    case WM_TIMER:
        if (wp == 2) {
            KillTimer(h, 2);
            scan();
        } else if (wp == 1)
            tick();
        return 0;
    case READY: {
        std::lock_guard<std::mutex> l(worker.lock);
        if (int(wp) == generation && worker.done == generation) {
            hint = std::move(worker.result);
            busy = false;
            refresh();
        }
        return 0;
    }
    case WM_CLOSE:
        if (h == mirror) {
            action(10);
            ShowWindow(mainWin, SW_RESTORE);
            return 0;
        }
        if (h == selectWin) {
            cancelSelect();
            return 0;
        }
        if (h == mainWin) {
            worker.finish();
            DestroyWindow(h);
            return 0;
        }
        break;
    case WM_DESTROY:
        if (h == mainWin)
            PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}
int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW cls{};
    cls.hInstance = inst;
    cls.lpfnWndProc = proc;
    cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(101));
    cls.lpszClassName = L"DraughtsCoach";
    if (!RegisterClassW(&cls))
        return 1;
    cls.lpszClassName = L"DCSelect";
    cls.hCursor = LoadCursor(nullptr, IDC_CROSS);
    RegisterClassW(&cls);
    auto window = [&](LPCWSTR title, int w, int h, DWORD style, DWORD ex) {
        RECT r{0, 0, w, h};
        AdjustWindowRectEx(&r, style, FALSE, ex);
        return CreateWindowExW(ex, L"DraughtsCoach", title, style, CW_USEDEFAULT, CW_USEDEFAULT,
                               r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);
    };
    DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    mainWin = window(L"DraughtsCoach", MW, MH, style, 0);
    mirror = window(L"DraughtsCoach   /   Позиция", AW, AH, WS_CAPTION | WS_SYSMENU,
                    WS_EX_TOPMOST | WS_EX_TOOLWINDOW);
    DWORD layer = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED;
    overlay = window(L"Подсказка", 1, 1, WS_POPUP, layer | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT);
    selectWin = CreateWindowExW(layer, L"DCSelect", L"Область доски", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                                inst, nullptr);
    if (!mainWin || !mirror || !overlay || !selectWin)
        return 2;
    SetLayeredWindowAttributes(overlay, keyColor, 255, LWA_COLORKEY);
    SetLayeredWindowAttributes(selectWin, keyColor, 145, LWA_ALPHA | LWA_COLORKEY);
    overlayExcluded = SetWindowDisplayAffinity(overlay, 0x11) != FALSE;
    BOOL darkTitle = TRUE;
    for (HWND h : {mainWin, mirror})
        DwmSetWindowAttribute(h, 20, &darkTitle, sizeof(BOOL));
    for (int vk = VK_F6; vk <= VK_F9; vk++)
        if (!RegisterHotKey(mainWin, vk, MOD_NOREPEAT, vk))
            ++hotErrors;
    worker.start();
    SetTimer(mainWin, 1, 340, nullptr);
    ShowWindow(mainWin, SW_SHOW);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
