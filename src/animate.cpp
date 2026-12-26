#include "graphics.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <webp/encode.h>
#include <webp/mux.h>

using namespace pgn_graphics;
namespace {

const char* VERSION = "0.2.0";
const int MAX_DELAY = 16777215; // WebP stores frame durations in 24 bits.

struct AnimationOptions : Options {
    std::string from, to;
    int delay, first_delay, last_delay, move_duration, fps, loop;
    AnimationOptions() : from("0"), delay(1000), first_delay(1000),
        last_delay(1000),
        move_duration(250), fps(25), loop(0) {}
};

void usage() {
    std::cout << "pgn-animate " << VERSION << "\n"
        "Turn a chess game into an animated picture.\n"
        "Usage: pgn-animate --pgn FILE [OPTIONS] -o FILE.webp\n"
        "       pgn-animate FILE [OPTIONS] -o FILE.webp\n"
        "  --game N            choose game N (default 1)\n"
        "  --from POSITION     start at this position (default: beginning)\n"
        "  --to POSITION       end at this position (default: end of game)\n"
        "                      0 = start; 15w/15b = after White/Black's move 15;\n"
        "                      30p = after 30 half-moves\n"
        "  --delay MS          pause after each move (default 1000)\n"
        "  --first-delay MS    pause at the first position (default 1000)\n"
        "  --last-delay MS     pause at the last position (default 1000)\n"
        "  --move-duration MS  time spent moving a piece (default 250; 0 = instant)\n"
        "  --fps N             target movement frame rate (default 25; max 60)\n"
        "  --loop N            number of plays (0 = forever, default; 1 = once)\n"
        "  --mark MODE         none (default), arrow, line or squares\n"
        "  --turn              show whose turn it is\n"
        "  --flip              show Black at the bottom\n"
        "  --no-coordinates    hide board coordinates\n"
        "  --size PIXELS       image width and height (128..2048; default 800)\n"
        "  --color             use colour (default)\n"
        "  --grayscale         use shades of gray\n"
        "  --dark COLOUR       dark squares\n"
        "  --light COLOUR      light squares\n"
        "  --border COLOUR     surrounding margin\n"
        "  --palette           list colour names\n"
        "  -o, --output FILE   save the animation as a WebP file\n"
        "  --force             replace an existing output file\n"
        "  -h, -?, --help      show help\n"
        "  --version           show version\n";
}

AnimationOptions options(int argc, char** argv) {
    AnimationOptions o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--grayscale") o.gray = true;
        else if (a == "--color") o.gray = false;
        else if (a == "--flip") o.flip = true;
        else if (a == "--turn") o.turn = true;
        else if (a == "--no-coordinates") o.coords = false;
        else if (a == "--force") o.force = true;
        else if (!a.empty() && a[0] != '-') {
            if (o.pgn_set) fail("choose one PGN file");
            o.pgn = a;
            o.pgn_set = true;
        } else {
            if (a != "--pgn" && a != "--game" && a != "--from" &&
                a != "--to" && a != "--delay" && a != "--first-delay" &&
                a != "--last-delay" && a != "--move-duration" &&
                a != "--fps" && a != "--loop" && a != "--size" &&
                a != "--mark" && a != "--dark" && a != "--light" &&
                a != "--border" && a != "-o" && a != "--output")
                fail("unknown option: " + a);
            if (i + 1 == argc) fail("missing value for " + a);
            const std::string v = argv[++i];
            if (v.empty()) fail("empty value for " + a);
            if (a == "--pgn") {
                if (o.pgn_set) fail("choose one PGN file");
                o.pgn = v;
                o.pgn_set = true;
            } else if (a == "--game") o.game = number(v, 1, INT_MAX);
            else if (a == "--from") o.from = v;
            else if (a == "--to") o.to = v;
            else if (a == "--delay") o.delay = number(v, 1, MAX_DELAY);
            else if (a == "--first-delay") o.first_delay = number(v, 1,
                MAX_DELAY);
            else if (a == "--last-delay") o.last_delay = number(v, 1,
                MAX_DELAY);
            else if (a == "--move-duration") o.move_duration = number(v, 0,
                60000);
            else if (a == "--fps") o.fps = number(v, 1, 60);
            else if (a == "--loop") o.loop = number(v, 0, 65535);
            else if (a == "--size") o.size = number(v, 128, 2048);
            else if (a == "--mark") o.mark = v;
            else if (a == "--dark") o.dark = v;
            else if (a == "--light") o.light = v;
            else if (a == "--border") o.border = v;
            else o.output = v;
        }
    }
    if (!o.pgn_set || o.pgn.empty()) fail("a PGN file is required");
    if (o.output.empty()) fail("--output is required");
    const std::size_t dot = o.output.rfind('.');
    if (dot == std::string::npos || lower(o.output.substr(dot)) != ".webp")
        fail("output extension must be .webp");
    if (o.mark != "none" && o.mark != "arrow" && o.mark != "line"
        && o.mark != "squares")
        fail("unknown mark mode: " + o.mark);
    return o;
}

