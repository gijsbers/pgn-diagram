#include "graphics.h"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <sys/stat.h>
namespace pgn_graphics {
void fail(const std::string& s) {
    throw std::runtime_error(s);
}

bool space(int c) {
    return c != EOF && std::isspace(static_cast<unsigned char>(c));
}

std::string lower(std::string s) {
    for (std::size_t i = 0; i < s.size(); ++i)
        s[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
    return s;
}

int number(const std::string& s, int min, int max) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos)
        fail("invalid number: " + s);
    char* end = 0;
    errno = 0;
    long v = std::strtol(s.c_str(), &end, 10);
    if (errno || *end || v < min || v > max) fail("number out of range: " + s);
    return static_cast<int>(v);
}
// Token-aware streaming record splitter. Retains only one record, recognises
// top-level result markers, and never splits on tokens inside comments/RAVs/tags.
class Reader {
    std::istream& in;
    bool line_start;
    bool pending_tag;
    int get() {
        int c = in.get();
        if (c != EOF) line_start = (c == '\n');
        return c;
    }
    void append(std::string& s, int c) {
        if (s.size() >= 64u * 1024u * 1024u) fail("PGN record exceeds 64 MiB");
        s += static_cast<char>(c);
    }
    void until(std::string& s, int end, bool required) {
        int c;
        while ((c = get()) != EOF) {
            append(s, c);
            if (c == end) return;
        }
        if (required) fail("unterminated PGN comment");
    }
    void tag(std::string& s) {
        bool quoted = false, escaped = false;
        int c;
        while ((c = get()) != EOF) {
            append(s, c);
            if (!escaped && c == '"') quoted = !quoted;
            if (!escaped && !quoted && c == ']') return;
            if (escaped) escaped = false;
            else if (c == '\\' && quoted) escaped = true;
        }
        fail("unterminated PGN tag");
    }
    static bool delimiter(int c) {
        return c == EOF || space(c) || c == '[' || c == ']' || c == '{'
            || c == '}' || c == '(' || c == ')' || c == ';' || c == '$';
    }
public:
    explicit Reader(std::istream& input) : in(input), line_start(true),
        pending_tag(false) {
        if (in.peek() == 0xef) {
            if (get() != 0xef || get() != 0xbb || get() != 0xbf)
                fail("invalid UTF-8 BOM");
            line_start = true;
        }
    }
    bool next(std::string& s) {
        s.clear();
        bool active = false, moves = false;
        int depth = 0;
        if (pending_tag) {
            append(s, '[');
            tag(s);
            active = true;
            pending_tag = false;
        }
        while (true) {
            bool first = line_start;
            int c = get();
            if (c == EOF) {
                if (in.bad()) fail("PGN read error");
                if (depth) fail("unclosed PGN variation");
                return active;
            }
            if (space(c)) {
                if (active) append(s, c);
                continue;
            }
            if (c == '{' || c == ';' || (c == '%' && first)) {
                std::string discard;
                std::string& dest = (active && moves) ? s : discard;
                append(dest, c);
                until(dest, c == '{' ? '}' : '\n', c == '{');
                if (active && !moves) append(s, '\n');
                continue;
            }
            if (c == '[') {
                if (depth == 0 && moves) {
                    pending_tag = true;
                    return active;
                }
                append(s, c);
                tag(s);
                active = true;
                continue;
            }
            if (c == '(') {
                if (depth == INT_MAX) fail("PGN variation depth overflow");
                ++depth;
                append(s, c);
                active = true;
                moves = true;
                continue;
            }
            if (c == ')') {
                if (depth == 0) fail("unexpected ')' in PGN");
                --depth;
                append(s, c);
                continue;
            }
            if (c == ']' || c == '}') fail("unexpected closing PGN delimiter");
            if (c == '$') {
                append(s, c);
                while (in.peek() >= '0' && in.peek() <= '9') append(s, get());
                active = true;
                continue;
            }
            std::string word;
            append(word, c);
            while (!delimiter(in.peek())) {
                append(word, get());
            }
            if (word.size() > 64u * 1024u * 1024u - s.size())
                fail("PGN record exceeds 64 MiB");
            s += word;
            active = true;
            moves = true;
            if (depth == 0 && (word == "1-0" || word == "0-1" ||
                               word == "1/2-1/2" || word == "*"))
                return true;
        }
    }
};
bool zero_position(const std::string& s) {
    return s == "0" || s == "0p" || s == "0w" || s == "0b";
}

