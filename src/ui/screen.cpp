#include "ui/screen.hpp"

#include <curses.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <stdexcept>
#include <vector>

#include "core/utf8.hpp"

namespace ep {

namespace {

constexpr int kEsc = 27;

enum Command {
    // Working now
    NEW = 1, OPEN, SAVE, SAVE_AS, EXIT, ABOUT,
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
            {"&Page Break", PAGE_BREAK, "Starts a new page here", false},
        }},
        {"F&ormat", {
            {"&Character...", CHARACTER, "Font, size, bold, italic, underline", false},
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

struct Row {
    bool page_break;
    size_t index;  // line index, or the page number that starts here
};

std::vector<Row> rows_for(const Layout& layout) {
    std::vector<Row> rows;
    const auto& lines = layout.lines();
    rows.reserve(lines.size() + lines.size() / 40 + 1);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0 && layout.line_on_page(i) == 1) rows.push_back({true, layout.page_of(i)});
        rows.push_back({false, i});
    }
    return rows;
}

std::string base_name(const std::string& path) {
    return path.empty() ? "(Untitled)" : std::filesystem::path(path).filename().string();
}

// Window geometry: rows 0-1 menu bar and ribbon, row 2 top border, text rows,
// bottom border, status bar, help line.
int text_top() { return 3; }
int text_height() { return std::max(LINES - 6, 1); }
int text_width() { return std::max(COLS - 2, 1); }

}  // namespace

Screen::Screen(std::string start_file) : menu_(menus()) {
    if (start_file.empty()) return;
    if (std::filesystem::exists(start_file)) {
        try {
            message(ed_.load(start_file));
        } catch (const std::exception& e) {
            message(e.what());
        }
    } else {
        ed_.set_filename(start_file);  // created on first save
        message("New file " + base_name(start_file));
    }
}

int Screen::run() {
    set_escdelay(25);
    initscr();
    ui::init_theme();
    raw();     // Ctrl-S and Ctrl-Q reach the editor instead of freezing the screen
    noecho();
    keypad(stdscr, TRUE);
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
    const Layout& layout = ed_.layout();
    const auto rows = rows_for(layout);
    const int height = text_height();
    const int width = text_width();

    // Keep the cursor's row and column inside the window.
    const size_t cursor_line = ed_.line();
    size_t cursor_row = 0;
    for (size_t r = 0; r < rows.size(); ++r)
        if (!rows[r].page_break && rows[r].index == cursor_line) { cursor_row = r; break; }
    if (cursor_row < top_) top_ = cursor_row;
    if (cursor_row >= top_ + static_cast<size_t>(height)) top_ = cursor_row - static_cast<size_t>(height) + 1;
    const size_t cursor_col = ed_.column() - 1;
    if (cursor_col < left_) left_ = cursor_col;
    if (cursor_col >= left_ + static_cast<size_t>(width) - 1) left_ = cursor_col - static_cast<size_t>(width) + 2;

    // Menu bar and ribbon.
    menu_.draw();
    ui::fill(1, 0, 1, COLS, ui::MENU);
    attrset(ui::attr(ui::MENU));
    ui::text(1, 1, "Style:[Normal]  Font:[Pica 10 cpi]", COLS - 14);
    attrset(ui::attr(ui::MENU) | A_DIM);   // dim until character styles are built
    if (COLS > 50) ui::text(1, COLS - 12, "Bld Ital Ul");

    // Document window.
    std::string title = base_name(ed_.filename()) + (ed_.modified() ? " *" : "");
    ui::box(2, 0, height + 2, COLS, ui::FRAME, title);
    const auto& doc = ed_.document();
    const size_t page_width = static_cast<size_t>(ed_.page().columns);
    for (int y = 0; y < height && top_ + static_cast<size_t>(y) < rows.size(); ++y) {
        const Row& row = rows[top_ + static_cast<size_t>(y)];
        if (row.page_break) {
            std::string label = " page " + std::to_string(row.index) + " ";
            std::string rule(std::max(page_width, label.size() + 3), '-');
            rule.replace(rule.size() - label.size() - 3, label.size(), label);
            attrset(ui::attr(ui::BREAK));
            if (left_ < rule.size()) ui::text(text_top() + y, 1, rule.substr(left_), width);
            continue;
        }
        const Line& line = layout.lines()[row.index];
        std::u32string t = doc[line.para].substr(line.start, line.length);
        for (size_t i = 0; i < t.size(); ++i)
            t[i] = display_char(t[i], is_special(doc.char_props(line.para, line.start + i)));
        attrset(ui::attr(ui::TEXT));
        if (left_ < t.size()) ui::text(text_top() + y, 1, to_utf8(t.substr(left_)), width);
    }

    // Scroll bars: right border (vertical) and bottom border (horizontal).
    attrset(ui::attr(ui::FRAME));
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
        int y = text_top() + height;
        int track = COLS - 4;
        mvaddch(y, 1, ACS_LARROW);
        mvaddch(y, COLS - 2, ACS_RARROW);
        mvhline(y, 2, ACS_CKBOARD, track);
        size_t span = std::max(page_width, static_cast<size_t>(1));
        int thumb = static_cast<int>(std::min(cursor_col, span) * static_cast<size_t>(track) / (span + 1));
        mvaddch(y, 2 + std::min(thumb, track - 1), ' ' | A_REVERSE);
    }

    // Status bar and help line.
    ui::fill(LINES - 2, 0, 2, COLS, ui::STATUS);
    attrset(ui::attr(ui::STATUS));
    std::string where = "Pg" + std::to_string(ed_.page_number()) + " Li" + std::to_string(ed_.line_on_page()) +
                        " Co" + std::to_string(ed_.column());
    ui::text(LINES - 2, 0, where);
    const std::string program = COLS >= 60 ? "Electric Platen" : "EP";
    if (COLS > 40) ui::text(LINES - 2, (COLS - 10) / 2, "<F1=Help>");
    ui::text(LINES - 2, std::max(COLS - ui::width_of(program) - 1, ui::width_of(where) + 1), program);
    std::string help = !help_override_.empty() ? help_override_
                     : !message_.empty()       ? message_
                                               : "Esc or F10 for menus. Alt+letter opens a menu.";
    ui::text(LINES - 1, 0, help, COLS);
    attrset(A_NORMAL);
}

