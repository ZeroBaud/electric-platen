#pragma once
// What the files that make up the Screen class share among themselves.
#include <optional>
#include <string>
#include <vector>

#include "ui/curses.hpp"
#include "ui/screen.hpp"

namespace ep {

constexpr int kEsc = 27;

// Commands shared by the menus and their dispatcher.
enum Command {
    // Working now
    NEW = 1, OPEN, SAVE, SAVE_AS, EXIT, ABOUT, PRINTER_SETUP, RULER, RIBBON, STATUS_BAR, PREFERENCES,
    // Editing commands and remaining menu placeholders
    REDO, SELECT_ALL, FIND_NEXT, PRINT, PRINT_PREVIEW, UNDO, CUT, COPY, PASTE, SEARCH, REPLACE, PAGE_BREAK, FOOTNOTE,
    INSERT_FILE, BOOKMARK, PAGE_NUMBERS, ANNOTATION, PICTURE, INDEX, CONTENTS, INDEX_ENTRY, HEADING,
    CHARACTER, PARAGRAPH, MARGINS, SPELLING, WORD_COUNT, LAYOUT, PRINTED_BREAKS, FONT, FONT_SIZE,
    TABS, RULER_TABS, BORDERS, SECTION, HEADER_FOOTER, POSITION, ATTACH_STYLES, APPLY_STYLES, RECORD_STYLE, DEFINE_STYLES,
};

// One editable binding table supplies dispatch and menu labels.
struct Shortcut {
    int command;
    wint_t key;
    bool special;
    const char* label;
    std::optional<CharacterField> field = {};
};
extern const std::vector<Shortcut> shortcuts;

// Build menu marks from the current settings whenever a menu is opened.
std::vector<ui::Menu> menus(const ViewSettings& settings, const Editor& editor);
// Wrap messages within the smallest supported screen, reserving room for buttons.
std::vector<std::string> message_lines(const std::string& text);
std::string base_name(const std::string& path);
// Choose the settings location in the UI; the core only handles its plain text.
std::string settings_path(const std::string& program_path);

}  // namespace ep
