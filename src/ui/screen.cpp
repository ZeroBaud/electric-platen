#include "ui/screen.hpp"

#include <curses.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <stdexcept>
#include <vector>

#include "core/utf8.hpp"
#include "core/textio.hpp"

namespace ep {

namespace {

constexpr int kEsc = 27;

enum Command {
    // Working now
    NEW = 1, OPEN, SAVE, SAVE_AS, EXIT, ABOUT, PRINTER_SETUP,
    // Shown greyed out until they are built
    PRINT, PRINT_PREVIEW, UNDO, CUT, COPY, PASTE, SEARCH, REPLACE, PAGE_BREAK,
    CHARACTER, PARAGRAPH, MARGINS, SPELLING, WORD_COUNT, LAYOUT,
};

std::vector<ui::Menu> menus() {
    using ui::MenuItem;
    return {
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
            {"&Undo", UNDO, "Reverses the last change", false},
            {"", 0, ""},
            {"Cu&t", CUT, "Removes the selection to the scrap", false},
            {"&Copy", COPY, "Copies the selection to the scrap", false},
            {"&Paste", PASTE, "Inserts the scrap", false},
            {"", 0, ""},
            {"&Search...", SEARCH, "Finds text", false},
            {"&Replace...", REPLACE, "Finds and replaces text", false},
        }},
        {"&View", {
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
                               LabelPlace place, size_t first_column) {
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
                                           static_cast<size_t>(std::max(COLS - 2, 1)));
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

// Window geometry: rows 0-1 menu bar and ribbon, row 2 top border, text rows,
// bottom border, status bar, help line.
int text_top() { return 3; }
int text_height() { return std::max(LINES - 6, 1); }
int text_width() { return std::max(COLS - 2, 1); }

// The terminal attributes that come closest to a character's formatting.
int screen_attributes(const FormatBytes& char_format) {
    auto has = [&](CharacterField field) { return character_value(char_format, field) != 0; };
    ui::Pair pair = ui::TEXT;
    if (has_colors()) {
        switch (character_colour(char_format)) {
            case CharacterColour::Normal: break;
            case CharacterColour::Yellow: pair = ui::FORMAT_YELLOW; break;
            case CharacterColour::Green: pair = ui::FORMAT_GREEN; break;
            case CharacterColour::Red: pair = ui::FORMAT_RED; break;
            case CharacterColour::Cyan: pair = ui::FORMAT_CYAN; break;
            case CharacterColour::Black: pair = ui::FORMAT_BLACK; break;
            case CharacterColour::Magenta: pair = ui::FORMAT_MAGENTA; break;
        }
    }
    int attributes = ui::attribute(pair);
    if (has(CharacterField::Bold)) attributes |= A_BOLD;
    if (has(CharacterField::Italic)) {
#ifdef A_ITALIC
        attributes |= (termattrs() & A_ITALIC) ? A_ITALIC : (has_colors() ? A_NORMAL : A_UNDERLINE);
#else
        if (!has_colors()) attributes |= A_UNDERLINE;
#endif
    }
    if (has(CharacterField::Underline) || has(CharacterField::DoubleUnderline) ||
        (!has_colors() && has(CharacterField::Strike)))
        attributes |= A_UNDERLINE;
    // Without colour, keep the dim approximation for text the terminal can't draw.
    if (!has_colors() && (has(CharacterField::Hidden) || has(CharacterField::SmallCapitals) ||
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

Screen::Screen(std::string start_file, std::string printer_folder) :
    printer_folder_(std::move(printer_folder)), menu_bar_(menus()) {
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
            message(editor_.load(start_file));
            last_folder_ = std::filesystem::absolute(start_file).parent_path().string();
        } catch (const std::exception& error) {
            message(error.what());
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
    ui::init_theme();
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

void Screen::draw_base() {
    const Layout& layout = editor_.layout();
    const auto rows = rows_for(layout);
    const int height = text_height();
    const int width = text_width();

    // Keep the cursor's row and column inside the window.
    const size_t cursor_line = editor_.line();
    size_t cursor_row = 0;
    for (size_t row_index = 0; row_index < rows.size(); ++row_index)
        if (!rows[row_index].page_break && rows[row_index].index == cursor_line) { cursor_row = row_index; break; }
    if (cursor_row < first_row_) first_row_ = cursor_row;
    if (cursor_row >= first_row_ + static_cast<size_t>(height)) first_row_ = cursor_row - static_cast<size_t>(height) + 1;
    const size_t cursor_col = editor_.column() - 1;
    if (cursor_col < first_column_) first_column_ = cursor_col;
    if (cursor_col >= first_column_ + static_cast<size_t>(width) - 1)
        first_column_ = cursor_col - static_cast<size_t>(width) + 2;

    // Menu bar and ribbon.
    menu_bar_.draw();
    ui::fill(1, 0, 1, COLS, ui::MENU);
    attrset(ui::attribute(ui::MENU));
    const FormatBytes current_format = editor_.current_format();
    ui::text(1, 1, "Font:[" + font_label(printer_, current_format) + "] " + size_label(current_format),
             COLS >= 36 ? COLS - 14 : COLS - 2);
    if (COLS >= 36) {
        // Bold, italic and underline indicators at the right, lit when on.
        const CharacterField fields[] = {CharacterField::Bold, CharacterField::Italic, CharacterField::Underline};
        const char* labels[] = {"Bld", "Ital", "Ul"};
        const int columns_from_right[] = {12, 8, 3};
        for (int indicator = 0; indicator < 3; ++indicator) {
            bool is_on = character_value(current_format, fields[indicator]);
            if (fields[indicator] == CharacterField::Underline)
                is_on = is_on || character_value(current_format, CharacterField::DoubleUnderline);
            attrset(ui::attribute(ui::MENU) | (is_on ? A_REVERSE | A_BOLD : A_DIM));
            ui::text(1, COLS - columns_from_right[indicator], labels[indicator]);
        }
    }

    // Document window.
    std::string title = base_name(editor_.filename()) + (editor_.modified() ? " *" : "");
    ui::box(2, 0, height + 2, COLS, ui::FRAME, title);
    const auto& document = editor_.document();
    const size_t page_width = static_cast<size_t>(editor_.page().columns);
    // Rules have no formatting of their own; the colour says which kind it is.
    constexpr char32_t kSingleLine = U'\u2500'; // CP437 horizontal line for page breaks
    constexpr char32_t kDoubleLine = U'\u2550'; // CP437 double line for section breaks
    // Clip page coordinates to the visible window without changing selection attributes.
    auto draw_rule = [&](int window_row, const std::u32string& rule, int attributes) {
        attrset(attributes);
        if (first_column_ < rule.size())
            ui::text(text_top() + window_row, 1, to_utf8(rule.substr(first_column_)), width);
    };
    for (int window_row = 0; window_row < height && first_row_ + static_cast<size_t>(window_row) < rows.size();
         ++window_row) {
        const Row& row = rows[first_row_ + static_cast<size_t>(window_row)];
        if (row.page_break) {
            draw_rule(window_row,
                      rule_with_label(kSingleLine, "page " + std::to_string(row.index), page_width,
                                      LabelPlace::Right, first_column_),
                      ui::attribute(ui::BREAK));
            continue;
        }
        const Line& line = layout.lines()[row.index];
        std::u32string line_text = document[line.paragraph].substr(line.start, line.length);
        if (!line_text.empty() && is_break(line_text[0])) {
            const Position position{line.paragraph, line.start};
            const int selected = editor_.selected(position) ? A_REVERSE : A_NORMAL;
            if (is_section_break(line_text[0]))
                draw_rule(window_row,
                          rule_with_label(kDoubleLine, section_label(document.section_after(position)), page_width,
                                          LabelPlace::Middle, first_column_),
                          ui::attribute(ui::SECTION_BREAK) | selected);
            else
                draw_rule(window_row,
                          rule_with_label(kSingleLine, "page break", page_width, LabelPlace::Right, first_column_),
                          ui::attribute(ui::USER_BREAK) | selected);
            continue;
        }
        // Drawn one character at a time, as each can have its own formatting.
        for (size_t char_index = first_column_;
             char_index < line_text.size() && char_index - first_column_ < static_cast<size_t>(width); ++char_index) {
            const Position position{line.paragraph, line.start + char_index};
            const FormatBytes& char_format = document.char_format(position.paragraph, position.offset);
            int attributes = screen_attributes(char_format);
            if (editor_.selected(position)) attributes |= A_REVERSE;
            attrset(attributes);
            const char32_t symbol = display_char(line_text[char_index], is_field(char_format));
            const char32_t shown_char = with_capitals(symbol, char_format);
            ui::text(text_top() + window_row, 1 + static_cast<int>(char_index - first_column_),
                     to_utf8(std::u32string(1, shown_char)), 1);
        }
        // A selected paragraph mark shows as a reversed blank after the text.
        if (line.last && editor_.selected({line.paragraph, document[line.paragraph].size()}) &&
            line_text.size() >= first_column_ && line_text.size() - first_column_ < static_cast<size_t>(width)) {
            attrset(ui::attribute(ui::TEXT) | A_REVERSE);
            mvaddch(text_top() + window_row, 1 + static_cast<int>(line_text.size() - first_column_), ' ');
        }
    }

    // Scroll bars: right border (vertical) and bottom border (horizontal).
    attrset(ui::attribute(ui::FRAME));
    if (height >= 3) {
        int track = height - 2;
        mvaddch(text_top(), COLS - 1, ACS_UARROW);
        mvaddch(text_top() + height - 1, COLS - 1, ACS_DARROW);
        mvvline(text_top() + 1, COLS - 1, ACS_CKBOARD, track);
        size_t total = std::max<size_t>(rows.size(), 1);
        int thumb = static_cast<int>(cursor_row * static_cast<size_t>(track) / total);
        mvaddch(text_top() + 1 + std::min(thumb, track - 1), COLS - 1, ' ' | A_REVERSE);
    }
    if (COLS >= 6) {
        int bar_row = text_top() + height;
        int track = COLS - 4;
        mvaddch(bar_row, 1, ACS_LARROW);
        mvaddch(bar_row, COLS - 2, ACS_RARROW);
        mvhline(bar_row, 2, ACS_CKBOARD, track);
        size_t span = std::max(page_width, static_cast<size_t>(1));
        int thumb = static_cast<int>(std::min(cursor_col, span) * static_cast<size_t>(track) / (span + 1));
        mvaddch(bar_row, 2 + std::min(thumb, track - 1), ' ' | A_REVERSE);
    }

    // Status bar and help line.
    ui::fill(LINES - 2, 0, 2, COLS, ui::STATUS);
    attrset(ui::attribute(ui::STATUS));
    std::string position_text = "Pg" + std::to_string(editor_.page_number()) + " Li" + std::to_string(editor_.line_on_page()) +
                        " Co" + std::to_string(editor_.column());
    ui::text(LINES - 2, 0, position_text);
    const std::string program = COLS >= 60 ? "Electric Platen" : "EP";
    if (COLS > 40) ui::text(LINES - 2, (COLS - 10) / 2, "<F1=Help>");
    ui::text(LINES - 2, std::max(COLS - ui::width_of(program) - 1, ui::width_of(position_text) + 1), program);
    std::string help = !help_override_.empty() ? help_override_
                     : !message_.empty()       ? message_
                                               : "Esc or F10 for menus. Alt+letter opens a menu.";
    ui::text(LINES - 1, 0, help, COLS);
    attrset(A_NORMAL);
}

void Screen::draw() {
    draw_base();
    const auto rows = rows_for(editor_.layout());
    size_t cursor_row = 0;
    for (size_t row_index = 0; row_index < rows.size(); ++row_index)
        if (!rows[row_index].page_break && rows[row_index].index == editor_.line()) { cursor_row = row_index; break; }
    curs_set(1);
    move(text_top() + static_cast<int>(cursor_row - first_row_), 1 + static_cast<int>(editor_.column() - 1 - first_column_));
    refresh();
}

void Screen::handle_key(int status, wint_t key) {
    message_.clear();
    const size_t screen_rows = static_cast<size_t>(std::max(text_height() - 1, 1));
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
    // Shortcut keys for formatting. Italic is Ctrl+T because a terminal sends
    // the same code for Ctrl+I as for Tab.
    struct FormattingKey { wint_t key; CharacterField field; };
    // Ctrl+letter arrives as the letter's place in the alphabet: Ctrl+B is 2.
    const FormattingKey formatting_keys[] = {
        {L'B' - L'@', CharacterField::Bold}, {L'T' - L'@', CharacterField::Italic},
        {L'U' - L'@', CharacterField::Underline}, {L'D' - L'@', CharacterField::DoubleUnderline},
        {L'K' - L'@', CharacterField::Strike},
    };
    for (const auto& shortcut : formatting_keys) {
        if (key == shortcut.key) {
            editor_.toggle_character(shortcut.field);
            return;
        }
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
    int id = menu_bar_.run(menu, [this] { help_override_.clear(); draw_base(); },
                       [this](const std::string& help_text) {
                           attrset(ui::attribute(ui::STATUS));
                           mvhline(LINES - 1, 0, ' ', COLS);
                           ui::text(LINES - 1, 0, help_text, COLS);
                           attrset(A_NORMAL);
                       });
    if (id) command(id);
}

void Screen::command(int id) {
    switch (id) {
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

bool Screen::confirm_discard() {
    if (!editor_.modified()) return true;
    int choice = ui::ask(redraw(), "Electric Platen",
                         {"Save changes to " + base_name(editor_.filename()) + "?"}, {"Yes", "No", "Cancel"});
    if (choice == 0) return do_save(editor_.filename().empty());
    return choice == 1;
}

void Screen::do_open() {
    if (!confirm_discard()) return;
    auto path = ui::file_dialog(redraw(), "Open", "", true, nullptr, &last_folder_, starting_folder_);
    if (!path) return;
    try {
        std::string note = editor_.load(*path);
        first_row_ = first_column_ = 0;
        message(note.empty() ? "Opened " + base_name(*path) : note);
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Open", {error.what()}, {"OK"});
    }
}

bool Screen::do_save(bool ask_name) {
    // Save keeps the document's format; Save As offers a choice, suggested by
    // the name (.DOC is a Word document, anything else plain text).
    std::string path = editor_.filename();
    Editor::FileFormat file_format = editor_.file_format();
    if (ask_name || path.empty()) {
        ui::FormatChoice choice{{"Word document", "Plain text"}, file_format == Editor::FileFormat::Word ? 0 : 1,
                                [](const std::string& name) {
                                    return Editor::file_format_for(name) == Editor::FileFormat::Word ? 0 : 1;
                                }};
        auto chosen = ui::file_dialog(redraw(), "Save As", path, false, &choice, &last_folder_, starting_folder_);
        if (!chosen) return false;
        path = *chosen;
        file_format = choice.chosen == 0 ? Editor::FileFormat::Word : Editor::FileFormat::Text;
        if (path != editor_.filename() && std::filesystem::exists(path) &&
            ui::ask(redraw(), "Save As", {base_name(path) + " already exists.", "Replace it?"}, {"Yes", "No"}, 1) != 0)
            return false;
    }
    try {
        std::string note = editor_.save(path, file_format);
        message(note.empty() ? "Saved " + base_name(path) +
                                   (editor_.file_format() == Editor::FileFormat::Word ? " (Word document)" : " (text)")
                             : note);
        return true;
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Save", {error.what()}, {"OK"});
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
        ui::ask(redraw(), "Printer Setup", {error.what()}, {"OK"});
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