void Screen::draw() {
    draw_base();
    const auto rows = rows_for(ed_.layout());
    size_t cursor_row = 0;
    for (size_t r = 0; r < rows.size(); ++r)
        if (!rows[r].page_break && rows[r].index == ed_.line()) { cursor_row = r; break; }
    curs_set(1);
    move(text_top() + static_cast<int>(cursor_row - top_), 1 + static_cast<int>(ed_.column() - 1 - left_));
    refresh();
}

void Screen::handle_key(int status, wint_t key) {
    message_.clear();
    const size_t screen_rows = static_cast<size_t>(std::max(text_height() - 1, 1));
    if (status == KEY_CODE_YES) {
        switch (key) {
            case KEY_LEFT: ed_.left(); break;
            case KEY_RIGHT: ed_.right(); break;
            case KEY_UP: ed_.up(); break;
            case KEY_DOWN: ed_.down(); break;
            case KEY_HOME: ed_.line_start(); break;
            case KEY_END: ed_.line_end(); break;
            case KEY_PPAGE: ed_.page_up(screen_rows); break;
            case KEY_NPAGE: ed_.page_down(screen_rows); break;
            case KEY_BACKSPACE: ed_.backspace(); break;
            case KEY_DC: ed_.del(); break;
            case KEY_ENTER: ed_.enter(); break;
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
            wint_t next = 0;
            int s = get_wch(&next);
            timeout(-1);
            int m = (s == OK) ? menu_.menu_for_key(static_cast<wchar_t>(next)) : -1;
            if (s == OK && m < 0 && next >= 32) {
                beep();   // Alt plus a letter no menu uses
                break;
            }
            open_menu(m);
            break;
        }
        case L'\r':
        case L'\n': ed_.enter(); break;
        case 127:
        case 8: ed_.backspace(); break;
        case L'\t': ed_.type(U"    "); break;  // real tabs come with paragraph formatting
        default:
            if (key >= 32) ed_.type(static_cast<char32_t>(key));
            break;
    }
}

void Screen::open_menu(int menu) {
    int id = menu_.run(menu, [this] { help_override_.clear(); draw_base(); },
                       [this](const std::string& h) {
                           attrset(ui::attr(ui::STATUS));
                           mvhline(LINES - 1, 0, ' ', COLS);
                           ui::text(LINES - 1, 0, h, COLS);
                           attrset(A_NORMAL);
                       });
    if (id) command(id);
}

void Screen::command(int id) {
    switch (id) {
        case NEW:
            if (confirm_discard()) {
                ed_.clear();
                top_ = left_ = 0;
            }
            break;
        case OPEN: do_open(); break;
        case SAVE: do_save(ed_.filename().empty()); break;
        case SAVE_AS: do_save(true); break;
        case EXIT:
            if (confirm_discard()) quit_ = true;
            break;
        case ABOUT: about(); break;
        default: break;
    }
}

bool Screen::confirm_discard() {
    if (!ed_.modified()) return true;
    int choice = ui::ask(redraw(), "Electric Platen",
                         {"Save changes to " + base_name(ed_.filename()) + "?"}, {"Yes", "No", "Cancel"});
    if (choice == 0) return do_save(ed_.filename().empty());
    return choice == 1;
}

void Screen::do_open() {
    if (!confirm_discard()) return;
    auto path = ui::file_dialog(redraw(), "Open", "", true);
    if (!path) return;
    try {
        std::string note = ed_.load(*path);
        top_ = left_ = 0;
        message(note.empty() ? "Opened " + base_name(*path) : note);
    } catch (const std::exception& e) {
        ui::ask(redraw(), "Open", {e.what()}, {"OK"});
    }
}

bool Screen::do_save(bool ask_name) {
    // Save keeps the document's format; Save As offers a choice, suggested by
    // the name (.DOC is a Word document, anything else plain text).
    std::string path = ed_.filename();
    Editor::Format format = ed_.format();
    if (ask_name || path.empty()) {
        ui::FormatChoice choice{{"Word document", "Plain text"}, format == Editor::Format::Word ? 0 : 1,
                                [](const std::string& name) { return Editor::format_for(name) == Editor::Format::Word ? 0 : 1; }};
        auto chosen = ui::file_dialog(redraw(), "Save As", path, false, &choice);
        if (!chosen) return false;
        path = *chosen;
        format = choice.chosen == 0 ? Editor::Format::Word : Editor::Format::Text;
        if (path != ed_.filename() && std::filesystem::exists(path) &&
            ui::ask(redraw(), "Save As", {base_name(path) + " already exists.", "Replace it?"}, {"Yes", "No"}, 1) != 0)
            return false;
    }
    try {
        std::string note = ed_.save(path, format);
        message(note.empty() ? "Saved " + base_name(path) +
                                   (ed_.format() == Editor::Format::Word ? " (Word document)" : " (text)")
                             : note);
        return true;
    } catch (const std::exception& e) {
        ui::ask(redraw(), "Save", {e.what()}, {"OK"});
        return false;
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