void mux_check(WebPMuxError result) {
    if (result != WEBP_MUX_OK) fail("cannot assemble WebP animation");
}

class Buffer {
public:
    uint8_t* bytes;
    Buffer() : bytes(0) {}
    ~Buffer() {
        WebPFree(bytes);
    }
private:
    Buffer(const Buffer &);
    Buffer & operator = (const Buffer &);
};

class Animation {
    WebPMux* mux_;
    int size_;
    std::vector<unsigned char> previous_;
    bool single_;
public:
    Animation(int size, bool single) : mux_(WebPMuxNew()), size_(size),
        single_(single) {
        if (!mux_) fail("cannot create WebP animation");
    }
    ~Animation() {
        WebPMuxDelete(mux_);
    }
    void add(const Selected& pos, const AnimationOptions& o, int duration,
             const Move* moving = 0, double progress = 0) {
        std::vector<unsigned char> pixels;
        render_pixels(pos, o, pixels, moving, progress);
        if (o.gray) {
            // WebP lossless uses RGB; equal components preserve grayscale exactly.
            std::vector<unsigned char> rgb(pixels.size() * 3);
            for (std::size_t i = 0; i < pixels.size(); ++i)
                rgb[3 * i] = rgb[3 * i + 1] = rgb[3 * i + 2] = pixels[i];
            pixels.swap(rgb);
        }
        // The first frame covers the whole canvas. Subsequent lossless frames
        // replace only the changed rectangle, with even offsets as WebP requires.
        int left = 0, top = 0, right = size_ - 1, bottom = size_ - 1;
        if (!previous_.empty()) {
            left = top = size_;
            right = bottom = -1;
            for (int y = 0; y < size_; ++y) for (int x = 0; x < size_; ++x) {
                const std::size_t z = (static_cast<std::size_t>(y) * size_
                    + x) * 3;
                if (pixels[z] != previous_[z] || pixels[z + 1] != previous_[z
                    + 1] ||
                    pixels[z + 2] != previous_[z + 2]) {
                    left = std::min(left, x);
                    right = std::max(right, x);
                    top = std::min(top, y);
                    bottom = std::max(bottom, y);
                }
            }
            if (right < 0) left = top = right = bottom =
                0; // retain timing of identical frames
            left -= left % 2;
            top -= top % 2;
        }
        const int width = right - left + 1, height = bottom - top + 1;
        Buffer compressed;
        const std::size_t n = WebPEncodeLosslessRGB(
            &pixels[(static_cast<std::size_t>(top) * size_ + left) * 3],
            width, height, size_ * 3, &compressed.bytes);
        if (!n || !compressed.bytes) fail("WebP image encoding failed");
        WebPMuxFrameInfo frame = {};
        frame.bitstream.bytes = compressed.bytes;
        frame.bitstream.size = n;
        if (single_) mux_check(WebPMuxSetImage(mux_, &frame.bitstream, 1));
        else {
            frame.x_offset = left;
            frame.y_offset = top;
            frame.duration = duration;
            frame.id = WEBP_CHUNK_ANMF;
            frame.dispose_method = WEBP_MUX_DISPOSE_NONE;
            frame.blend_method = WEBP_MUX_NO_BLEND;
            mux_check(WebPMuxPushFrame(mux_, &frame, 1));
        }
        previous_.swap(pixels);
    }
    void save(const AnimationOptions& o) {
        if (!single_) {
            WebPMuxAnimParams params;
            params.bgcolor = 0xffffffffu;
            params.loop_count = o.loop;
            mux_check(WebPMuxSetAnimationParams(mux_, &params));
            mux_check(WebPMuxSetCanvasSize(mux_, size_, size_));
        }
        WebPData data = {};
        if (WebPMuxAssemble(mux_, &data) != WEBP_MUX_OK) {
            WebPDataClear(&data);
            fail("cannot assemble WebP animation");
        }
        // Do not open the output until the game and all frames have been processed.
        try {
            check_output(o);
            std::ofstream file(o.output.c_str(), std::ios::binary);
            if (!file) fail("cannot create WebP file");
            if (data.size > static_cast<std::size_t>(LONG_MAX))
                fail("WebP file too large");
            file.write(reinterpret_cast<const char*>(data.bytes),
                       static_cast<std::streamsize>(data.size));
            file.close();
            if (!file) fail("WebP write failed");
        } catch (...) {
            WebPDataClear(&data);
            throw;
        }
        WebPDataClear(&data);
    }
private:
    Animation(const Animation&);
    Animation& operator = (const Animation&);
};

