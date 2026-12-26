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
#include <png.h>
#include <sys/stat.h>
using namespace pgn_graphics;
namespace {
const char* VERSION = "0.5.3";
void usage() {
    std::cout << "pgn-diagram " << VERSION << "\n"
      "Create a picture of a chess position.\n"
      "Usage: pgn-diagram --pgn FILE [OPTIONS] -o FILE.png|FILE.svg\n"
      "       pgn-diagram --fen 'POSITION' [OPTIONS] -o FILE.png|FILE.svg\n"
      "  --game N            choose game N (default 1)\n"
      "  --at POSITION       0 = start; 15w/15b = after White/Black's move 15;\n"
      "                      30p = after 30 half-moves\n"
      "  --mark MODE         none (default), arrow, line or squares\n"
      "  --last-move e2e4    give the previous move when using FEN\n"
      "  --grayscale         use shades of gray\n"
      "  --color             use colour (default)\n"
      "  --dark COLOUR       dark squares\n"
      "  --light COLOUR      light squares\n"
      "  --border COLOUR     surrounding margin\n"
      "  --palette           list colour names\n"
      "  --size PIXELS       width and height, 128..2048 (default 800)\n"
      "  --turn              show whose turn it is\n"
      "  --flip              show Black at the bottom\n"
      "  --no-coordinates    hide the letters and numbers\n"
      "  --print-fen         also display the position in FEN notation\n"
      "  --force             replace an existing output file\n"
      "  -h, -?, --help      show help\n"
      "  --version           show version\n";
}

Options options(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--grayscale") o.gray = true;
        else if (a == "--color") o.gray = false;
        else if (a == "--flip") o.flip = true;
        else if (a == "--turn") o.turn = true;
        else if (a == "--no-coordinates") o.coords = false;
        else if (a == "--force") o.force = true;
        else if (a == "--print-fen") o.showfen = true;
        else {
            if (a != "--pgn" && a != "--fen" && a != "--output" &&
                a != "-o" && a != "--at" && a != "--game" && a != "--size" &&
                a != "--mark" && a != "--last-move" && a != "--dark" &&
                a != "--light" && a != "--border")
                fail("unknown option: " + a);
            if (i + 1 == argc) fail("missing value for " + a);
            std::string v = argv[++i];
            if (a == "--pgn") {
                o.pgn = v;
                o.pgn_set = true;
            }
            else if (a == "--fen") {
                o.fen = v;
                o.fen_set = true;
            }
            else if (a == "--output" || a == "-o") o.output = v;
            else if (a == "--at") {
                o.at = v;
                o.at_set = true;
            }
            else if (a == "--game") {
                o.game = number(v, 1, INT_MAX);
                o.game_set = true;
            }
            else if (a == "--size") o.size = number(v, 128, 2048);
            else if (a == "--mark") o.mark = v;
            else if (a == "--last-move") o.last = v;
            else if (a == "--dark") {
                if (v.empty()) fail("empty colour");
                o.dark = v;
            }
            else if (a == "--light") {
                if (v.empty()) fail("empty colour");
                o.light = v;
            }
            else if (a == "--border") {
                if (v.empty()) fail("empty colour");
                o.border = v;
            }
            else fail("unknown option: " + a);
        }
    }
    if (o.fen_set == o.pgn_set) fail("choose exactly one of --pgn and --fen");
    if (o.output.empty()) fail("--output is required");
    if (o.fen_set && (o.game_set || (o.at_set && !zero_position(o.at))))
        fail("FEN input is already a position; --game and nonzero --at are PGN-only");
    if (o.pgn_set && !o.last.empty())
        fail("--last-move is FEN-only; PGN supplies its own move");
    if (o.mark != "none" && o.mark != "arrow" && o.mark != "line" && o.mark != "squares")
        fail("unknown mark mode: " + o.mark);
    return o;
}

std::string complete_fen(const std::string& fen) {
    std::istringstream input(fen);
    std::vector<std::string> fields;
    std::string word;
    while (input >> word) fields.push_back(word);
    if (fields.empty() || fields.size() > 6)
        fail("FEN must contain one to six fields");
    const char* defaults[] = { "", "w", "-", "-", "0", "1" };
    while (fields.size() < 6) fields.push_back(defaults[fields.size()]);
    std::string result = fields[0];
    for (std::size_t i = 1; i < fields.size(); ++i) result += " " + fields[i];
    return result;
}

Selected select(const Options& o) {
    Selected r;
    if (o.fen_set) {
        std::string error;
        if (!Position::from_fen(complete_fen(o.fen), r.pos, &error))
            fail("invalid FEN: " + error);
        if (!o.last.empty()) {
            if (o.last.size() != 4)
                fail("--last-move requires two squares, e.g. e2e4");
            r.from = Position::square_from_string(o.last.substr(0, 2));
            r.to = Position::square_from_string(o.last.substr(2, 2));
            if (r.from < 0 || r.to < 0 || r.from == r.to)
                fail("invalid --last-move squares");
        }
        if (o.mark != "none" && r.from < 0)
            fail("FEN does not specify the previous move; supply --last-move or --mark none");
        return r;
    }
    const std::string record = read_record(o);
    PgnDocument doc;
    const PgnGame* g = parse_game(record, doc, 0);
    const int ply = target_ply(o.at, g->initial_position);
    if (ply == 0) {
        r.pos = g->initial_position;
        return r;
    }
    g = parse_game(record, doc, ply);
    const MoveNode* node = g->root;
    for (int i = 0; i < ply; ++i) {
        if (node->children.empty())
            fail("requested position is beyond the available main line");
        node = node->children[0];
    }
    r.pos = node->position_after;
    r.from = node->move.from;
    r.to = node->move.to;
    return r;
}

void raster(const Selected& r, const Options& o) {
    std::vector<unsigned char> image;
    render_pixels(r, o, image);
    // libpng simplified API: no setjmp across C++ objects.
    png_image out = {};
    out.version = PNG_IMAGE_VERSION;
    out.width = static_cast<png_uint_32>(o.size);
    out.height = out.width;
    out.format = o.gray ? PNG_FORMAT_GRAY : PNG_FORMAT_RGB;
    if (!png_image_write_to_file(&out, o.output.c_str(), 0, &image[0], 0, 0)) {
        std::string error = out.message;
        png_image_free(&out);
        fail("PNG write failed: " + error);
    }
    png_image_free(&out);
}
}

int main(int argc, char** argv) {
    try {
        if (argc == 1 || (argc == 2 && (std::string(argv[1]) == "--help"
            || std::string(argv[1]) == "-h"
            || std::string(argv[1]) == "-?"))) {
            usage();
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--version") {
            std::cout << "pgn-diagram " << VERSION << "\n";
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--palette") {
            print_palette();
            return 0;
        }
        Options o = options(argc, argv);
        std::size_t dot = o.output.rfind('.');
        std::string ext = dot == std::string::npos ? ""
            : lower(o.output.substr(dot));
        if (ext != ".png" && ext != ".svg")
            fail("output extension must be .png or .svg");
        check_output(o);
        Selected r = select(o);
        if (ext == ".svg") write_svg(r, o);
        else raster(r, o);
        if (o.showfen) std::cout << r.pos.to_fen() << '\n';
        return 0;
    } catch (const std::exception & e) {
        std::cerr << "pgn-diagram: " << e.what() << '\n';
        return 1;
    }
}
