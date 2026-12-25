cmake_minimum_required(VERSION 3.20)
# The one place the version is set (the maintainer chooses it).
project(electric_platen VERSION 0.5.0 LANGUAGES CXX)
set(EP_FIX_LETTER "") # Versions with only bug fixes add a letter; CMake's own number can't hold one.

# The documents, printers and fonts that both versions use are at the top of the repository.
get_filename_component(EP_SHARED "${CMAKE_SOURCE_DIR}/../.." ABSOLUTE)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
add_compile_options(-Wall -Wextra -Wpedantic)
# With ccache installed, code that hasn't changed since any earlier build isn't compiled again.
find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
  set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
endif()
if(EP_DOS)
  # A DOS PC has little memory and small disks: make the program small. The files that work on every key
  # are set for speed further down. Don't add --gc-sections: DJGPP's linker then also drops the start-up
  # code and the tables that catching errors needs.
  add_compile_options($<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:RelWithDebInfo>>:-Os>)
endif()

# The editing core: no terminal code, so it can be tested on its own.
add_library(ep_core STATIC
  src/core/settings.cpp
  src/core/character.cpp
  src/core/header_footer_formatting.cpp
  src/core/ruler.cpp
  src/core/running_layout.cpp
  src/core/position_formatting.cpp
  src/core/position_layout.cpp
  src/core/formatting.cpp
  src/core/section_formatting.cpp
  src/core/paragraph_flow.cpp
  src/core/printer.cpp
  src/core/utf8.cpp
  src/core/document.cpp
  src/core/layout.cpp
  src/core/page_view.cpp
  src/core/page_navigation.cpp
  src/core/page_reuse.cpp
  src/core/page_flow.cpp
  src/core/editing.cpp
  src/core/inserting.cpp
  src/core/entries.cpp
  src/core/marking.cpp
  src/core/picture_file.cpp
  src/core/picture_image.cpp
  src/core/page_numbers.cpp
  src/core/editor.cpp
  src/core/textio.cpp
  src/core/codepage.cpp
  src/core/normal_styles.cpp
  src/core/style_defining.cpp
  src/core/style_recording.cpp
  src/core/style_storage.cpp
  src/core/style_application.cpp
  src/core/style_description.cpp
  src/core/style_attachment.cpp
  src/core/style_display.cpp
  src/core/style_loading.cpp
  src/core/style_sheet.cpp
  src/core/print_pages.cpp
  src/core/letter_shapes.cpp
  src/core/page_image.cpp
  src/core/word_pages.cpp
  src/core/worddoc.cpp
)
target_include_directories(ep_core PUBLIC src)

# The full-screen program (ncurses, wide-character build for UTF-8).
if(EP_DOS)
  # DJGPP hides native DOS declarations in strict ANSI mode.
  set(CMAKE_CXX_EXTENSIONS ON)
  set(EP_PDCURSES_DIR "" CACHE PATH "Built DOS PDCurses folder (curses.h and dos/pdcurses.a)")
  find_path(CURSES_INCLUDE_DIRS curses.h PATHS "${EP_PDCURSES_DIR}" NO_DEFAULT_PATH REQUIRED)
  find_library(CURSES_LIBRARIES NAMES pdcurses.a PATHS "${EP_PDCURSES_DIR}/dos" NO_DEFAULT_PATH REQUIRED)
else()
  set(CURSES_NEED_WIDE TRUE)
  find_package(Curses REQUIRED)
endif()
option(EP_ASSEMBLY "Use 386 assembly for DOS screen loops" ${EP_DOS})
if(EP_DOS AND EP_ASSEMBLY)
  enable_language(ASM)