Selected selected(const MoveNode& node) {
    Selected r;
    r.pos = node.position_after;
    if (node.has_move) {
        r.from = node.move.from;
        r.to = node.move.to;
    }
    return r;
}

int motion_frames(const Move& m, const AnimationOptions& o) {
    if (!o.move_duration) return 0;
    const int dx = m.to % 8 - m.from % 8, dy = m.to / 8 - m.from / 8;
    const double distance = std::sqrt(static_cast<double>(dx * dx + dy * dy));
    const int by_distance = std::max(1, static_cast<int>(std::ceil(2
        * distance)));
    const int by_time = (o.move_duration * o.fps + 999) / 1000;
    // At most ten intermediate frames plus the completed move.
    return std::min(10, std::min(by_distance, std::min(by_time,
        o.move_duration)));
}

void generate(const AnimationOptions& o) {
    check_output(o);
    const std::string record = read_record(o);
    PgnDocument doc;
    const PgnGame* game = parse_game(record, doc, 0);
    const int from = target_ply(o.from, game->initial_position);
    const int to = o.to.empty() ? INT_MAX : target_ply(o.to,
        game->initial_position);
    if (from > to) fail("start position is after end position");
    game = parse_game(record, doc, to);
    const MoveNode* node = game->root;
    for (int i = 0; i < from; ++i) {
        if (node->children.empty()) fail("start position is beyond the game");
        node = node->children[0];
    }
    // Validate the range before rendering.
    const MoveNode* end = node;
    int last = from;
    while (last < to && !end->children.empty()) {
        end = end->children[0];
        ++last;
    }
    if (!o.to.empty() && last != to) fail("end position is beyond the game");
    Animation animation(o.size, from == last);
    Selected start = selected(*node);
    animation.add(start, o, from == last ? o.last_delay : o.first_delay);
    for (int ply = from; ply < last; ++ply) {
        const MoveNode* next = node->children[0];
        const Move& move = next->move;
        const int frames = motion_frames(move, o);
        Selected before = selected(*node);
        // No previous-move marker while a piece is moving. The new marker and
        // turn indicator appear when the legal arrival position is shown.
        before.from = before.to = -1;
        for (int i = 0; i < frames; ++i) {
            const double t = static_cast<double>(i + 1) / (frames + 1);
            const double smooth = t * t *(3 - 2 * t);
            const int duration = (i + 1) * o.move_duration / frames - i
                * o.move_duration / frames;
            animation.add(before, o, duration, &move, smooth);
        }
        node = next;
        animation.add(selected(*node), o, ply + 1 == last ? o.last_delay
            : o.delay);
    }
    animation.save(o);
}
}

int main(int argc, char** argv) {
    try {
        if (argc == 1 || (argc == 2 && (std::string(argv[1]) == "-h" ||
            std::string(argv[1]) == "-?"
                || std::string(argv[1]) == "--help"))) {
            usage();
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--version") {
            std::cout << "pgn-animate " << VERSION << "\n";
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--palette") {
            print_palette();
            return 0;
        }
        generate(options(argc, argv));
        return 0;
    } catch (const std::exception & e) {
        std::cerr << "pgn-animate: " << e.what() << "\n";
        return 1;
    }
}
