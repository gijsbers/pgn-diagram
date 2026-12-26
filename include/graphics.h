#ifndef PGN_GRAPHICS_COMMON_H
#define PGN_GRAPHICS_COMMON_H

#include "pgn_eco/pgn.h"
#include <string>
#include <vector>

namespace pgn_graphics {
using namespace gambitree;

struct Options {
    std::string pgn, fen, output, at, mark, last, dark, light, border;
    int game, size;
    bool gray, flip, coords, turn, force, showfen, game_set, at_set, fen_set,
        pgn_set;
    Options()
        : at("0p"), mark("none"), game(1), size(800), gray(false),
          flip(false), coords(true), turn(false), force(false), showfen(false),
          game_set(false), at_set(false), fen_set(false), pgn_set(false) {}
};
struct Selected {
    Position pos;
    int from, to;
    Selected() : from(-1), to(-1) {}
};

void fail(const std::string& message);
std::string lower(std::string text);
int number(const std::string& text, int min, int max);
bool zero_position(const std::string& text);
int target_ply(const std::string& selector, const Position& initial);
std::string read_record(const Options& options);
const PgnGame* parse_game(const std::string& record, PgnDocument& doc,
    int max_ply);
void print_palette();
void check_output(const Options& options);
void write_svg(const Selected& position, const Options& options);
// Intermediate frames are rendered from the position before the move.
void render_pixels(const Selected& position, const Options& options,
                   std::vector<unsigned char>& image,
                   const Move* moving = 0, double progress = 0);
}
#endif