int target_ply(const std::string& at, const Position& initial) {
    if (zero_position(at)) return 0;
    if (at.size() < 2) fail("position must be 0, Np, Nw or Nb");
    char mode = at[at.size() - 1];
    int n = number(at.substr(0, at.size() - 1), 1, INT_MAX);
    if (mode == 'p') return n;
    if (mode != 'w' && mode != 'b') fail("position suffix must be p, w or b");
    // Work in relative move numbers before multiplying, avoiding signed overflow.
    if (n < initial.fullmove_number())
        fail("selected move precedes the PGN starting position");
    unsigned long delta = static_cast<unsigned long>(n
        - initial.fullmove_number());
    unsigned long k = 2ul * delta + (mode == 'w' ? 1ul : 2ul);
    if (initial.side_to_move() == BLACK)--k;
    if (k == 0 || k > static_cast<unsigned long>(INT_MAX))
        fail("selected move precedes start or exceeds ply range");
    return static_cast<int>(k);
}

std::string parse_error(const PgnDocument& doc) {
    if (doc.errors.empty()) return "cannot read PGN position";
    std::ostringstream s;
    s << "PGN line " << doc.errors[0].line << ", column "
        << doc.errors[0].column << ": " << doc.errors[0].message;
    return s.str();
}

std::string read_record(const Options& o) {
    std::ifstream file(o.pgn.c_str(), std::ios::binary);
    if (!file) fail("cannot open PGN: " + o.pgn);
    Reader reader(file);
    std::string record;
    for (int i = 0; i < o.game; ++i)
        if (!reader.next(record)) fail("PGN game index not found");
    return record;
}

const PgnGame* parse_game(const std::string& record, PgnDocument& doc,
    int max_ply) {
    if (!PgnParser::parse_opening(record, doc, max_ply)
        || doc.games.size() != 1)
        fail(parse_error(doc));
    const PgnGame* g = doc.games[0];
    if (g->initial_position.variant() != STANDARD_CHESS)
        fail("only standard chess is supported");
    if (g->tag_value("FEN") &&
        (!g->tag_value("SetUp") || *g->tag_value("SetUp") != "1"))
        fail("PGN FEN requires [SetUp \"1\"]");
    return g;
}