endif()
add_library(ep_ui STATIC
  src/ui/mouse.cpp
  src/ui/mouse_drawing.cpp
  src/ui/mouse_position.cpp
  src/ui/screen_mouse.cpp
  # The editor screen
  src/ui/screen.cpp
  src/ui/layout_view.cpp
  src/ui/page_drawing.cpp
  src/ui/bars_drawing.cpp
  src/ui/print_preview.cpp
  src/ui/graphic_preview.cpp
  src/ui/graphic_screen.cpp
  src/ui/dos_graphics.cpp
  src/ui/commands.cpp
  src/ui/form_dialog.cpp
  src/ui/define_styles.cpp
  src/ui/style_letters_form.cpp
  src/ui/style_paragraph_form.cpp
  src/ui/style_tabs_form.cpp
  src/ui/style_borders_form.cpp
  src/ui/style_position_form.cpp
  src/ui/style_running_form.cpp
  src/ui/style_section_form.cpp
  src/ui/style_margins_form.cpp
  src/ui/style_numbers_form.cpp
  src/ui/record_styles.cpp
  src/ui/style_saving.cpp
  src/ui/style_list.cpp
  src/ui/apply_styles.cpp
  src/ui/attach_styles.cpp
  src/ui/format_position.cpp
  src/ui/format_paragraph.cpp
  src/ui/format_tabs.cpp
  src/ui/ruler_tabs.cpp
  src/ui/format_borders.cpp
  src/ui/format_margins.cpp
  src/ui/format_header_footer.cpp
  src/ui/format_section.cpp
  # Menus, boxes and drawing, which know nothing of the document
  src/ui/tui.cpp
  src/ui/colors.cpp
  src/ui/menu.cpp
  src/ui/dialogs.cpp
  src/ui/drop_list.cpp
  src/ui/bookmark_dialog.cpp
  src/ui/picture_dialog.cpp
  src/ui/page_numbers_dialog.cpp
  src/ui/annotation_dialog.cpp
  src/ui/list_dialogs.cpp
  src/ui/break_dialog.cpp
  src/ui/color_dialog.cpp
  src/ui/file_dialog.cpp
  src/ui/file_mouse.cpp
  src/ui/search_dialog.cpp
  src/ui/splash.cpp
)
if(EP_DOS)
  set(EP_QUICK_LEVEL "-O2" CACHE STRING "How the files that work on every key are compiled")
  # Laying out and drawing the text that changed.
  set(EP_QUICK_CORE layout document utf8 character formatting page_view page_reuse page_flow position_layout running_layout style_display)
  set(EP_QUICK_UI page_drawing colors tui)
  list(TRANSFORM EP_QUICK_CORE REPLACE "(.+)" "src/core/\\1.cpp")
  list(TRANSFORM EP_QUICK_UI REPLACE "(.+)" "src/ui/\\1.cpp")
  set_source_files_properties(${EP_QUICK_CORE} ${EP_QUICK_UI} PROPERTIES COMPILE_OPTIONS "${EP_QUICK_LEVEL}")
endif()
add_executable(ep src/ui/main.cpp)
target_include_directories(ep_ui PUBLIC ${CURSES_INCLUDE_DIRS})
target_compile_definitions(ep_ui PUBLIC NCURSES_WIDECHAR=1 EP_VERSION="${PROJECT_VERSION}${EP_FIX_LETTER}")
target_link_libraries(ep_ui PUBLIC ep_core ${CURSES_LIBRARIES})
target_link_libraries(ep PRIVATE ep_ui)

enable_testing()
add_executable(ep_tests tests/tests.cpp)
target_link_libraries(ep_tests PRIVATE ep_core)
add_executable(mouse_tests tests/mouse_tests.cpp)
target_link_libraries(mouse_tests PRIVATE ep_ui)
add_test(NAME mouse COMMAND mouse_tests)
# Writes the documents in demos/; only needed after changing them.
add_executable(make_demos make_demos.cpp)
target_link_libraries(make_demos PRIVATE ep_core)
add_executable(demo_tests tests/demo_tests.cpp)
target_link_libraries(demo_tests PRIVATE ep_core)
add_test(NAME demos COMMAND demo_tests)
add_executable(print_tests tests/print_tests.cpp)
target_link_libraries(print_tests PRIVATE ep_core)
add_test(NAME print COMMAND print_tests)
add_executable(preview_tests tests/preview_tests.cpp)
target_link_libraries(preview_tests PRIVATE ep_ui)
add_test(NAME preview COMMAND preview_tests)
add_executable(shading_tests tests/shading_tests.cpp)
target_link_libraries(shading_tests PRIVATE ep_ui)
add_test(NAME shading COMMAND shading_tests)
add_executable(insert_tests tests/insert_tests.cpp)
target_link_libraries(insert_tests PRIVATE ep_core)
add_test(NAME insert COMMAND insert_tests)
if(EP_DOS)
  add_executable(dos_screen_tests tests/dos_screen_tests.cpp src/ui/colors.cpp src/ui/tui.cpp src/ui/mouse.cpp)
  target_include_directories(dos_screen_tests PRIVATE src ${CURSES_INCLUDE_DIRS})
  target_link_libraries(dos_screen_tests PRIVATE ep_core ${CURSES_LIBRARIES})
  target_compile_definitions(ep_ui PRIVATE EP_ASSEMBLY=$<BOOL:${EP_ASSEMBLY}>)
  foreach(screen_target ep dos_screen_tests mouse_tests shading_tests preview_tests)
    target_link_options(${screen_target} PRIVATE -Wl,--wrap=refresh,--wrap=wrefresh,--wrap=doupdate)
    target_compile_definitions(${screen_target} PRIVATE EP_ASSEMBLY=$<BOOL:${EP_ASSEMBLY}>)
    if(EP_ASSEMBLY)
      target_sources(${screen_target} PRIVATE src/ui/dos_screen.S)
    endif()
  endforeach()
  # Force the emulator archive into the editor and core tests, even on hosts with an FPU.
  target_link_options(ep PRIVATE -Wl,-u,___libemu_ident_string)
  target_link_options(ep_tests PRIVATE -Wl,-u,___libemu_ident_string)
  target_link_libraries(ep PRIVATE emu)
  target_link_libraries(ep_tests PRIVATE emu)
