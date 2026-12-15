CXX ?= c++
CPPFLAGS += -Iinclude
CXXFLAGS ?= -O2
WARN = -std=c++98 -Wall -Wextra -Wpedantic
LDLIBS += -lpng
SOURCES = src/main.cpp src/chess.cpp src/pgn.cpp
HEADERS = $(wildcard include/pgn_eco/*.h)
INPUTS = Makefile $(SOURCES) $(HEADERS) src/colours.inc
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
MANDIR ?= $(PREFIX)/share/man
INSTALL ?= install
DESTDIR ?=

.PHONY: all test test-build clean install
all: pgn-diagram

pgn-diagram: $(INPUTS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARN) $(SOURCES) $(LDFLAGS) $(LDLIBS) \
	    -o $@

test: pgn-diagram
	python3 tests/test.py ./pgn-diagram

test-build:
	python3 tests/test_build.py

install: pgn-diagram
	$(INSTALL) -d "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(MANDIR)/man1"
	$(INSTALL) -m 755 pgn-diagram "$(DESTDIR)$(BINDIR)/pgn-diagram"
	$(INSTALL) -m 644 man/pgn-diagram.1 "$(DESTDIR)$(MANDIR)/man1/pgn-diagram.1"
clean:
	rm -f pgn-diagram .build-signature