struct RGB {
    unsigned char r, g, b;
    RGB(int a = 0, int c = 0, int d = 0) : r(static_cast<unsigned char>(a)),
        g(static_cast<unsigned char>(c)), b(static_cast<unsigned char>(d)) {}
};
RGB gray(int v) {
    return RGB(v, v, v);
}
#include "colours.inc"
void print_palette() {
    for (std::size_t i = 0; i < sizeof(named_colours)
        / sizeof(*named_colours); ++i) {
        std::cout << std::left << std::setw(22) << named_colours[i].name
                  << " #" << std::right << std::uppercase << std::hex
                  << std::setfill('0') << std::setw(6) << named_colours[i].rgb
                  << std::setfill(' ') << '\n';
    }
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

RGB parse_colour(const std::string& raw) {
    std::string s = lower(raw);
    unsigned int v = 0;
    for (std::size_t i = 0; i < sizeof(named_colours)
        / sizeof(*named_colours); ++i) if (s == named_colours[i].name) {
        v = named_colours[i].rgb;
        return RGB(v >> 16, (v >> 8) & 255, v & 255);
    }
    if (!s.empty() && s[0] == '#') s.erase(0, 1);
    if (s.size() != 3 && s.size() != 6)
        fail("invalid colour: " + raw + " (use a CSS name or #RGB/#RRGGBB)");
    for (std::size_t i = 0; i < s.size(); ++i) {
        int digit = hex_digit(s[i]);
        if (digit < 0) fail("invalid colour: " + raw);
        v = v * 16 + digit;
    }
    if (s.size() == 3)
        return RGB((v >> 8) * 17, ((v >> 4) & 15) * 17, (v & 15) * 17);
    return RGB(v >> 16, (v >> 8) & 255, v & 255);
}

double linear_channel(unsigned char c) {
    double s = c / 255.0;
    return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
}

double luminance(RGB c) {
    return .2126 * linear_channel(c.r) + .7152 * linear_channel(c.g) + .0722
        * linear_channel(c.b);
}

RGB monochrome(RGB c) {
    double l = luminance(c);
    double s = l <= .0031308 ? 12.92 * l : 1.055 * std::pow(l, 1.0 / 2.4)
        - .055;
    return gray(static_cast<int>(s * 255 + .5));
}

RGB contrast(RGB bg) {
    double l = luminance(bg);
    return (l + .05) / .05 >= 1.05 / (l + .05) ? gray(0) : gray(255);
}

RGB mix(RGB a, RGB b) {
    return RGB((a.r + b.r) / 2, (a.g + b.g) / 2, (a.b + b.b) / 2);
}

RGB chosen_colour(const std::string& s, RGB fallback, bool mono) {
    if (s.empty()) return fallback;
    RGB c = parse_colour(s);
    return mono ? monochrome(c) : c;
}

struct Point {
    double x, y;
    Point(double a = 0, double b = 0) : x(a), y(b) {}
};
typedef std::vector<Point> Poly;
struct Shape {
    Poly p;
    RGB color;
    Shape(const Poly& v, RGB c) : p(v), color(c) {}
};
class Drawing {
public:
    std::vector<Shape> shapes;
    void poly(const Poly& p, RGB c) {
        if (p.size() >= 3) shapes.push_back(Shape(p, c));
    }
    void rect(double x, double y, double w, double h, RGB c) {
        Poly p;
        p.push_back(Point(x, y));
        p.push_back(Point(x + w, y));
        p.push_back(Point(x + w, y + h));
        p.push_back(Point(x, y + h));
        poly(p, c);
    }
    void circle(double x, double y, double r, RGB c) {
        Poly p;
        const int count = r < 3 ? 12 : 48;
        for (int i = 0; i < count; ++i) {
            double a = i * 6.283185307179586 / count;
            p.push_back(Point(x + r * std::cos(a), y + r * std::sin(a)));
        }
        poly(p, c);
    }
    void line(Point a, Point b, double width, RGB c, bool round = true) {
        double dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy
            * dy);
        if (len < 0.0001) return;
        double x = -dy * width / (2 * len), y = dx * width / (2 * len);
        Poly p;
        p.push_back(Point(a.x + x, a.y + y));
        p.push_back(Point(b.x + x, b.y + y));
        p.push_back(Point(b.x - x, b.y - y));
        p.push_back(Point(a.x - x, a.y - y));
        poly(p, c);
        if (round) {
            circle(a.x, a.y, width / 2, c);
            circle(b.x, b.y, width / 2, c);
        }
    }
    void outline(const Poly& p, RGB fill, RGB edge, double w) {
        poly(p, fill);
        for (std::size_t i = 0; i < p.size(); ++i) {
            line(p[i], p[(i + 1) % p.size()], w, edge, false);
            circle(p[i].x, p[i].y, w / 2, edge);
        }
    }
};
struct PieceArtist {
    Drawing& d;
    double x, y, s;
    RGB fill, edge, detail;
    PieceArtist(Drawing& a, double b, double c, double sc, bool white,
                bool monochrome)
        : d(a), x(b), y(c), s(sc),
          fill(white ? (monochrome ? gray(250) : RGB(255, 251, 237))
                     : (monochrome ? gray(46) : RGB(35, 47, 45))),
          edge(monochrome ? gray(24) : RGB(25, 36, 32)),
          detail(white ? (monochrome ? gray(58) : RGB(73, 85, 75))
                       : (monochrome ? gray(188) : RGB(181, 196, 184))) {}
    Point p(double a, double b) const {
        return Point(x + a * s / 100, y + b * s / 100);
    }
    void form(const double* v, std::size_t n) {
        Poly a;
        for (std::size_t i = 0; i < n; i += 2) a.push_back(p(v[i], v[i + 1]));
        d.outline(a, fill, edge, 2.4 * s / 100);
    }
    void disk(double a, double b, double r) {
        Point q = p(a, b);
        d.circle(q.x, q.y, (r + 1.2) * s / 100, edge);
        d.circle(q.x, q.y, r * s / 100, fill);
    }
    void stroke(double a, double b, double c, double e, double w = 2.2) {
        d.line(p(a, b), p(c, e), w * s / 100, detail);
    }
    void base() {
        const double a[] = { 24, 72, 76, 72, 81, 79, 81, 84, 86, 88, 86, 93,
            14, 93, 14, 88, 19, 84, 19, 79 };
        form(a, sizeof(a) / sizeof(*a));
        stroke(20, 86, 80, 86);
    }
    void draw(int type) {
        if (type == PAWN) {
            const double a[] = { 40, 39, 60, 39, 59, 48, 62, 59, 69, 69, 75,
                77, 25, 77, 31, 69, 38, 59, 41, 48 };
            form(a, sizeof(a) / sizeof(*a));
            disk(50, 27, 15);
            base();
        }
        else if (type == KNIGHT) {
            const double a[] = { 24, 77, 26, 64, 33, 54, 49, 43, 44, 37, 35,
                45, 20, 46, 16, 39, 25, 30, 39, 18, 42, 8, 52, 16, 63, 12, 74,
                25, 79, 41, 78, 59, 71, 77 };
            form(a, sizeof(a) / sizeof(*a));
            stroke(28, 34, 32, 31, 4);
            stroke(57, 23, 66, 34);
            stroke(66, 34, 67, 48);
            base();
        }
        else if (type == BISHOP) {
            const double a[] = { 39, 53, 61, 53, 58, 61, 63, 70, 72, 77, 28,
                77, 37, 70, 42, 61 };
            form(a, sizeof(a) / sizeof(*a));
            const double b[] = { 50, 9, 57, 17, 68, 31, 69, 40, 65, 48, 58, 53,
                50, 56, 42, 53, 35, 48, 31, 40, 32, 31, 43, 17 };
            form(b, sizeof(b) / sizeof(*b));
            stroke(45, 34, 56, 20, 3.8);
            stroke(35, 47, 65, 47);
            base();
        }
        else if (type == ROOK) {
            const double a[] = { 23, 18, 36, 18, 36, 29, 44, 29, 44, 18, 56,
                18, 56, 29, 64, 29, 64, 18, 77, 18, 77, 39, 68, 46, 68, 65, 76,
                77, 24, 77, 32, 65, 32, 46, 23, 39 };
            form(a, sizeof(a) / sizeof(*a));
            stroke(25, 39, 75, 39);
            stroke(34, 65, 66, 65);
            base();
        }
        else if (type == QUEEN) {
            const double a[] = { 18, 30, 35, 46, 34, 22, 47, 43, 50, 15, 53,
                43, 66, 22, 65, 46, 82, 30, 70, 61, 67, 68, 76, 77, 24, 77, 33,
                68, 30, 61 };
            form(a, sizeof(a) / sizeof(*a));
            disk(18, 26, 4);
            disk(34, 18, 4);
            disk(50, 11, 4);
            disk(66, 18, 4);
            disk(82, 26, 4);
            stroke(30, 61, 70, 61);
            base();
        }
        else if (type == KING) {
            const double a[] = { 44, 8, 56, 8, 56, 17, 65, 17, 65, 26, 56, 26,
                56, 36, 67, 29, 77, 32, 81, 42, 76, 55, 67, 63, 65, 69, 76, 77,
                24, 77, 35, 69, 33, 63, 24, 55, 19, 42, 23, 32, 33, 29, 44, 36,
                44, 26, 35, 26, 35, 17, 44, 17 };
            form(a, sizeof(a) / sizeof(*a));
            stroke(50, 38, 50, 61);
            stroke(33, 63, 67, 63);
            base();
        }
    }
};
// Original rounded monoline coordinate alphabet. Curves are flattened into
// short strokes shared by the SVG and supersampled PNG renderers.
class Letter {
    Drawing& d;
    double x, y, scale;
    RGB ink;
    Point current;
    Point point(double a, double b) const {
        return Point(x + (a - 5) * scale, y + (b - 7) * scale);
    }
public:
    Letter(Drawing& dr, double cx, double cy, double sc, RGB c) : d(dr),
        x(cx), y(cy), scale(sc), ink(c) {}
    void m(double a, double b) {
        current = point(a, b);
    }
    void l(double a, double b) {
        Point end = point(a, b);
        d.line(current, end, 1.30 * scale, ink);
        current = end;
    }
    void q(double a, double b, double c, double e) {
        Point start = current, control = point(a, b), end = point(c, e);
        for (int i = 1; i <= 8; ++i) {
            double t = i / 8.0, u = 1 - t;
            Point p(u * u * start.x + 2 * u * t * control.x + t * t * end.x,
                u * u * start.y + 2 * u * t * control.y + t * t * end.y);
            d.line(current, p, 1.30 * scale, ink);
            current = p;
        }
    }
};
void label(Drawing& d, char c, double cx, double cy, double scale, RGB ink) {
    Letter g(d, cx, cy, scale, ink);
    switch (c) {
    case 'a':
        g.m(2, 5);
        g.q(4, 3, 7, 5);
        g.q(8, 6, 8, 8);
        g.l(8, 12);
        g.m(8, 8);
        g.q(1, 6, 1, 10);
        g.q(1, 14, 8, 11);
        break;
    case 'b':
        g.m(2, 1);
        g.l(2, 12);
        g.m(2, 6);
        g.q(5, 2, 8, 5);
        g.q(10, 8, 8, 11);
        g.q(5, 14, 2, 10);
        break;
    case 'c':
        g.m(8, 5);
        g.q(4, 2, 2, 5);
        g.q(0, 8, 2, 11);
        g.q(5, 14, 8, 11);
        break;
    case 'd':
        g.m(8, 1);
        g.l(8, 12);
        g.m(8, 6);
        g.q(5, 2, 2, 5);
        g.q(0, 8, 2, 11);
        g.q(5, 14, 8, 10);
        break;
    case 'e':
        g.m(2, 8);
        g.l(8, 8);
        g.q(8, 3, 5, 4);
        g.q(1, 4, 1, 9);
        g.q(2, 14, 8, 11);
        break;
    case 'f':
        g.m(4, 12);
        g.l(4, 4);
        g.q(4, 0, 8, 2);
        g.m(1, 5);
        g.l(8, 5);
        break;
    case 'g':
        g.m(8, 4);
        g.l(8, 13);
        g.q(8, 17, 2, 15);
        g.m(8, 6);
        g.q(5, 2, 2, 5);
        g.q(0, 8, 2, 11);
        g.q(5, 14, 8, 10);
        break;
    case 'h':
        g.m(2, 1);
        g.l(2, 12);
        g.m(2, 7);
        g.q(8, 1, 8, 7);
        g.l(8, 12);
        break;
    case '1':
        g.m(3, 4);
        g.l(5, 2);
        g.l(5, 12);
        g.m(2, 12);
        g.l(8, 12);
        break;
    case '2':
        g.m(2, 4);
        g.q(3, 0, 7, 2);
        g.q(11, 5, 6, 8);
        g.l(2, 12);
        g.l(8, 12);
        break;
    case '3':
        g.m(2, 3);
        g.q(5, 0, 8, 3);
        g.q(9, 6, 5, 7);
        g.q(10, 8, 8, 11);
        g.q(5, 14, 2, 11);
        break;
    case '4':
        g.m(7, 12);
        g.l(7, 2);
        g.l(1, 9);
        g.l(9, 9);
        break;
    case '5':
        g.m(8, 2);
        g.l(2, 2);
        g.l(2, 7);
        g.q(7, 4, 8, 8);
        g.q(10, 14, 2, 11);
        break;
    case '6':
        g.m(8, 3);
        g.q(3, 0, 2, 6);
        g.q(0, 13, 5, 12);
        g.q(9, 12, 8, 8);
        g.q(6, 5, 2, 8);
        break;
    case '7':
        g.m(2, 2);
        g.l(8, 2);
        g.l(4, 12);
        break;
    case '8':
        g.m(5, 7);
        g.q(0, 5, 2, 3);
        g.q(5, 0, 8, 3);
        g.q(10, 5, 5, 7);
        g.q(0, 9, 2, 11);
        g.q(5, 14, 8, 11);
        g.q(10, 9, 5, 7);
        break;
    }
}

