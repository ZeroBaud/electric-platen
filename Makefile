# Electric Platen in C: Linux by default, real-mode 16-bit MS-DOS with Open Watcom.
PARTS = mouse dialog file_box drop_list file_commands utf8 memory scan store formats properties paragraph_extras sections codepage document word_open text_open word_save styles style_lookup style_sheet style_files style_commands style_forms style_boxes edit hidden_text hidden_view lines paper_lines screen_lines sheets layout_view print_pages page_list print_strokes picture_image letter_shapes page_image preview text_preview graphic_preview preview_options pdf_file pdf_command pages colors view_settings view_file color_math color_file color_box preferences word_count menu box form_fields printer settings font_lists format_box paragraph_boxes section_boxes ruler_tabs insert insert_boxes insert_commands picture_file entries lists list_boxes bars page_paint window window_mouse search search_commands go_to go_to_pages start_screen key_help main
HEADERS = $(wildcard src/*.h)
PRINTERS = $(wildcard printers/*.epf)
FONTS = $(wildcard fonts/*)
LINUX_OBJECTS = $(PARTS:%=build/linux/%.o) build/linux/screen_linux.o build/linux/folder_linux.o build/linux/graphic_linux.o
DOS_OBJECTS = $(PARTS:%=build/dos-parts/%.obj) build/dos-parts/screen_dos.obj build/dos-parts/folder_dos.obj build/dos-parts/graphic_dos.obj build/dos-parts/dos16.obj
WATCOM ?= /opt/watcom
export WATCOM
WCC = $(WATCOM)/binl64/wcc
WLINK = $(WATCOM)/binl64/wlink
# C99 plus Watcom extensions; large model, instructions of an 8088, size optimization,
# no stack checks, warning level 3. DOS runs without an extender.
DOS_FLAGS = -q -za99 -ze -ml -0 -os -s -w3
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
LOADED_11 = start_screen key_help
LOADED_12 = window_mouse ruler_tabs
LOADED_13 = search search_commands
LOADED_14 = settings view_file color_math color_file color_box preferences preview_options
LOADED_15 = sheets
LOADED_16 = pdf_file pdf_command
LOADED_17 = text_preview
LOADED_18 = graphic_preview page_image letter_shapes graphic_dos
LOADED_19 = go_to
LOADED_20 = hidden_text hidden_view
# A second place, for what works together with some of the groups above: for every row of a page they call each other.
BESIDE_1 = layout_view screen_lines
BESIDE_2 = paper_lines print_pages preview
BESIDE_3 = picture_image
BESIDE_4 = form_fields
# Go To and its stop callback must stay beside sheets while it counts, without swapping overlays for every row.
BESIDE_5 = go_to_pages
# Word Count is asked by sheets.c, while that counts pages, whether to stop: beside it, neither has to be loaded again.
BESIDE_6 = word_count
# These draw the real pages of Print Preview, which only a 386 or newer shows: graphic_open() sees to that.
ONLY_386 = page_image letter_shapes
LOADED_GROUPS = LOADED_1 LOADED_2 LOADED_3 LOADED_4 LOADED_5 LOADED_6 LOADED_7 LOADED_8 LOADED_9 LOADED_10 LOADED_11 LOADED_12 LOADED_13 LOADED_14 LOADED_15 LOADED_16 LOADED_17 LOADED_18 LOADED_19 LOADED_20
BESIDE_GROUPS = BESIDE_1 BESIDE_2 BESIDE_3 BESIDE_4 BESIDE_5 BESIDE_6
$(ONLY_386:%=build/dos-parts/%.obj): DOS_FLAGS += -3
# Constants in these overlays belong to their loaded code segment, never DGROUP.
$(LOADED_14:%=build/dos-parts/%.obj): DOS_FLAGS += -zc
$(BESIDE_6:%=build/dos-parts/%.obj): DOS_FLAGS += -zc
LOADED = $(foreach group,$(LOADED_GROUPS) $(BESIDE_GROUPS),$($(group):%=build/dos-parts/%.obj))
SHARED_PLACE = begin $(foreach group,$(1),section $(foreach part,$($(group)),file build/dos-parts/$(part).obj)) end
# The linker's list of object files: first those that stay, then the groups.
DOS_FILES = $(foreach object,$(filter-out $(LOADED),$(1)),file $(object)) $(call SHARED_PLACE,$(LOADED_GROUPS)) $(call SHARED_PLACE,$(BESIDE_GROUPS))
# Code only for the other system is never reached there.
build/dos-parts/file_box.obj: DOS_FLAGS += -wcd=201
CFLAGS ?= -O2 -g
LINUX_FLAGS = -std=c99 -D_XOPEN_SOURCE=700 -Wall -Wextra

all: build/ep $(PRINTERS:%=build/%) $(FONTS:%=build/%)

build/ep: $(LINUX_OBJECTS)
	$(CC) $(LDFLAGS) $^ -lncursesw $(LDLIBS) -o $@

build/linux/%.o: src/%.c $(HEADERS) src/color_schemes.inc
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(LINUX_FLAGS) $(CFLAGS) -c $< -o $@

dos: build/dos/EP.EXE $(PRINTERS:%=build/dos/%) $(FONTS:%=build/dos/%)

# The program looks for them beside itself.
build/printers/%: printers/%
	@mkdir -p $(@D)
	cp $< $@

build/dos/printers/%: printers/%
	@mkdir -p $(@D)
	cp $< $@

build/fonts/%: fonts/%
	@mkdir -p $(@D)
	cp $< $@

build/dos/fonts/%: fonts/%
	@mkdir -p $(@D)
	cp $< $@

build/dos-parts/%.obj: src/%.c $(HEADERS) src/color_schemes.inc
	@mkdir -p $(@D)
	INCLUDE=$(WATCOM)/h $(WCC) $(DOS_FLAGS) -fo=$@ $<

# DOS calls this file while its own stack is in use: don't take the stack for the program's (-zu), and save every segment (-r).
build/dos-parts/dos16.obj: DOS_FLAGS += -zu -r

build/dos/EP.EXE: $(DOS_OBJECTS)
	@mkdir -p $(@D)
	PATH=$$PATH:$(WATCOM)/binl64 $(WLINK) option quiet option stack=16k option map=build/dos/EP.map system dos name $@ $(call DOS_FILES,$^)

measure: build/dos/MEASURE.EXE

build/dos-parts/measure_dos.obj: tests/measure_dos.c $(HEADERS)
	@mkdir -p $(@D)
	INCLUDE=$(WATCOM)/h $(WCC) $(DOS_FLAGS) -Isrc -fo=$@ $<

build/dos/MEASURE.EXE: $(filter-out build/dos-parts/main.obj,$(DOS_OBJECTS)) build/dos-parts/measure_dos.obj
	@mkdir -p $(@D)
	PATH=$$PATH:$(WATCOM)/binl64 $(WLINK) option quiet option stack=16k option map=build/dos/MEASURE.map system dos name $@ $(call DOS_FILES,$^)

check:
	tests/check.sh

clean:
	rm -rf build

.PHONY: all dos measure check clean

# The screen's copy of the same code.
build/linux/screen_lines.o build/dos-parts/screen_lines.obj: src/paper_lines.c
