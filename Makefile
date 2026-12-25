# Electric Platen in C. "make" builds it for Linux, "make dos" for MS-DOS.
# "make compare" checks reading and saving Word files against the C++ version, "make check" editing and undo.
PARTS = memory document codepage word_read word_links word_write lines format edit menu box window main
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

# The program that measures memory and speed on DOS; see tests/memory_dos.c.
build/dos/MEASURE.EXE: tests/memory_dos.c $(filter-out %/main.o,$(DOS_PARTS:%=build/dos-parts/%.o))
	@mkdir -p build/dos
	$(DOS_CC) $(DOS_FLAGS) -Isrc -s $^ -o $@

# Random edits, undone and redone, then random keys on a made-up screen, with the memory checker.
CHECK_FILES = demos/HANDBOOK.DOC demos/NEWSLET.DOC $(wildcard var/samples/word55/NEWS.DOC \
    var/samples/word55/OCTOBER.DOC var/samples/CLAUDE.DOC)
check: $(foreach file,$(CHECK_FILES),checked-edit-$(notdir $(file)) checked-window-$(notdir $(file)))

build/check/%: tests/%_check.c $(wildcard src/*.c) $(HEADERS)
	@mkdir -p build/check
	$(CC) -std=c99 -D_XOPEN_SOURCE=700 $(WARNINGS) -g -O1 -fsanitize=address,undefined -Isrc $< \
	    $(patsubst %,src/%.c,$(filter-out main,$(PARTS))) $(if $(findstring edit,$@),src/screen_linux.c -lncursesw) -o $@

checked-edit-%: build/check/edit
	@build/check/edit $(filter %/$*,$(CHECK_FILES))

checked-window-%: build/check/window
	@build/check/window $(filter %/$*,$(CHECK_FILES))

compare:
	tests/compare.sh

clean:
	rm -rf build

.PHONY: dos compare check clean
