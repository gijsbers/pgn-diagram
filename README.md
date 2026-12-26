# pgn-diagram 0.5.3

Generate a chess-position diagram from a game in a PGN file or a full or shortened FEN. A standalone C++98 command-line utility, designed to reuse the existing pgn-eco / Gambitree chess and PGN code rather than reinvent legal-move resolution.

## Animate a game

The companion program **pgn-animate 0.2.0** turns a whole game or a
selected fragment into an animated WebP picture.

```sh
make pgn-animate
./pgn-animate examples/najdorf.pgn --from 2w --to 6b --turn -o opening.webp
```

See [pgn-animate.md](pgn-animate.md) for examples, settings and installation.
Use [webp-play](https://gijsbers.github.io/webp-play/) for manual playback on X11.
Building or installing pgn-diagram alone still requires no WebP library.

## Build

On Debian/Ubuntu, install the build prerequisites if needed:

```sh
sudo apt install g++ make libpng-dev
make
```

The runtime renderer is C++98 with libpng 1.6 (simplified API); no engine, external font, browser, Python runtime, or external image-conversion executable is required. Python 3 is used only for the regression tests:

```sh
make test
make test-build  # isolated rebuild and staged-install regression tests
```

### Install

```sh
sudo make install
pgn-diagram --version
man pgn-diagram
```

The executable is installed in `/usr/local/bin` and the manual in `/usr/local/share/man/man1` by default. Override `PREFIX`, `BINDIR` or `MANDIR` as needed, or stage files using `DESTDIR`:

```sh
make install PREFIX="$HOME/.local"
make install DESTDIR=/tmp/pgn-diagram-package
```

`make` uses ordinary dependency timestamps. An unchanged build is reused. If you extract a newer source archive over an existing build, or change compiler or linker settings, use `make -B` to force a rebuild (or `make clean` followed by `make`). Archive timestamps and command-line flag changes do not necessarily trigger an automatic rebuild. The turn indicator option is now `--turn` (formerly `--side-to-move`).

GCC and Clang builds were tested on Linux. Other systems have not been tested. The diagram artwork is generated from geometric shapes, with smooth rounded vector coordinates, so it remains independent of installed fonts.

## PGN input

```sh
./pgn-diagram --pgn games.pgn --game 1 --at 15w --output position.png
./pgn-diagram --pgn games.pgn --game 12 --at 30p --mark arrow -o position.svg
./pgn-diagram --pgn games.pgn --game 12 --at 15b --mark squares --grayscale -o print.png
```

`--game` is a one-based record index (default 1). The file is read one record at a time; the complete database is not loaded into memory. Each record is subject to a 64 MiB limit. Top-level result markers separate games, including games without tags. For records without a termination marker, the next tag section can also delimit a game. The tool reads the main line, not recursive annotation variations. Comments, numeric NAGs, and ordinary annotations are handled by the inherited parser. It is not a general-purpose PGN validator or editor.

`--at` identifies the position **after** the specified move:

| Selector | Meaning |
|---|---|
| `0`, `0p`, `0w` or `0b` | The game's initial position, before any move (default) |
| `1p` | After the first played half-move |
| `2p` | After the second played half-move |
| `15w` | After White's move 15 |
| `15b` | After Black's move 15 |
| `29p` | After the 29th played half-move |

For an ordinary start, `15w` = `29p` and `15b` = `30p`. For a PGN with `[SetUp "1"]` and a FEN, `p` is relative to that initial position, while `w` and `b` use the fullmove number and side-to-move in the FEN. Thus, in a game starting with Black to move at move 22, `22b` = `1p`, and `23w` = `2p`. Move-number tokens in the PGN are not the authority for position selection; the reconstructed position is.

The program follows the moves of the game to reach the requested position,
including castling, captures and promotion. Illegal or ambiguous moves before
the selected position are rejected. A request past the end of the game is an
error. There is no last move to mark at the starting position.

## FEN input

```sh
./pgn-diagram --fen '4k3/8/2P5/8/8/8/8/4K3 b - - 0 22' -o fen.svg
./pgn-diagram --fen '4k3/8/2P5/8/8/8/8/4K3 b - - 0 22' \
  --last-move d5c6 --mark arrow -o fen.png
```

Direct `--fen` input accepts **one to six fields**, in standard order. Omit only trailing fields; the missing values default to `w - - 0 1` (White to move, no castling rights, no en passant target, halfmove clock 0, fullmove 1). No castling rights are inferred. Explicit values are validated as before. PGN FEN tags still require all six fields.

```sh
./pgn-diagram --fen '4k3/8/8/8/8/8/8/4K3' -o kings.svg
./pgn-diagram --fen '4k3/8/8/8/8/8/8/4K3 b - -' -o kings.png
```

FEN does not in general record the previous move. Supply `--last-move FROMTO` (two square names such as `d5c6`) if a marker is wanted. This is a user-supplied visual hint, not a reconstruction or certification of the previous move. Nonzero `--at` and `--game` are PGN-only. The completed FEN is parsed using the inherited FEN parser; this is not a retrograde legality validator.

## Options

- `--output FILE` / `-o FILE`: output `.png` or `.svg`, selected by extension.
- `--mark none|arrow|line|squares`: no annotation (default), directional arrow, line or two accented squares. For castling, the king's source and destination are shown. For en passant, the moving pawn's source and destination are shown.
- `--grayscale`: only gray tones; native single-channel grayscale PNG or achromatic SVG.
- `--color`: colour palette (default).
- `--dark COLOUR`, `--light COLOUR`, `--border COLOUR`: independent square and outer-margin colours. Accept opaque CSS colour names (case-insensitive) and hexadecimal `#RGB` / `#RRGGBB` (optional leading `#`). Quote hex values in the shell. Coordinate ink automatically switches to black or white for maximum contrast against a custom margin. Marked squares blend custom square colours with the corresponding accent. In grayscale mode all custom colours are converted using sRGB relative luminance, regardless of option order.
- `--palette`: list all 148 accepted opaque CSS colour names with their hexadecimal sRGB values, one per line; no input or output file is required. Names are case-insensitive. Hexadecimal colours are also accepted independently of this list.
- `--size N`: square image dimensions, 128–2048 pixels (default 800). SVG retains scalable geometry; PNG uses 2× supersampling for antialiasing.
- `--turn`: draw a small circle in the right margin for the side to move. With White at the bottom, the light-square colour marks White at bottom right and the dark-square colour marks Black at top right. With `--flip`, the vertical positions swap to follow the players' sides. The circle is entirely within the vertical extent of the playing area, just inside its upper or lower edge. It has no separate outline; custom colours and grayscale are respected. Choose a border colour different from both square colours to keep the indicator visible. Disabled by default. Works independently of the last-move marker and coordinate labels; a wider margin is retained if needed. The turn is taken from the reconstructed position or FEN (White if the active-colour field is omitted).
- `--flip`: Black at the bottom, with coordinates and markings transformed accordingly.
- `--no-coordinates`: suppress rank/file labels.
- `--print-fen`: also write the reconstructed position's FEN to standard output.
- `--force`: allow replacement of an existing output file. The input PGN cannot be used as the output file, including an existing hard-link alias. Use a separate output path. Output writing is not a transactional/concurrent file-publication API.
- `-h`, `-?`, `--help` and `--version`: usage and program version. Quote `-?` if your shell expands wildcards.

The input is opened read-only. Errors are written to stderr with nonzero exit status. The output is not opened until a requested position has been obtained.

## Examples

To discover supported colour names, run `pgn-diagram --palette` (or `./pgn-diagram --palette` before installation).

The `examples/` folder contains an example game fragment and generated diagrams:

```sh
./pgn-diagram --pgn examples/najdorf.pgn --at 6b --mark arrow --turn -o my-najdorf.png
./pgn-diagram --pgn examples/najdorf.pgn --at 12p --mark squares --grayscale -o my-print.png
```

## Implementation and provenance

`src/chess.cpp`, `src/pgn.cpp`, and `include/pgn_eco/*.h` are copied **unchanged** from the user-supplied pgn-eco final review archive dated 30 November 2026:

`pgn-eco-1.0.0-final-review-20261130.zip`

SHA-256: `debfd049d7d3d00847cc5acfb5ee4736fa980b02b3f9957037c9755d67905956`

The two command-line interfaces are in `src/main.cpp` and `src/animate.cpp`. The streaming game splitter and artwork/rendering code are shared in `src/graphics.cpp`. There is no ECO classification logic in the new CLI, and no dependency on an opening book. The imported PGN module still contains unused opening-search routines. The pgn-eco repository itself was not modified. The supplied archive does not contain a separate LICENSE file; confirm the applicable upstream license and notices before distributing this derivative publicly. No third-party font or piece-image assets are bundled. The opaque CSS colour table embeds standard sRGB values.

## Manual page and project website

```sh
man ./man/pgn-diagram.1
```

The `docs/` directory contains a self-contained English GitHub Pages website. Open `docs/index.html` locally or configure the repository to deploy Pages from `/docs`. See `docs/DEPLOYMENT.md`. The documentation website is not a browser-based diagram generator.

## Validation

See `VALIDATION.md` for historical pgn-diagram tests and `ANIMATION-VALIDATION.md` for this combined source revision.
