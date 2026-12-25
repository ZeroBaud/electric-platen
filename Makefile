# Electric Platen in C. "make" builds it for Linux, "make dos" for MS-DOS.
# "make compare" checks the Word reader against the C++ version.
PARTS = memory document codepage word_read lines viewer main
WARNINGS = -Wall -Wextra
HEADERS = $(wildcard src/*.h)
DOS_CC = i386-pc-msdosdjgpp-gcc
DOS_FLAGS = -std=gnu99 $(WARNINGS) -Os -march=i386
DOS_PARTS = $(PARTS) screen_dos

build/ep: $(PARTS:%=build/linux/%.o) build/linux/screen_linux.o
	$(CC) $^ -lncursesw -o $@

build/linux/%.o: src/%.c $(HEADERS)
	@mkdir -p build/linux
	$(CC) -std=c99 -D_XOPEN_SOURCE=700 $(WARNINGS) -O2 -g -c $< -o $@

dos: build/dos/EP.EXE

build/dos/EP.EXE: $(DOS_PARTS:%=build/dos-parts/%.o)
	@mkdir -p build/dos
	$(DOS_CC) -s $^ -o $@

build/dos-parts/%.o: src/%.c $(HEADERS)
	@mkdir -p build/dos-parts
	$(DOS_CC) $(DOS_FLAGS) -c $< -o $@

compare:
	tests/compare.sh

clean:
	rm -rf build

.PHONY: dos compare clean
