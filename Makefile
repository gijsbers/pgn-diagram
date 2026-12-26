CXXFLAGS ?= -O2
CPPFLAGS += -Iinclude
WARN = -std=c++98 -Wall -Wextra -Wpedantic
COMMON = src/graphics.cpp src/chess.cpp src/pgn.cpp
INPUTS = Makefile $(COMMON) include/graphics.h $(wildcard include/pgn_eco/*.h) src/colours.inc
PNG_LIBS ?= -lpng
WEBP_LIBS ?= -lwebpmux -lwebp
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
MANDIR ?= $(PREFIX)/share/man
INSTALL ?= install

.PHONY: all both test test-animate test-build clean install install-animate install-both
all: pgn-diagram
both: pgn-diagram pgn-animate

pgn-diagram: src/main.cpp $(INPUTS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARN) src/main.cpp $(COMMON) $(LDFLAGS) $(LDLIBS) $(PNG_LIBS) -o $@

pgn-animate: src/animate.cpp $(INPUTS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARN) src/animate.cpp $(COMMON) $(LDFLAGS) $(LDLIBS) $(WEBP_LIBS) -o $@

test: pgn-diagram
	python3 tests/test.py ./pgn-diagram

test-animate: pgn-animate pgn-diagram
	python3 tests/test_animate.py ./pgn-animate ./pgn-diagram

test-build:
	+python3 tests/test_build.py

install: pgn-diagram
	$(INSTALL) -d "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(MANDIR)/man1"
	$(INSTALL) -m 755 pgn-diagram "$(DESTDIR)$(BINDIR)/pgn-diagram"
	$(INSTALL) -m 644 man/pgn-diagram.1 "$(DESTDIR)$(MANDIR)/man1/pgn-diagram.1"

install-animate: pgn-animate
	$(INSTALL) -d "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(MANDIR)/man1"
	$(INSTALL) -m 755 pgn-animate "$(DESTDIR)$(BINDIR)/pgn-animate"
	$(INSTALL) -m 644 man/pgn-animate.1 "$(DESTDIR)$(MANDIR)/man1/pgn-animate.1"

install-both: install install-animate

clean:
	rm -f pgn-diagram pgn-animate .build-signature