Point center(int square, bool flip, double margin, double cell) {
    int file = square % 8, rank = square / 8;
    return Point(margin + (flip ? 7 - file : file) * cell + cell / 2, margin
        + (flip ? rank : 7 - rank) * cell + cell / 2);
}

Drawing render(const Selected& r, const Options& o, const Move* moving = 0,
    double progress = 0) {
    Drawing d;
    const double margin = (o.coords || o.turn) ? 42 : 16, cell = (800 - 2
        * margin) / 8;
    RGB border = o.gray ? gray(245) : RGB(250, 248, 241), light = o.gray
        ? gray(236) : RGB(239, 231, 210), dark = o.gray ? gray(148) : RGB(130,
        156, 139), ink = o.gray ? gray(42) : RGB(32, 53, 45);
    border = chosen_colour(o.border, border, o.gray);
    light = chosen_colour(o.light, light, o.gray);
    dark = chosen_colour(o.dark, dark, o.gray);
    if (!o.border.empty()) ink = contrast(border);
    RGB hl_light = o.gray ? gray(205) : RGB(237, 211, 130), hl_dark = o.gray
        ? gray(111) : RGB(185, 151, 66), mark = o.gray ? gray(55) : RGB(133,
        83, 21), halo = o.gray ? gray(248) : RGB(255, 245, 217);
    if (!o.light.empty()) hl_light = mix(light, hl_light);
    if (!o.dark.empty()) hl_dark = mix(dark, hl_dark);
    d.rect(0, 0, 800, 800, border);
    d.rect(margin - 2, margin - 2, 8 * cell + 4, 8 * cell + 4, ink);
    for (int sq = 0; sq < 64; ++sq) {
        Point c = center(sq, o.flip, margin, cell);
        bool pale = ((sq % 8 + sq / 8) % 2) != 0;
        bool selected = o.mark == "squares" && (sq == r.from || sq == r.to);
        double x = c.x - cell / 2, y = c.y - cell / 2;
        d.rect(x, y, cell, cell, selected ? (pale ? hl_light : hl_dark) : (pale
            ? light : dark));
        if (selected) {
            double q = 5;
            d.rect(x + q, y + q, cell - 2 * q, 3, mark);
            d.rect(x + q, y + cell - q - 3, cell - 2 * q, 3, mark);
            d.rect(x + q, y + q, 3, cell - 2 * q, mark);
            d.rect(x + cell - q - 3, y + q, 3, cell - 2 * q, mark);
        }
    }
    if (o.coords) for (int i = 0; i < 8; ++i) {
        double c = margin + (i + .5) * cell;
        label(d, static_cast<char>('a' + (o.flip ? 7 - i : i)), c,
            800 - margin / 2, 2.05, ink);
        label(d, static_cast<char>('1' + (o.flip ? i : 7 - i)), margin / 2, c,
            2.05, ink);
    }
    int rook_from = -1, rook_to = -1;
    if (moving && (moving->flags & (MOVE_CASTLE_KINGSIDE
        | MOVE_CASTLE_QUEENSIDE))) {
        const int rank = moving->from / 8 * 8;
        const bool kingside = (moving->flags & MOVE_CASTLE_KINGSIDE) != 0;
        rook_from = rank + (kingside ? 7 : 0);
        rook_to = rank + (kingside ? 5 : 3);
    }
    const double side = cell * .86;
    for (int sq = 0; sq < 64; ++sq) {
        int piece = r.pos.piece_at(sq);
        if (!piece || (moving && (sq == moving->from || sq == rook_from)))
            continue;
        Point c = center(sq, o.flip, margin, cell);
        PieceArtist a(d, c.x - side / 2, c.y - side / 2, side, piece > 0,
            o.gray);
        a.draw(std::abs(piece));
    }
    if (moving) {
        // Draw moving pieces over the stationary pieces. The real arrival
        // position handles captures, en passant and promotion.
        const int sources[] = { moving->from, rook_from };
        const int targets[] = { moving->to, rook_to };
        for (int i = 0; i < 2; ++i) {
            if (sources[i] < 0) continue;
            const int piece = r.pos.piece_at(sources[i]);
            Point a = center(sources[i], o.flip, margin, cell);
            Point b = center(targets[i], o.flip, margin, cell);
            Point c(a.x + (b.x - a.x) * progress, a.y + (b.y - a.y)
                * progress);
            PieceArtist artist(d, c.x - side / 2, c.y - side / 2, side,
                piece > 0, o.gray);
            artist.draw(std::abs(piece));
        }
    }
    if (r.from >= 0 && r.to >= 0 && r.from != r.to && (o.mark == "arrow"
        || o.mark == "line")) {
        Point a = center(r.from, o.flip, margin, cell), b = center(r.to,
            o.flip, margin, cell);
        double dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy
            * dy);
        dx /= len;
        dy /= len;
        // Finish just inside the destination square, leaving its piece legible.
        Point end(b.x - dx * cell * .32, b.y - dy * cell * .32);
        double w = cell * .085;
        if (o.mark == "arrow") {
            Point neck(end.x - dx * cell * .23, end.y - dy * cell * .23);
            d.line(a, neck, w + 4, halo);
            d.line(a, neck, w, mark);
            Poly p;
            p.push_back(end);
            p.push_back(Point(neck.x - dy * cell * .14, neck.y + dx * cell
                * .14));
            p.push_back(Point(neck.x + dy * cell * .14, neck.y - dx * cell
                * .14));
            d.outline(p, mark, halo, 2);
        }
        else {
            d.line(a, end, w + 4, halo);
            d.line(a, end, w, mark);
        }
    }
    if (o.turn) {
        const bool white = r.pos.side_to_move() == WHITE;
        const bool bottom = white != o.flip;
        const double radius = margin * .30, inset = 3;
        const double x = 800 - margin / 2;
        const double y = bottom ? 800 - margin - radius - inset : margin
            + radius + inset;
        // Keep the indicator wholly within the board's vertical extent,
        // just inside its upper or lower edge.
        d.circle(x, y, radius, white ? light : dark);
    }
    return d;
}

