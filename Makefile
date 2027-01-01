# Electric Platen in C: Linux by default, real-mode 16-bit MS-DOS with Open Watcom.
# The finished programs go to build/bin/linux, build/bin/dos and build/bin/windows, each with what it needs; the rest is in build/parts.
PARTS = mouse dialog file_box drop_list file_commands utf8 memory scan store formats properties paragraph_extras sections codepage document word_open text_open word_save styles style_lookup style_sheet style_files style_commands style_forms style_boxes edit hidden_text hidden_view lines paper_lines screen_lines sheets layout_view print_pages page_list print_strokes picture_image letter_shapes page_image preview text_preview graphic_preview preview_options pdf_file pdf_command output_file text_pages code_pages print_command serial_box pages colors view_settings view_file color_math color_file color_box preferences word_count progress words suggest spelling spelling_command menu box form_fields printer settings font_lists format_box paragraph_boxes section_boxes ruler_tabs insert insert_boxes insert_commands picture_file entries lists list_boxes bars page_paint window window_mouse search search_commands go_to go_to_pages start_screen key_help manual_view main
HEADERS = $(wildcard src/*.h)
PRINTERS = $(wildcard printers/*.epf)
FONTS = $(wildcard fonts/*)
LINUX_OBJECTS = $(PARTS:%=build/parts/linux/%.o) build/parts/linux/screen_linux.o build/parts/linux/folder_linux.o build/parts/linux/graphic_linux.o build/parts/linux/port_none.o build/parts/linux/queue_linux.o build/parts/linux/queue_print.o
READY_OBJECTS = $(patsubst %,build/parts/linux/%.o,memory codepage folder_linux)
DOS_OBJECTS = $(PARTS:%=build/parts/dos/%.obj) build/parts/dos/screen_dos.obj build/parts/dos/folder_dos.obj build/parts/dos/graphic_dos.obj build/parts/dos/port_dos.obj build/parts/dos/dos16.obj
WATCOM ?= /opt/watcom
export WATCOM
WCC = $(WATCOM)/binl64/wcc
WLINK = $(WATCOM)/binl64/wlink
# C99 plus Watcom extensions; large model, instructions of a 386, size optimization,
# no stack checks, warning level 3. DOS runs without an extender.
DOS_FLAGS = -q -za99 -ze -ml -3 -os -s -w3
# On DOS these groups share one place in memory; the program loads each from EP.EXE when something in it is called.
# A private function whose address is given away must only be called while its group is loaded: by a part that always
# stays in memory (such as box, dialog, drop_list and folder_dos), or by the same group.
LOADED_1 = file_box
LOADED_2 = word_open text_open
LOADED_3 = word_save
LOADED_4 = style_sheet
LOADED_5 = style_files
LOADED_6 = style_commands style_boxes
LOADED_7 = style_forms
LOADED_8 = format_box paragraph_boxes section_boxes
LOADED_9 = insert insert_boxes insert_commands picture_file
LOADED_10 = entries lists list_boxes
LOADED_11 = start_screen key_help manual_view
LOADED_12 = window_mouse ruler_tabs
LOADED_13 = search search_commands
LOADED_14 = settings view_file color_math color_file color_box preferences preview_options
# There is no group 15: sheets, which works out the pages, always stays in memory. It shared its place with what draws them in Print
# Preview, and for every page each had to be loaded again from the disk.
LOADED_16 = pdf_file pdf_command
LOADED_17 = text_preview
LOADED_18 = graphic_preview page_image letter_shapes graphic_dos
LOADED_19 = go_to
LOADED_20 = hidden_text hidden_view
# Spelling calls resident edit/dialog/lines and the drawing groups in the second place. Its callbacks stay with its engine.
LOADED_21 = words suggest spelling spelling_command
# A second place, for what works together with some of the groups above: for every row of a page they call each other.
BESIDE_1 = layout_view screen_lines
BESIDE_2 = paper_lines print_pages preview text_pages code_pages output_file
BESIDE_3 = picture_image
BESIDE_4 = form_fields
# Go To and its stop callback must stay beside sheets while it counts, without swapping overlays for every row.
BESIDE_5 = go_to_pages
# Word Count is asked by sheets.c, while that counts pages, whether to stop: beside it, neither has to be loaded again.
BESIDE_6 = word_count
# These run before main.c has seen whether the PC has a 386, and must work on an 8088 to say so.
ANY_PC = main dos16
LOADED_GROUPS = LOADED_1 LOADED_2 LOADED_3 LOADED_4 LOADED_5 LOADED_6 LOADED_7 LOADED_8 LOADED_9 LOADED_10 LOADED_11 LOADED_12 LOADED_13 LOADED_14 LOADED_16 LOADED_17 LOADED_18 LOADED_19 LOADED_20 LOADED_21
BESIDE_GROUPS = BESIDE_1 BESIDE_2 BESIDE_3 BESIDE_4 BESIDE_5 BESIDE_6
$(ANY_PC:%=build/parts/dos/%.obj): DOS_FLAGS += -0
# Constants in these overlays belong to their loaded code segment, never DGROUP.
$(LOADED_14:%=build/parts/dos/%.obj): DOS_FLAGS += -zc
# Not spelling_command: it gives names to settings.c, which is loaded into the same place, and texts to boxes that draw the window behind them.
build/parts/dos/words.obj build/parts/dos/suggest.obj build/parts/dos/spelling.obj: DOS_FLAGS += -zc
$(BESIDE_6:%=build/parts/dos/%.obj): DOS_FLAGS += -zc
# Only their own groups see the constants of these.
build/parts/dos/text_pages.obj build/parts/dos/code_pages.obj build/parts/dos/manual_view.obj: DOS_FLAGS += -zc
# These always stay in memory, and so do their constants, but they needn't be in DGROUP. The Print box is one of them, because its
# texts must outlast the drawing of the document behind it.
build/parts/dos/menu.obj build/parts/dos/progress.obj build/parts/dos/print_command.obj build/parts/dos/serial_box.obj: DOS_FLAGS += -zc
LOADED = $(foreach group,$(LOADED_GROUPS) $(BESIDE_GROUPS),$($(group):%=build/parts/dos/%.obj))
SHARED_PLACE = begin $(foreach group,$(1),section $(foreach part,$($(group)),file build/parts/dos/$(part).obj)) end
# The linker's list of object files: first those that stay, then the groups.
DOS_FILES = $(foreach object,$(filter-out $(LOADED),$(1)),file $(object)) $(call SHARED_PLACE,$(LOADED_GROUPS)) $(call SHARED_PLACE,$(BESIDE_GROUPS))
# Code only for the other system is never reached there.
build/parts/dos/file_box.obj build/parts/dos/print_command.obj: DOS_FLAGS += -wcd=201
CFLAGS ?= -O2 -g
LINUX_FLAGS = -std=c99 -D_XOPEN_SOURCE=700 -Wall -Wextra
WINDOWS_CC ?= x86_64-w64-mingw32-gcc
WINDOWS_RC ?= x86_64-w64-mingw32-windres
WINDOWS_STRIP ?= x86_64-w64-mingw32-strip
WINDOWS_OBJECTS = $(PARTS:%=build/parts/windows/%.o) $(patsubst %,build/parts/windows/%.o,files_windows clipboard screen_windows folder_windows graphic_windows line_shapes port_none queue_windows queue_print)
# This compiler warns of names that strncpy() cuts on purpose.
WINDOWS_FLAGS = -std=c99 -Wall -Wextra -Wno-stringop-truncation

all: build/bin/linux/ep build/bin/linux/ep.hlp $(PRINTERS:%=build/bin/linux/%) $(FONTS:%=build/bin/linux/%) build/bin/linux/words/american.lex build/bin/linux/words/LICENSE.txt

build/bin/linux/ep: $(LINUX_OBJECTS)
	@mkdir -p $(@D)
	$(CC) $(LDFLAGS) $^ -lncursesw $(LDLIBS) -o $@

build/parts/linux/%.o: src/%.c $(HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(LINUX_FLAGS) $(CFLAGS) -c $< -o $@

dos: build/bin/dos/EP.EXE build/bin/dos/ep.hlp $(PRINTERS:%=build/bin/dos/%) $(PRINTERS:%.epf=build/bin/dos/%.epw) $(FONTS:%=build/bin/dos/%) build/bin/dos/words/american.lex build/bin/dos/words/LICENSE.txt

# The manual for Help > Manual, with its lines already broken: a slow PC then only shows them.
build/bin/%/ep.hlp: docs/manual.md build/parts/linux/make_help
	@mkdir -p $(@D)
	build/parts/linux/make_help $< $@

build/parts/linux/make_help: tools/make_help.c src/manual_view.h
	@mkdir -p $(@D)
	$(CC) $(LINUX_FLAGS) $(CFLAGS) $< -o $@

# The same packed American list for all three systems; built by a host tool like make_help.
build/parts/linux/make_words: tools/make_words.c src/words.h
	@mkdir -p $(@D)
	$(CC) $(LINUX_FLAGS) $(CFLAGS) $< -o $@

build/parts/linux/american.lex: words/american.txt words/american-common.txt build/parts/linux/make_words
	build/parts/linux/make_words $< "American English" $@ words/american-common.txt

build/bin/%/words/american.lex: build/parts/linux/american.lex
	@mkdir -p $(@D)
	cp $< $@

build/bin/%/words/LICENSE.txt: words/LICENSE.txt
	@mkdir -p $(@D)
	cp $< $@

# The program looks for them beside itself.
build/bin/linux/printers/%: printers/%
	@mkdir -p $(@D)
	cp $< $@

build/bin/dos/printers/%: printers/%
	@mkdir -p $(@D)
	cp $< $@

# Ready-made descriptions: a slow 386 starts a second sooner with them than with those in text.
build/bin/dos/printers/%.epw: build/bin/dos/printers/%.epf build/parts/linux/ready_printer
	build/parts/linux/ready_printer $<

build/parts/linux/ready_printer: tools/ready_printer.c src/printer.c $(HEADERS) $(READY_OBJECTS)
	$(CC) $(CPPFLAGS) $(LINUX_FLAGS) $(CFLAGS) $< $(READY_OBJECTS) -o $@

build/bin/linux/fonts/%: fonts/%
	@mkdir -p $(@D)
	cp $< $@

build/bin/dos/fonts/%: fonts/%
	@mkdir -p $(@D)
	cp $< $@

build/parts/dos/%.obj: src/%.c $(HEADERS)
	@mkdir -p $(@D)
	INCLUDE=$(WATCOM)/h $(WCC) $(DOS_FLAGS) -fo=$@ $<

# MinGW-w64, for 64-bit Windows. Everything but Windows itself is linked into the program.
windows: build/bin/windows/EP.EXE build/bin/windows/ep.hlp $(PRINTERS:%=build/bin/windows/%) $(FONTS:%=build/bin/windows/%) build/bin/windows/words/american.lex build/bin/windows/words/LICENSE.txt

build/bin/windows/EP.EXE: $(WINDOWS_OBJECTS) build/parts/windows/icon.o
	@mkdir -p $(@D)
	$(WINDOWS_CC) -static -mwindows $^ -o $@ -lgdi32 -lwinspool

build/parts/windows/%.o: src/%.c $(HEADERS)
	@mkdir -p $(@D)
	$(WINDOWS_CC) $(WINDOWS_FLAGS) $(CFLAGS) -c $< -o $@

build/parts/windows/ep.ico: tools/make_icon.py
	@mkdir -p $(@D)
	python3 $< $@

build/parts/windows/icon.o: src/windows.rc build/parts/windows/ep.ico
	$(WINDOWS_RC) -I build/parts/windows $< -o $@

# The zip file for others, in build/packages. Its program goes without the names that only a debugger needs.
windows-package: windows
	@mkdir -p build/parts/windows/package
	$(WINDOWS_STRIP) build/bin/windows/EP.EXE -o build/parts/windows/package/EP.EXE
	python3 tools/pack_windows.py build/parts/windows/package build/packages

build/bin/windows/printers/%: printers/%
	@mkdir -p $(@D)
	cp $< $@

build/bin/windows/fonts/%: fonts/%
	@mkdir -p $(@D)
	cp $< $@

# DOS calls this file while its own stack is in use: don't take the stack for the program's (-zu), and save every segment (-r).
build/parts/dos/dos16.obj: DOS_FLAGS += -zu -r

build/bin/dos/EP.EXE: $(DOS_OBJECTS)
	@mkdir -p $(@D)
	PATH=$$PATH:$(WATCOM)/binl64 $(WLINK) option quiet option stack=16k option map=build/parts/dos/EP.map system dos name $@ $(call DOS_FILES,$^)

measure: build/bin/dos/MEASURE.EXE

build/parts/dos/measure_dos.obj: tests/measure_dos.c $(HEADERS)
	@mkdir -p $(@D)
	INCLUDE=$(WATCOM)/h $(WCC) $(DOS_FLAGS) -Isrc -fo=$@ $<

build/bin/dos/MEASURE.EXE: $(filter-out build/parts/dos/main.obj,$(DOS_OBJECTS)) build/parts/dos/measure_dos.obj
	@mkdir -p $(@D)
	PATH=$$PATH:$(WATCOM)/binl64 $(WLINK) option quiet option stack=16k option map=build/parts/dos/MEASURE.map system dos name $@ $(call DOS_FILES,$^)

check:
	tests/check.sh

# The same checks with the Windows version, in Wine.
check-windows:
	tests/check.sh --windows

clean:
	rm -rf build

.PHONY: all dos windows measure check check-windows clean

# The screen's copy of the same code.
build/parts/linux/screen_lines.o build/parts/dos/screen_lines.obj build/parts/windows/screen_lines.o: src/paper_lines.c
