#include "ui/screen.hpp"

#include <curses.h>

#include <algorithm>
#include <cwctype>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <vector>

#include "core/utf8.hpp"
#include "core/textio.hpp"

namespace ep {

namespace {

// Wrap messages within the smallest supported screen, reserving room for buttons.
std::vector<std::string> message_lines(const std::string& text) {
    std::vector<std::string> lines;
    size_t cursor = 0;
    while (cursor < text.size()) {
        const size_t newline = text.find('\n', cursor);
        const size_t end = std::min(newline, text.size());
        std::vector<std::string> item_lines;
        while (cursor < end) {
            size_t length = std::min(size_t{64}, end - cursor);
            if (cursor + length < end) {
                const size_t space = text.rfind(' ', cursor + length);
                if (space != std::string::npos && space > cursor) length = space - cursor;
            }
            item_lines.push_back(text.substr(cursor, length));
            cursor += length;
            while (cursor < end && text[cursor] == ' ') ++cursor;
        }
        if (lines.size() + item_lines.size() > 15) {
            // Count remaining list entries, rather than their wrapped screen lines.
            const size_t remaining = 1 + static_cast<size_t>(
                std::count(text.begin() + static_cast<std::ptrdiff_t>(end), text.end(), '\n'));
            lines.push_back("and " + std::to_string(remaining) + " more");
            break;
        }
        lines.insert(lines.end(), item_lines.begin(), item_lines.end());
        cursor = end + 1;
    }
    return lines;
}

constexpr int kEsc = 27;

// Commands shared by the menus and their dispatcher.
enum Command {
    // Working now
    NEW = 1, OPEN, SAVE, SAVE_AS, EXIT, ABOUT, PRINTER_SETUP, RULER, RIBBON, STATUS_BAR, PREFERENCES,
    // Editing commands and remaining menu placeholders
    REDO, SELECT_ALL, FIND_NEXT, PRINT, PRINT_PREVIEW, UNDO, CUT, COPY, PASTE, SEARCH, REPLACE, PAGE_BREAK,
    CHARACTER, PARAGRAPH, MARGINS, SPELLING, WORD_COUNT, LAYOUT,
};

// One editable binding table supplies dispatch and menu labels.
struct Shortcut {
    int command;
    wint_t key;
    bool special;
    const char* label;
    std::optional<CharacterField> field = {};
};
// Terminal Ctrl+H is Backspace; native ports can assign it here.
const std::vector<Shortcut> shortcuts = {
    {UNDO, 26, false, "Ctrl+Z"}, {REDO, 25, false, "Ctrl+Y"},
    {CUT, 24, false, "Ctrl+X"}, {COPY, 3, false, "Ctrl+C"}, {PASTE, 22, false, "Ctrl+V"},
    {SELECT_ALL, 1, false, "Ctrl+A"}, {SEARCH, 6, false, "Ctrl+F"},
    {FIND_NEXT, KEY_F(3), true, "F3"}, {NEW, 14, false, "Ctrl+N"},
    {OPEN, 15, false, "Ctrl+O"}, {SAVE, 19, false, "Ctrl+S"}, {EXIT, 17, false, "Ctrl+Q"},
    {ABOUT, KEY_F(1), true, "F1"},
    {CHARACTER, 2, false, "Ctrl+B", CharacterField::Bold},
    {CHARACTER, 20, false, "Ctrl+T", CharacterField::Italic},
    {CHARACTER, 21, false, "Ctrl+U", CharacterField::Underline},
    {CHARACTER, 4, false, "Ctrl+D", CharacterField::DoubleUnderline},
    {CHARACTER, 11, false, "Ctrl+K", CharacterField::Strike},
#if defined(_WIN32) || defined(__DJGPP__)
    {REPLACE, 8, false, "Ctrl+H"},
#endif
};

// Build menu marks from the current settings whenever a menu is opened.
std::vector<ui::Menu> menus(const ViewSettings& settings, const Editor& editor) {
    using ui::MenuItem;
    std::vector<ui::Menu> result = {
        {"&File", {
            {"&New", NEW, "Starts a new, empty document"},
            {"&Open...", OPEN, "Opens an existing document"},
            {"&Save", SAVE, "Saves the document"},
            {"Save &As...", SAVE_AS, "Saves the document under a new name"},
            {"", 0, ""},
            {"&Print...", PRINT, "Prints the document", false},
            {"Print Pre&view", PRINT_PREVIEW, "Shows the pages as they will print", false},
            {"Printer Set&up...", PRINTER_SETUP, "Selects a printer font description"},
            {"", 0, ""},
            {"E&xit", EXIT, "Leaves Electric Platen"},
        }},
        {"&Edit", {
            {"&Undo", UNDO, "Reverses the last change", editor.can_undo(), false, "", "nothing to undo"},
            {"Re&do", REDO, "Restores the last undone change", editor.can_redo(), false, "", "nothing to redo"},
            {"", 0, ""},
            {"Cu&t", CUT, "Moves the selection to the clipboard",
             editor.has_selection(), false, "", "select text first"},
            {"&Copy", COPY, "Copies the selection to the clipboard",
             editor.has_selection(), false, "", "select text first"},
            {"&Paste", PASTE, "Inserts the clipboard's text", editor.can_paste(), false, "", "nothing copied yet"},
            {"Select &All", SELECT_ALL, "Selects the whole document",
             editor.document().end() != Position{}, false, "", "the document is empty"},
            {"", 0, ""},
            {"&Search...", SEARCH, "Finds text"},
            {"Find &Next", FIND_NEXT, "Repeats the search", !editor.search.text.empty(), false, "", "search for something first"},
            {"&Replace...", REPLACE, "Finds and replaces text"},
        }},
        {"&View", {
            {"&Ruler", RULER, "Shows a fixed-pitch ruler above the text", true, settings.ruler},
            {"Ri&bbon", RIBBON, "Shows the current character format", true, settings.ribbon},
            {"&Status Bar", STATUS_BAR, "Shows the document position", true, settings.status_bar},
            {"Pr&eferences...", PREFERENCES, "Chooses screen details and non-printing symbols"},
            {"&Layout", LAYOUT, "Shows the page as laid out by the printer", false},
        }},
        {"&Insert", {
            {"&Page Break", PAGE_BREAK, "Starts a new page here", true},
        }},
        {"F&ormat", {
            {"&Character...", CHARACTER, "Font, size, bold, italic, underline"},
            {"&Paragraph...", PARAGRAPH, "Indents, alignment, spacing", false},
            {"&Margins...", MARGINS, "Page size and margins", false},
        }},
        {"&Utilities", {
            {"&Spelling...", SPELLING, "Checks spelling", false},
            {"&Word Count", WORD_COUNT, "Counts words, lines and paragraphs", false},
        }},
        {"&Help", {
            {"&About Electric Platen...", ABOUT, "Shows the version and what Electric Platen is"},
        }},
    };
    for (auto& menu : result)
        for (auto& item : menu.items)
            for (const auto& shortcut : shortcuts)
                if (shortcut.command == item.command && !shortcut.field) item.shortcut = shortcut.label;
    return result;
}

// One row of the document window: a line of text, or the rule drawn between pages.
struct Row {
    bool page_break;
    size_t index;  // line index, or the page number that starts here
};

std::vector<Row> rows_for(const Layout& layout) {
    std::vector<Row> rows;
    const auto& lines = layout.lines();
    rows.reserve(lines.size() + lines.size() / 40 + 1);
    for (size_t line_index = 0; line_index < lines.size(); ++line_index) {
        if (lines[line_index].automatic_page) rows.push_back({true, layout.page_of(line_index)});
        rows.push_back({false, line_index});
    }
    return rows;
}

// Where the label belongs: at the page's right end or centred in the visible part.
enum class LabelPlace { Right, Middle };

// Build a rule in page coordinates so clipping and sideways scrolling agree.
std::u32string rule_with_label(char32_t line_char, const std::string& label_text, size_t page_width,
                               LabelPlace place, size_t first_column, int visible_columns) {
    // Leave three rule cells after a label placed near the right end.
    constexpr size_t kLineAfterLabel = 3;
    const std::u32string label = from_utf8(" " + label_text + " ");
    std::u32string rule(std::max(page_width, label.size() + kLineAfterLabel), line_char);
    size_t label_at = rule.size() - label.size() - kLineAfterLabel;
    if (place == LabelPlace::Middle) {
        // Section labels must stay readable on a narrow, sideways-scrolled
        // screen. Reserve enough rule even if the viewport is near the page end.
        rule.resize(std::max(rule.size(), first_column + label.size()), line_char);
        const size_t shown_width = std::min(rule.size() - first_column,
                                           static_cast<size_t>(std::max(visible_columns, 1)));
        label_at = first_column + (shown_width > label.size() ? (shown_width - label.size()) / 2 : 0);
    }
    return rule.replace(label_at, label.size(), label);
}

// Describe the section that follows, or the section ending at the end of the document.
std::string section_label(const SectionStart& section) {
    if (section.is_empty) return "End of section " + std::to_string(section.number - 1);
    return "Section " + std::to_string(section.number) + ": " + std::to_string(section.columns) +
           (section.columns == 1 ? " column" : " columns");
}

std::string base_name(const std::string& path) {
    return path.empty() ? "(Untitled)" : std::filesystem::path(path).filename().string();
}

// Choose the settings location in the UI; the core only handles its plain text.
std::string settings_path(const std::string& program_path) {
    namespace fs = std::filesystem;
#if defined(__MSDOS__) || defined(__DJGPP__)
    return (fs::path(program_path).parent_path() / "ep.ini").string();
#elif defined(_WIN32)
    (void)program_path;
    const char* appdata = std::getenv("APPDATA");
    if (!appdata || !*appdata) throw std::runtime_error("APPDATA is not set; preferences cannot be saved");
    return (fs::path(appdata) / "Electric Platen" / "ep.ini").string();
#else
    (void)program_path;
    const char* config_home = std::getenv("XDG_CONFIG_HOME");
    if (config_home && *config_home) return (fs::path(config_home) / "electric-platen" / "ep.ini").string();
    const char* home = std::getenv("HOME");
    if (!home || !*home) throw std::runtime_error("HOME is not set; preferences cannot be saved");
    return (fs::path(home) / ".config" / "electric-platen" / "ep.ini").string();
#endif
}

// The terminal attributes that come closest to a character's formatting.
int screen_attributes(const FormatBytes& char_format) {
    auto has = [&](CharacterField field) { return character_value(char_format, field) != 0; };
    ui::Pair pair = ui::TEXT;
    if (!ui::monochrome_theme()) {
        switch (character_kind(char_format)) {
            case CharacterKind::Normal: break;
            case CharacterKind::Italic: pair = ui::FORMAT_ITALIC; break;
            case CharacterKind::DoubleUnderline: pair = ui::FORMAT_DOUBLE_UNDERLINE; break;
            case CharacterKind::Strike: pair = ui::FORMAT_STRIKE; break;
            case CharacterKind::CapitalsBaseline: pair = ui::FORMAT_CAPITALS_BASELINE; break;
            case CharacterKind::Hidden: pair = ui::FORMAT_HIDDEN; break;
            case CharacterKind::Combination: pair = ui::FORMAT_COMBINATION; break;
        }
    }
    if (!ui::monochrome_theme())
        pair = ui::formatting_pair(pair, has(CharacterField::Bold), has(CharacterField::Underline));
    int attributes = ui::attribute(pair);
    if (has(CharacterField::Bold)) attributes |= A_BOLD;
    if (has(CharacterField::Italic)) {
#ifdef A_ITALIC
        attributes |= (termattrs() & A_ITALIC) ? A_ITALIC : (!ui::monochrome_theme() ? A_NORMAL : A_UNDERLINE);
#else
        if (ui::monochrome_theme()) attributes |= A_UNDERLINE;
#endif
    }
    if (has(CharacterField::Underline) || has(CharacterField::DoubleUnderline) ||
        (ui::monochrome_theme() && has(CharacterField::Strike)))
        attributes |= A_UNDERLINE;
    // Without colour, keep the dim approximation for text the terminal can't draw.
    if (ui::monochrome_theme() && (has(CharacterField::Hidden) || has(CharacterField::SmallCapitals) ||
                          has(CharacterField::Baseline)))
        attributes |= A_DIM;
    return attributes;
}

// Text formatted as capitals shows as capitals; the document keeps the letters typed.
char32_t with_capitals(char32_t character, const FormatBytes& char_format) {
    const bool capitals = character_value(char_format, CharacterField::Capitals) ||
                          character_value(char_format, CharacterField::SmallCapitals);
    return capitals && character >= U'a' && character <= U'z' ? character - (U'a' - U'A') : character;
}
}  // namespace

Screen::Screen(std::string start_file, std::string printer_folder, const std::string& program_path) :
    printer_folder_(std::move(printer_folder)), menu_bar_(menus(settings_.view, editor_)) {
    try {
        settings_path_ = settings_path(program_path);
        if (std::filesystem::exists(settings_path_)) settings_ = parse_settings(read_file(settings_path_));
    } catch (const std::exception& error) {
        message(std::string("Preferences: ") + error.what());
    }
    starting_folder_ = std::filesystem::current_path().string();
    last_folder_ = starting_folder_;
    // Start with a built-in copy of the TTY description, in case its file is missing.
    printer_ = parse_printer("ep-printer-fonts 1\nname \"TTY\"\nfont 0 \"Fixed 10 cpi\" 10 24\n");
    if (!std::filesystem::is_directory(printer_folder_)) printer_folder_ = "printers";
    try {
        printer_ = parse_printer(read_file((std::filesystem::path(printer_folder_) / "tty.epf").string()));
    } catch (const std::exception& error) {
        message(error.what());
    }
    if (start_file.empty()) return;
    if (std::filesystem::exists(start_file)) {
        try {
            startup_warning_ = editor_.load(start_file);
            if (!editor_.style_notice().empty()) message(editor_.style_notice());
            last_folder_ = std::filesystem::absolute(start_file).parent_path().string();
        } catch (const std::exception& error) {
            startup_warning_ = error.what();
        }
    } else {
        editor_.set_filename(start_file);  // created on first save
        last_folder_ = std::filesystem::absolute(start_file).parent_path().string();
        message("New file " + base_name(start_file));
    }
}

int Screen::run() {
#ifdef NCURSES_VERSION
    set_escdelay(25);
#endif
    initscr();
    ui::init_theme(settings_.palette);
    if (!settings_.unknown_scheme.empty()) message_ = "Unknown colour scheme: " + settings_.unknown_scheme + "; using Platen";
    raw();     // Ctrl-S and Ctrl-Q reach the editor instead of freezing the screen
    noecho();
    keypad(stdscr, TRUE);
#ifdef NCURSES_VERSION
    // xterm's Shift+vertical arrows are not standard terminfo cursor keys.
    define_key("\033[1;2A", KEY_SR);
    define_key("\033[1;2B", KEY_SF);
    define_key("\033[1;2C", KEY_SRIGHT);
    define_key("\033[1;2D", KEY_SLEFT);
    define_key("\033[1;2H", KEY_SHOME);
    define_key("\033[1;2F", KEY_SEND);
#endif
    if (!startup_warning_.empty())
        ui::ask(redraw(), "Open", message_lines(startup_warning_), {"OK"});
    while (!quit_) {
        draw();
        wint_t key = 0;
        int status = get_wch(&key);
        if (status == ERR) continue;
        handle_key(status, key);
    }
    endwin();
    return 0;
}

// Keep screen dimensions out of the editor and avoid duplicated row arithmetic.
ui::ViewGeometry Screen::geometry() const {
    return ui::view_geometry(settings_.view, LINES, COLS, editor_.layout().widest_columns());
}

void Screen::draw_base() {
    const auto view = geometry();
    const auto& settings = settings_.view;
    const Layout& layout = editor_.layout();
    const auto rows = rows_for(layout);
    const int height = view.text_height;
    const int width = view.text_width;

    // Keep the cursor's row and column inside the window.
    const size_t cursor_line = editor_.line();
    size_t cursor_row = 0;
    for (size_t row_index = 0; row_index < rows.size(); ++row_index)
        if (!rows[row_index].page_break && rows[row_index].index == cursor_line) { cursor_row = row_index; break; }
    if (cursor_row < first_row_) first_row_ = cursor_row;
    if (cursor_row >= first_row_ + static_cast<size_t>(height)) first_row_ = cursor_row - static_cast<size_t>(height) + 1;
    const size_t cursor_col = editor_.column() - 1;
    if (cursor_col < first_column_) first_column_ = cursor_col;
    if (cursor_col >= first_column_ + static_cast<size_t>(width))
        first_column_ = cursor_col - static_cast<size_t>(width) + 1;

    // Menu bar and ribbon.
    ui::fill(0, 0, LINES, COLS, ui::TEXT);
    if (settings.menu || menu_active_) menu_bar_.draw();
    if (settings.ribbon) {
        ui::fill(view.ribbon_row, 0, 1, COLS, ui::RIBBON);
        attrset(ui::attribute(ui::RIBBON));
        const FormatBytes current_format = editor_.current_format();
        ui::text(view.ribbon_row, 2, "Font");
        const auto font = font_label(printer_, current_format);
        const int font_width = std::min(ui::width_of(font)+2, 29);
        ui::fill(view.ribbon_row, 8, 1, font_width+1, ui::FIELD);
        attrset(ui::attribute(ui::FIELD));
        ui::text(view.ribbon_row, 9, font, font_width-2);
        ui::text(view.ribbon_row, 8+font_width, "▼");
        attrset(ui::attribute(ui::RIBBON));
        ui::text(view.ribbon_row, 12+font_width, "Size");
        ui::fill(view.ribbon_row, 18+font_width, 1, 9, ui::FIELD);
        attrset(ui::attribute(ui::FIELD));
        ui::text(view.ribbon_row, 19+font_width, size_label(current_format), 7);
        if (COLS >= 36) {
            // Bold, italic and underline indicators at the right, lit when on.
            const CharacterField fields[] = {CharacterField::Bold, CharacterField::Italic, CharacterField::Underline};
            const char* labels[] = {" B ", " I ", " U "};
            const int columns_from_right[] = {14, 10, 6};
            for (int indicator = 0; indicator < 3; ++indicator) {
                bool is_on = character_value(current_format, fields[indicator]);
                if (fields[indicator] == CharacterField::Underline)
                    is_on = is_on || character_value(current_format, CharacterField::DoubleUnderline);
                attrset(ui::attribute(is_on ? ui::BUTTON_SEL : ui::BUTTON) | (is_on ? A_BOLD : A_NORMAL));
                ui::text(view.ribbon_row, COLS - columns_from_right[indicator], labels[indicator]);
            }
        }
    }

    // Document window.
    std::string title = base_name(editor_.filename()) + (editor_.modified() ? " *" : "");
    if (settings.window_borders) {
        ui::fill(view.window_top, 0, 1, COLS, ui::FRAME);
        attrset(ui::attribute(ui::FRAME));
        ui::text(view.window_top, std::max(1, (COLS-ui::width_of(title))/2), title, COLS-2);
        // Slim edges remain independently switchable with the title strip.
        for (int row = view.window_top+1; row <= view.window_bottom; ++row) {
            attrset(ui::attribute(ui::TEXT));
            ui::text(row, 0, ui::symbol(ui::Symbol::LeftEdge));
        }
    }
    if (settings.ruler) {
        // Measure the actual page without implying editable tab stops or alignment controls.
        const auto ruler = ruler_text(layout.columns_for(editor_.cursor().paragraph));
        ui::fill(view.ruler_row, view.text_left, 1, width, ui::RULER);
        attrset(ui::attribute(ui::RULER));
        if (first_column_ < ruler.size())
            ui::text(view.ruler_row, view.text_left, to_utf8(ruler.substr(first_column_)), width);
    }
    const auto& document = editor_.document();
    const size_t page_width = static_cast<size_t>(editor_.layout().widest_columns());
    // Rules have no formatting of their own; the colour says which kind it is.
    constexpr char32_t kSingleLine = U'\u2500'; // CP437 horizontal line for page breaks
    constexpr char32_t kDoubleLine = U'\u2550'; // CP437 double line for section breaks
    // Clip page coordinates to the visible window without changing selection attributes.
    auto draw_rule = [&](int window_row, const std::u32string& rule, int attributes) {
        attrset(attributes);
        if (first_column_ < rule.size())
            ui::text(view.text_top + window_row, view.text_left, to_utf8(rule.substr(first_column_)), width);
    };
    for (int window_row = 0; window_row < height && first_row_ + static_cast<size_t>(window_row) < rows.size();
         ++window_row) {
        const Row& row = rows[first_row_ + static_cast<size_t>(window_row)];
        if (row.page_break) {
            draw_rule(window_row,
                      rule_with_label(kSingleLine, "page " + std::to_string(row.index), page_width,
                                      LabelPlace::Right, first_column_, width),
                      ui::attribute(ui::BREAK));
            continue;
        }
        const Line& line = layout.lines()[row.index];
        const auto decoration = paragraph_layout(document.para_format(line.paragraph));
        const int section_width = layout.columns_for(line.paragraph);
        constexpr int twips_per_cell = 144; // Ten fixed screen cells per inch.
        const int border_left = std::clamp((decoration.left + twips_per_cell/2)/twips_per_cell, 0, section_width-1);
        const int border_right = std::max(border_left + 1, section_width - (decoration.right + twips_per_cell/2)/twips_per_cell);
        // Side strokes occupy the neighbouring cells, never the wrapping area.
        // Clip decorations with the same document origin as their text.
        const auto stroke = [&](int column, ui::Symbol glyph) {
            const int visible = column - static_cast<int>(first_column_);
            if (visible >= -1 && visible < width)
                ui::text(view.text_top + window_row, view.text_left + visible, ui::symbol(glyph), 1);
        };
        const bool doubled = decoration.border_style == ParagraphLayout::DoubleLine;
        const bool solid = decoration.border_style == ParagraphLayout::SolidBlock;
        const auto horizontal = doubled ? ui::Symbol::BorderDouble :
            solid ? (line.border_rule == ParagraphLayout::BorderAbove ? ui::Symbol::HalfLower : ui::Symbol::HalfUpper) : ui::Symbol::BorderSingle;
        const auto vertical = doubled ? ui::Symbol::BorderDoubleSide :
            solid ? ui::Symbol::BorderBlock : ui::Symbol::BorderSide;
        attrset(ui::border_attribute(decoration.border_color) | (decoration.border_style == ParagraphLayout::BoldLine ? A_BOLD : A_NORMAL));
        if (line.border_rule)
            for (int column = border_left; column < border_right; ++column) stroke(column, horizontal);
        const bool left_side = !line.outside && (decoration.border_sides & ParagraphLayout::BorderLeft);
        const bool right_side = !line.outside && (decoration.border_sides & ParagraphLayout::BorderRight);
        if (left_side) stroke(border_left - 1, vertical);
        if (right_side) stroke(border_right, vertical);
        if (line.border_rule && !solid) {
            const bool above = line.border_rule == ParagraphLayout::BorderAbove;
            if (left_side)
                stroke(border_left - 1, doubled ? (above ? ui::Symbol::BorderDoubleTopLeft : ui::Symbol::BorderDoubleBottomLeft) :
                    (above ? ui::Symbol::BorderTopLeft : ui::Symbol::BorderBottomLeft));
            if (right_side)
                stroke(border_right, doubled ? (above ? ui::Symbol::BorderDoubleTopRight : ui::Symbol::BorderDoubleBottomRight) :
                    (above ? ui::Symbol::BorderTopRight : ui::Symbol::BorderBottomRight));
        }
        // Apply surface colour after text so its selection and emphasis survive.
        const auto shade_row = [&] {
            if (line.outside) return;
            // Side strokes stand one cell outside the text; shade only as far as they do.
            const int first = std::max(border_left - (left_side ? 1 : 0), static_cast<int>(first_column_));
            const int last = std::min(border_right + (right_side ? 1 : 0), static_cast<int>(first_column_) + width);
            if (last > first) ui::paragraph_shade(view.text_top + window_row,
                view.text_left + first - static_cast<int>(first_column_), last - first, decoration.shading);
        };
        if (line.blank) { shade_row(); continue; }
        if (line.footnotes) {
            draw_rule(window_row,
                      rule_with_label(kSingleLine, "Footnotes", page_width,
                                      LabelPlace::Middle, first_column_, width), ui::attribute(ui::BREAK));
            continue;
        }
        std::u32string line_text = document[line.paragraph].substr(line.start, line.length);
        if (!line_text.empty() && is_break(line_text[0])) {
            const Position position{line.paragraph, line.start};
            const int selected = editor_.selected(position) ? A_REVERSE : A_NORMAL;
            if (is_section_break(line_text[0]))
                draw_rule(window_row,
                          rule_with_label(kDoubleLine, section_label(document.section_after(position)), page_width,
                                          LabelPlace::Middle, first_column_, width),
                          ui::attribute(ui::SECTION_BREAK) | selected);
            else
                draw_rule(window_row,
                          rule_with_label(kSingleLine, "page break", page_width,
                                          LabelPlace::Right, first_column_, width),
                          ui::attribute(ui::USER_BREAK) | selected);
            continue;
        }
        // Drawn one character at a time, as each can have its own formatting.
        for (size_t char_index = 0; char_index < line_text.size(); ++char_index) {
            const size_t screen_column = layout.screen_column(row.index, line.start + char_index);
            const size_t next_column = layout.screen_column(row.index, line.start + char_index + 1);
            if (next_column <= first_column_ || screen_column >= first_column_ + static_cast<size_t>(width)) continue;
            const Position position{line.paragraph, line.start + char_index};
            const FormatBytes& char_format = document.char_format(position.paragraph, position.offset);
            int attributes = screen_attributes(char_format);
            if (editor_.selected(position)) attributes |= A_REVERSE;
            attrset(attributes);
            const char32_t symbol = display_char(line_text[char_index], is_field(char_format), settings);
            const char32_t shown_char = with_capitals(symbol, char_format);
            if (screen_column >= first_column_)
                ui::text(view.text_top + window_row, view.text_left + static_cast<int>(screen_column - first_column_),
                         to_utf8(std::u32string(1, shown_char)), 1);
            // Expanded word spaces belong to the text, including its selection colour.
            if (line_text[char_index] == U' ' && !line.columns.empty()) {
                for (size_t fill_column = std::max(screen_column + 1, first_column_);
                     fill_column < next_column && fill_column - first_column_ < static_cast<size_t>(width); ++fill_column)
                    ui::text(view.text_top + window_row, view.text_left + static_cast<int>(fill_column - first_column_), " ", 1);
            }
        }
        // Paragraph marks occupy the existing end position, never a new layout cell.
        // The pilcrow is CP437 screen glyph 20; it is never inserted into the document.
        const bool paragraph_selected = editor_.selected({line.paragraph, document[line.paragraph].size()});
        const size_t mark_column = layout.screen_column(row.index, line.start + line.length);
        if (line.last && (settings.paragraph_marks || paragraph_selected) &&
            mark_column >= first_column_ && mark_column - first_column_ < static_cast<size_t>(width)) {
            attrset(ui::attribute(ui::TEXT) | (paragraph_selected ? A_REVERSE : A_NORMAL));
            ui::text(view.text_top + window_row,
                     view.text_left + static_cast<int>(mark_column - first_column_),
                     settings.paragraph_marks ? "¶" : " ", 1);
        }
        shade_row();
    }

    // Scroll bars: right border (vertical) and bottom border (horizontal).
    attrset(ui::attribute(ui::FRAME));
    if (settings.vertical_scroll && height >= 3) {
        int track = height - 2;
        mvaddch(view.text_top, COLS - 1, ACS_UARROW);
        mvaddch(view.text_top + height - 1, COLS - 1, ACS_DARROW);
        mvvline(view.text_top + 1, COLS - 1, ' ' | ui::attribute(ui::BUTTON), track);
        size_t total = std::max<size_t>(rows.size(), 1);
        const auto thumb = ui::scroll_thumb(static_cast<int>(total), height, static_cast<int>(first_row_), track);
        for (int cell = 0; cell < thumb.length; ++cell)
            mvaddch(view.text_top + 1 + thumb.offset + cell, COLS - 1, ' ' | A_REVERSE);
    }
    if (settings.horizontal_scroll && page_width > static_cast<size_t>(width) && COLS >= 6) {
        int bar_row = view.window_bottom;
        int track = COLS - 4;
        mvaddch(bar_row, 1, ACS_LARROW);
        mvaddch(bar_row, COLS - 2, ACS_RARROW);
        mvhline(bar_row, 2, ACS_CKBOARD, track);
        size_t span = std::max(page_width, static_cast<size_t>(1));
        const auto thumb = ui::scroll_thumb(static_cast<int>(span), width, static_cast<int>(first_column_), track);
        for (int cell = 0; cell < thumb.length; ++cell)
            mvaddch(bar_row, 2 + thumb.offset + cell, ' ' | A_REVERSE);
    }

    // A hidden message bar overlays the final row only while there is something to report.
    if (settings.status_bar) {
        ui::fill(view.status_row, 0, 1, COLS, ui::STATUS);
        attrset(ui::attribute(ui::STATUS));
        std::string position_text = "Page " + std::to_string(editor_.page_number()) + " of " + std::to_string(layout.pages());
        if (settings.line_numbers) position_text += "   │ Line " + std::to_string(editor_.line_on_page());
        position_text += "   Col " + std::to_string(editor_.column());
        ui::text(view.status_row, 1, position_text, COLS-24);
        ui::text(view.status_row, std::max(COLS - 2 - ui::width_of(printer_.name), ui::width_of(position_text) + 2), printer_.name, 21);
    }
    const std::string help = !help_override_.empty() ? help_override_
                           : !message_.empty() ? message_
                           : settings.message_bar ? " Esc  Menus    F1  About    Ctrl+S  Save    Ctrl+F  Search" : "";
    if (settings.message_bar || !help.empty()) {
        ui::fill(view.message_row, 0, 1, COLS, ui::MESSAGE);
        attrset(ui::attribute(ui::MESSAGE));
        ui::text(view.message_row, 0, help, COLS);
    }
    attrset(A_NORMAL);
}

void Screen::draw() {
    draw_base();
    const auto view = geometry();
    const auto rows = rows_for(editor_.layout());
    size_t cursor_row = 0;
    for (size_t row_index = 0; row_index < rows.size(); ++row_index)
        if (!rows[row_index].page_break && rows[row_index].index == editor_.line()) { cursor_row = row_index; break; }
    curs_set(1);
    move(view.text_top + static_cast<int>(cursor_row - first_row_),
         view.text_left + static_cast<int>(editor_.column() - 1 - first_column_));
    refresh();
}

void Screen::handle_key(int status, wint_t key) {
    message_.clear();
    for (const auto& shortcut : shortcuts)
        if (shortcut.key == key && shortcut.special == (status == KEY_CODE_YES)) {
            if (shortcut.field) editor_.toggle_character(*shortcut.field);
            else command(shortcut.command);
            return;
        }
    const size_t screen_rows = static_cast<size_t>(std::max(geometry().text_height - 1, 1));
    if (status == KEY_CODE_YES) {
        // Shift with a movement key selects; a movement key alone drops the
        // selection. KEY_SR and KEY_SF are what curses calls Shift+Up and Shift+Down.
        const bool shifted = key == KEY_SLEFT || key == KEY_SRIGHT || key == KEY_SR || key == KEY_SF ||
                             key == KEY_SHOME || key == KEY_SEND;
        const bool plain_move = key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN ||
                                key == KEY_HOME || key == KEY_END || key == KEY_PPAGE || key == KEY_NPAGE;
        if (shifted || plain_move) editor_.select(shifted);
        switch (key) {
            case KEY_SLEFT: editor_.left(); break;
            case KEY_SRIGHT: editor_.right(); break;
            case KEY_SR: editor_.up(); break;
            case KEY_SF: editor_.down(); break;
            case KEY_SHOME: editor_.line_start(); break;
            case KEY_SEND: editor_.line_end(); break;
            case KEY_LEFT: editor_.left(); break;
            case KEY_RIGHT: editor_.right(); break;
            case KEY_UP: editor_.up(); break;
            case KEY_DOWN: editor_.down(); break;
            case KEY_HOME: editor_.line_start(); break;
            case KEY_END: editor_.line_end(); break;
            case KEY_PPAGE: editor_.page_up(screen_rows); break;
            case KEY_NPAGE: editor_.page_down(screen_rows); break;
            case KEY_BACKSPACE: editor_.backspace(); break;
            case KEY_DC: editor_.delete_char(); break;
            case KEY_ENTER: editor_.enter(); break;
            case KEY_F(10): open_menu(-1); break;
            case KEY_F(1): about(); break;
            default: break;
        }
        return;
    }
    switch (key) {
        case kEsc: {
            // Alt+letter arrives as Esc then the letter; Esc alone selects the bar.
            timeout(50);
            wint_t next_key = 0;
            int next_status = get_wch(&next_key);
            timeout(-1);
            int menu_index = (next_status == OK) ? menu_bar_.menu_for_key(static_cast<wchar_t>(next_key)) : -1;
            if (next_status == OK && menu_index < 0 && next_key >= 32) {
                beep();   // Alt plus a letter no menu uses
                break;
            }
            open_menu(menu_index);
            break;
        }
        case L'\r':
        case L'\n': editor_.enter(); break;
        case 127:
        case 8: editor_.backspace(); break;
        case L'\t': editor_.type(U"    "); break;  // real tabs come with paragraph formatting
        default:
            if (key >= 32) editor_.type(static_cast<char32_t>(key));
            break;
    }
}

void Screen::open_menu(int menu) {
    menu_bar_ = ui::MenuBar(menus(settings_.view, editor_));
    menu_active_ = true;
    int id = menu_bar_.run(menu, [this] { help_override_.clear(); draw_base(); },
                       [this](const std::string& help_text) {
                           attrset(ui::attribute(ui::MESSAGE));
                           mvhline(geometry().message_row, 0, ' ', COLS);
                           ui::text(geometry().message_row, 0, help_text, COLS);
                           attrset(A_NORMAL);
                       });
    menu_active_ = false;
    if (id) command(id);
}

void Screen::command(int id) {
    switch (id) {
        case UNDO: editor_.undo(); break;
        case REDO: editor_.redo(); break;
        case COPY: editor_.copy(); break;
        case CUT: editor_.cut(); break;
        case PASTE: editor_.paste(); break;
        case SELECT_ALL: editor_.select_all(); break;
        case SEARCH: case REPLACE: {
            const auto selected = editor_.selected_text();
            if (!selected.empty()) editor_.search.text = selected;
            ui::search_dialog([this] { draw_base(); }, editor_, id == REPLACE,
                              [this](const std::string& note) { message(note); });
            break;
        }
        case FIND_NEXT: {
            bool wrapped = false;
            if (!editor_.find_next(wrapped)) message("Text not found");
            else if (wrapped) message("Search continued from the other end");
            break;
        }
        case RULER: settings_.view.ruler = !settings_.view.ruler; save_settings(); break;
        case RIBBON: settings_.view.ribbon = !settings_.view.ribbon; save_settings(); break;
        case STATUS_BAR: settings_.view.status_bar = !settings_.view.status_bar; save_settings(); break;
        case PREFERENCES: preferences_dialog(); break;
        case NEW:
            if (confirm_discard()) {
                editor_.clear();
                first_row_ = first_column_ = 0;
            }
            break;
        case OPEN: do_open(); break;
        case SAVE: do_save(editor_.filename().empty()); break;
        case SAVE_AS: do_save(true); break;
        case EXIT:
            if (confirm_discard()) quit_ = true;
            break;
        case ABOUT: about(); break;
        case CHARACTER: character_dialog(); break;
        case PAGE_BREAK: editor_.page_break(); break;
        case PRINTER_SETUP: printer_dialog(); break;
        default: break;
    }
}

// Cancel discards the draft, including any check boxes changed by shortcuts.
void Screen::preferences_dialog() {
    auto draft = settings_.view;
    // Colors commits independently, even when the surrounding check boxes are cancelled.
    if (!ui::preferences_dialog(redraw(), draft, settings_.palette, [this] { save_settings(); })) return;
    if (draft == settings_.view) return;
    settings_.view = draft;
    save_settings();
}

// The same safe file replacement used for documents prevents partial preferences.
void Screen::save_settings() {
    try {
        if (settings_path_.empty()) throw std::runtime_error("No preferences file location is available");
        std::filesystem::create_directories(std::filesystem::path(settings_path_).parent_path());
        write_file(settings_path_, format_settings(settings_));
    } catch (const std::exception& error) {
        message(std::string("Cannot save preferences: ") + error.what());
    }
}

bool Screen::confirm_discard() {
    if (!editor_.modified()) return true;
    int choice = ui::ask(redraw(), "Electric Platen",
                         {"Save changes to " + base_name(editor_.filename()) + "?"}, {"Yes", "No", "Cancel"});
    if (choice == 0) return do_save(editor_.filename().empty());
    return choice == 1;
}

void Screen::do_open() {
    if (!confirm_discard()) return;
    auto path = ui::file_dialog(redraw(), "Open", "", nullptr, &last_folder_, starting_folder_);
    if (!path) return;
    try {
        std::string note = editor_.load(*path);
        first_row_ = first_column_ = 0;
        if (!note.empty()) ui::ask(redraw(), "Word file limitations", message_lines(note), {"OK"});
        message(editor_.style_notice().empty() ? "Opened " + base_name(*path) : editor_.style_notice());
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Open", message_lines(error.what()), {"OK"});
    }
}

bool Screen::do_save(bool ask_name) {
    // Save keeps the format; Save As starts with it and recognises DOC and TXT endings.
    std::string path = editor_.filename();
    Editor::FileFormat file_format = editor_.file_format();
    if (ask_name || path.empty()) {
        ui::FormatChoice choice{file_format == Editor::FileFormat::Word ? 0 : 1};
        auto chosen = ui::file_dialog(redraw(), "Save As", path, &choice, &last_folder_, starting_folder_);
        if (!chosen) return false;
        path = *chosen;
        file_format = choice.chosen == 0 ? Editor::FileFormat::Word : Editor::FileFormat::Text;
        if (path != editor_.filename() && std::filesystem::exists(path) &&
            ui::ask(redraw(), "Save As", {base_name(path) + " already exists.", "Replace it?"}, {"Yes", "No"}, 1) != 0)
            return false;
    }
    if (file_format == Editor::FileFormat::Word && editor_.word_save_blocked()) {
        // The core still enforces this rule for every caller and destination name.
        if (ui::ask(redraw(), "Save", {"This document contains content we cannot save in Word format.",
                    "Save as plain text instead?"}, {"Plain text", "Cancel"}, 1) != 0) return false;
        ui::FormatChoice choice{1};
        auto chosen = ui::file_dialog(redraw(), "Save As", path, &choice, &last_folder_, starting_folder_);
        if (!chosen) return false;
        path = *chosen;
        file_format = choice.chosen == 0 ? Editor::FileFormat::Word : Editor::FileFormat::Text;
        if (std::filesystem::exists(path) &&
            ui::ask(redraw(), "Save As", {base_name(path) + " already exists.", "Replace it?"},
                    {"Yes", "No"}, 1) != 0) return false;
    }
    try {
        std::string note = editor_.save(path, file_format, [this](const std::string& warning) {
            return ui::ask(redraw(), "Save", message_lines(warning), {"Save", "Cancel"}, 1) == 0;
        });
        message(note.empty() ? "Saved " + base_name(path) +
                                   (editor_.file_format() == Editor::FileFormat::Word ? " (Word document)" : " (text)")
                             : note);
        return true;
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Save", message_lines(error.what()), {"OK"});
        return false;
    }
}

void Screen::character_dialog() {
    using Field = CharacterField;
    struct LabelledField { Field field; const char* label; };
    const std::vector<LabelledField> fields = {
        {Field::Bold, "Bold"}, {Field::Italic, "Italic"}, {Field::Underline, "Underline"},
        {Field::DoubleUnderline, "Double underline"}, {Field::Strike, "Strikethrough"},
        {Field::SmallCapitals, "Small capitals"}, {Field::Capitals, "All capitals"}, {Field::Hidden, "Hidden"},
        {Field::Baseline, "Position"}, {Field::Font, "Font"}, {Field::Size, "Size"},
    };
    const FormatBytes format = editor_.current_format();
    auto index_of = [](const std::vector<int>& values, int wanted) {
        return static_cast<int>(std::find(values.begin(), values.end(), wanted) - values.begin());
    };

    // What the font and position options stand for, in the order shown. If the
    // text has a font or position not on the list, it is added at the end, so
    // that opening the dialog never loses it.
    const int current_font = character_value(format, Field::Font);
    std::vector<int> font_codes;
    for (const auto& font : printer_.fonts) font_codes.push_back(font.code);
    if (std::find(font_codes.begin(), font_codes.end(), current_font) == font_codes.end())
        font_codes.push_back(current_font);

    const int current_baseline = character_value(format, Field::Baseline);
    std::vector<int> baselines = {0, 6, -6};   // half points
    const bool custom_baseline = std::find(baselines.begin(), baselines.end(), current_baseline) == baselines.end();
    if (custom_baseline) baselines.push_back(current_baseline);

    std::vector<ui::ChoiceRow> rows;
    for (const auto& [field, label] : fields) {
        ui::ChoiceRow row{label, {"Off", "On"}, character_value(format, field)};
        if (field == Field::Capitals || field == Field::SmallCapitals) {
            row.exclusive_group = 1;   // only one kind of capitals at a time
        } else if (field == Field::Baseline) {
            row.options = {"Normal", "Superscript (+3 pt)", "Subscript (-3 pt)"};
            if (custom_baseline) row.options.push_back("Custom " + std::to_string(current_baseline) + " half points");
            row.chosen = index_of(baselines, current_baseline);
        } else if (field == Field::Font) {
            row.options.clear();
            for (int font_code : font_codes)
                row.options.push_back(font_label(printer_, character_change(format, Field::Font, font_code)));
            row.chosen = index_of(font_codes, current_font);
        } else if (field == Field::Size) {
            // Option 0 is 1 half point, option 1 is 2, and so on.
            row.options.clear();
            for (int half_points = 1; half_points <= 255; ++half_points)
                row.options.push_back(size_label(character_change(format, Field::Size, half_points)));
            row.chosen = std::clamp(character_value(format, Field::Size) - 1, 0, 254);
        }
        rows.push_back(std::move(row));
    }
    if (!ui::choice_dialog(redraw(), "Format Character", rows)) return;

    // Apply only what was changed, so a selection of mixed text keeps the rest.
    for (size_t row_index = 0; row_index < rows.size(); ++row_index) {
        if (!rows[row_index].changed) continue;
        const Field field = fields[row_index].field;
        int new_value = rows[row_index].chosen;
        if (field == Field::Font) new_value = font_codes[static_cast<size_t>(new_value)];
        if (field == Field::Baseline) new_value = baselines[static_cast<size_t>(new_value)];
        if (field == Field::Size) new_value += 1;
        editor_.format_character(field, new_value);
    }
    message("Character format applied; only changed fields affect the selection");
}

void Screen::printer_dialog() {
    try {
        std::vector<std::filesystem::path> paths;
        for (const auto& entry : std::filesystem::directory_iterator(printer_folder_))
            if (entry.is_regular_file() && entry.path().extension() == ".epf") paths.push_back(entry.path());
        std::sort(paths.begin(), paths.end());
        std::vector<PrinterDescription> printers;
        ui::ChoiceRow row{"Printer", {}, 0};
        for (const auto& path : paths) {
            printers.push_back(parse_printer(read_file(path.string())));
            row.options.push_back(printers.back().name);
            if (printers.back().name == printer_.name) row.chosen = static_cast<int>(printers.size() - 1);
        }
        if (printers.empty()) throw std::runtime_error("No printer font descriptions found");
        std::vector<ui::ChoiceRow> rows{row};
        if (ui::choice_dialog(redraw(), "Printer Setup", rows)) {
            printer_ = printers[static_cast<size_t>(rows[0].chosen)];
            message("Printer fonts: " + printer_.name);
        }
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Printer Setup", message_lines(error.what()), {"OK"});
    }
}

void Screen::about() {
    // The attribution line must stay: GPL section 7(b) term, see NOTICE.
    ui::ask(redraw(), "About Electric Platen",
            {"Electric Platen " EP_VERSION, "A word processor in the spirit of", "the DOS word processors of the 1980s.", "",
             "Original author: ZeroBaud", "Copyright (C) 2026 ZeroBaud", "",
             "Free software under the GNU GPL version 3 or later,", "with an attribution term: see NOTICE.",
             "There is NO WARRANTY."},
            {"OK"});
}

}  // namespace ep