std::string color(RGB c) {
    std::ostringstream s;
    s << '#' << std::hex << std::setfill('0') << std::setw(2)
        << static_cast<int>(c.r) << std::setw(2) << static_cast<int>(c.g)
        << std::setw(2) << static_cast<int>(c.b);
    return s.str();
}

void svg(const Drawing& d, const Selected& r, const Options& o) {
    std::ofstream f(o.output.c_str(), std::ios::binary);
    if (!f) fail("cannot create SVG");
    f << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << o.size
        << "\" height=\"" << o.size
        << "\" viewBox=\"0 0 800 800\" role=\"img\">\n<title>Chess position</title><desc>FEN: " << r.pos.to_fen();
    if (r.from >= 0 && o.mark != "none")
        f << "; last move " << Position::square_to_string(r.from)
            << Position::square_to_string(r.to);
    if (o.turn)
        f << "; " << (r.pos.side_to_move() == WHITE ? "White" : "Black")
            << " to move";
    f << "</desc>\n" << std::fixed << std::setprecision(2);
    for (std::size_t i = 0; i < d.shapes.size(); ++i) {
        const Shape& s = d.shapes[i];
        f << "<polygon fill=\"" << color(s.color) << "\" points=\"";
        for (std::size_t j = 0; j < s.p.size(); ++j)
            f << s.p[j].x << ',' << s.p[j].y << ' ';
        f << "\"/>\n";
    }
    f << "</svg>\n";
    f.close();
    if (!f) fail("SVG write failed");
}