endif()
if(EP_DOS)
  target_compile_definitions(ep_tests PRIVATE EP_SAMPLES="samples")
  target_compile_definitions(demo_tests PRIVATE EP_DEMOS="demos")
  target_compile_definitions(insert_tests PRIVATE EP_DEMOS="demos")
  target_compile_definitions(print_tests PRIVATE EP_DEMOS="demos" EP_PRINTERS="printers")
  target_compile_definitions(preview_tests PRIVATE EP_FONTS="fonts" EP_PRINTERS="printers")
else()
  target_compile_definitions(ep_tests PRIVATE EP_SAMPLES="${EP_SHARED}/var/samples/word55")
  target_compile_definitions(demo_tests PRIVATE EP_DEMOS="${EP_SHARED}/demos")
  target_compile_definitions(insert_tests PRIVATE EP_DEMOS="${EP_SHARED}/demos")
  target_compile_definitions(print_tests PRIVATE EP_DEMOS="${EP_SHARED}/demos" EP_PRINTERS="${EP_SHARED}/printers")
  target_compile_definitions(preview_tests PRIVATE EP_FONTS="${EP_SHARED}/fonts" EP_PRINTERS="${EP_SHARED}/printers")
endif()
add_test(NAME core COMMAND ep_tests)
# Instrument only the independent layout tests and benchmark, keeping key paths
# in the editor and ordinary tests free of counter updates.
get_target_property(EP_CORE_SOURCES ep_core SOURCES)
add_library(ep_core_measured STATIC ${EP_CORE_SOURCES})
target_include_directories(ep_core_measured PUBLIC src)
target_compile_definitions(ep_core_measured PUBLIC EP_LAYOUT_STATISTICS=1)
add_executable(position_speed EXCLUDE_FROM_ALL tests/position_speed.cpp)
target_link_libraries(position_speed PRIVATE ep_core_measured)
# Layout has an independent made-up-text test program.
add_executable(page_view_tests tests/page_view_tests.cpp)
target_link_libraries(page_view_tests PRIVATE ep_core_measured)
add_test(NAME page_view COMMAND page_view_tests)
add_executable(format_tests tests/format_tests.cpp tests/format_header_footer_tests.cpp tests/format_margins_tests.cpp tests/format_section_tests.cpp)
target_link_libraries(format_tests PRIVATE ep_core)
if(EP_DOS)
  target_compile_definitions(format_tests PRIVATE EP_FORMAT_SAMPLES="samples")
else()
  target_compile_definitions(format_tests PRIVATE EP_FORMAT_SAMPLES="${EP_SHARED}/var/samples/word55")
endif()
add_test(NAME format COMMAND format_tests)
add_executable(style_tests tests/style_tests.cpp tests/style_attachment_tests.cpp tests/style_application_tests.cpp tests/style_recording_tests.cpp tests/style_defining_tests.cpp)
target_link_libraries(style_tests PRIVATE ep_core_measured)
if(EP_DOS)
  target_compile_definitions(style_tests PRIVATE EP_STYLE_DEMOS="demos")
else()
  target_compile_definitions(style_tests PRIVATE EP_STYLE_DEMOS="${EP_SHARED}/demos")
endif()
add_test(NAME styles COMMAND style_tests)
# The tests' own code needn't be quick, and optimizing it took most of the building time. What
# they test is in the libraries, which keep the program's settings. DOS runs them slowly enough
# that a little optimizing pays there.
foreach(test_target ep_tests mouse_tests demo_tests shading_tests insert_tests print_tests preview_tests page_view_tests format_tests style_tests)
  target_compile_options(${test_target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:$<IF:$<BOOL:${EP_DOS}>,-O1,-O0>>)
endforeach()

file(COPY "${EP_SHARED}/printers" "${EP_SHARED}/fonts" DESTINATION "${CMAKE_BINARY_DIR}")