void write_svg(const Selected& r, const Options& o) {
    svg(render(r, o), r, o);
}

void render_pixels(const Selected& r, const Options& o,
                   std::vector<unsigned char>& image,
                   const Move* moving, double progress) {
    const Drawing d = render(r, o, moving, progress);
    const int aa = 2, N = o.size * aa, channels = o.gray ? 1 : 3;
    const double scale = N / 800.0;
    std::vector<unsigned char> pix(static_cast<std::size_t>(N) * N * channels,
        255);
    std::vector<double> xs;
    for (std::size_t k = 0; k < d.shapes.size(); ++k) {
        const Shape& shape = d.shapes[k];
        const Poly& p = shape.p;
        double ymin = p[0].y, ymax = ymin;
        for (std::size_t i = 1; i < p.size(); ++i) {
            ymin = std::min(ymin, p[i].y);
            ymax = std::max(ymax, p[i].y);
        }
        int begin = std::max(0, static_cast<int>(std::ceil(ymin * scale
            - .5))), end = std::min(N, static_cast<int>(std::ceil(ymax * scale
            - .5)));
        for (int y = begin; y < end; ++y) {
            double v = (y + .5) / scale;
            xs.clear();
            for (std::size_t i = 0; i < p.size(); ++i) {
                const Point& a = p[i];
                const Point& b = p[(i + 1) % p.size()];
                if ((a.y <= v && b.y > v) || (b.y <= v && a.y > v))
                    xs.push_back((a.x + (v - a.y) *(b.x - a.x) / (b.y - a.y))
                        * scale);
            }
            std::sort(xs.begin(), xs.end());
            for (std::size_t i = 0; i + 1 < xs.size(); i += 2) {
                int l = std::max(0, static_cast<int>(std::ceil(xs[i] - .5))),
                    u = std::min(N, static_cast<int>(std::ceil(xs[i + 1]
                    - .5)));
                for (int x = l; x < u; ++x) {
                    std::size_t z = (static_cast<std::size_t>(y) * N + x)
                        * channels;
                    pix[z] = shape.color.r;
                    if (channels == 3) {
                        pix[z + 1] = shape.color.g;
                        pix[z + 2] = shape.color.b;
                    }
                }
            }
        }
    }
    image.resize(static_cast<std::size_t>(o.size) * o.size * channels);
    for (int y = 0; y < o.size; ++y) for (int x =
        0; x < o.size; ++x) for (int c = 0; c < channels; ++c) {
        unsigned int sum = 0;
        for (int a = 0; a < aa; ++a)
            for (int b = 0; b < aa; ++b)
                sum += pix[(static_cast<std::size_t>(y * aa + a) * N +
                            x * aa + b) * channels + c];
        image[(static_cast<std::size_t>(y) * o.size + x) * channels + c] =
            static_cast<unsigned char>((sum + 2) / 4);
    }
}

void check_output(const Options& o) {
    struct stat dest, src;
    if (::stat(o.output.c_str(), &dest) == 0) {
        if (o.pgn_set && ::stat(o.pgn.c_str(), &src) == 0 &&
            src.st_dev == dest.st_dev && src.st_ino == dest.st_ino)
            fail("output must not be the input PGN");
        if (!o.force) fail("output exists; use --force to replace it");
        if (!S_ISREG(dest.st_mode)) fail("output must be a regular file");
    } else if (errno != ENOENT) fail("cannot inspect output path");
}
}
