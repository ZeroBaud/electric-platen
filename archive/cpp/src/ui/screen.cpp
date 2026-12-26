// The editor screen: starting up, the main loop and what each key does.
#include "ui/screen_parts.hpp"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <filesystem>

#include "core/file_browser.hpp"
#include "core/splash.hpp"
#include "core/textio.hpp"
#include "core/utf8.hpp"

namespace ep {

Screen::Screen(std::string start_file, std::string printer_folder, const std::string& program_path) :
    printer_folder_(std::move(printer_folder)), menu_bar_(menus(settings_.view, editor_)) {
    try {
        settings_path_ = settings_path(program_path);
        editor_.set_normal_sheet_path((std::filesystem::path(settings_path_).parent_path() / "NORMAL.STY").string());
        if (std::filesystem::exists(settings_path_)) settings_ = parse_settings(read_file(settings_path_));
    } catch (const std::exception& error) {
        message(std::string("Preferences: ") + error.what());
    }
    if (settings_.view.layout) editor_.view_width(1);
    named_start_file_ = !start_file.empty();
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
    if (!settings_.printer.empty() && settings_.printer != printer_.name) {
        bool found = false;
        std::error_code unreadable;
        for (const auto& entry : std::filesystem::directory_iterator(printer_folder_, unreadable)) {
            if (found || entry.path().extension() != ".epf") continue;
            try { // A damaged description of another printer must not get in the way.
                auto known = parse_printer(read_file(entry.path().string()));
                found = known.name == settings_.printer;
                if (found) printer_ = std::move(known);
            } catch (const std::exception&) {}
        }
        if (!found) message("Printer " + settings_.printer + " isn't in the printers folder; using " + printer_.name);
    }
    apply_line_breaks();
    if (start_file.empty()) return;
    if (std::filesystem::exists(start_file)) {
        try {
            startup_warning_ = editor_.load(start_file);
            if (!editor_.style_notice().empty()) message(editor_.style_notice());
            last_folder_ = containing_folder(full_path(start_file)).string();
        } catch (const std::exception& error) {
            startup_warning_ = error.what();
        }
    } else {
        editor_.set_filename(start_file);  // created on first save
        last_folder_ = containing_folder(full_path(start_file)).string();
        message("New file " + base_name(start_file));
    }
}

int Screen::run() {
#ifdef NCURSES_VERSION
    set_escdelay(25);
#endif
    ui::MouseTerminalExit terminal_exit;
    initscr();
    ui::init_theme(settings_.palette);
    if (!settings_.unknown_scheme.empty()) message_ = "Unknown colour scheme: " + settings_.unknown_scheme + "; using Platen";
    raw();     // Ctrl-S and Ctrl-Q reach the editor instead of freezing the screen
    noecho();
    keypad(stdscr, TRUE);
    ui::MouseSession mouse_session(settings_.view.mouse);
#ifdef NCURSES_VERSION
    // xterm's Shift+vertical arrows are not standard terminfo cursor keys.
    define_key("\033[1;2A", KEY_SR);
    define_key("\033[1;2B", KEY_SF);
    define_key("\033[1;2C", KEY_SRIGHT);
    define_key("\033[1;2D", KEY_SLEFT);
    define_key("\033[1;2H", KEY_SHOME);
    define_key("\033[1;2F", KEY_SEND);
#endif
    if (show_splash(settings_.view.splash_screen, named_start_file_, true, true))
        ui::splash(settings_.palette, EP_VERSION, true);
    if (!startup_warning_.empty())
        ui::ask(redraw(), "Open", message_lines(startup_warning_), {"OK"});
    ui::warm_memory();
    while (!quit_) {
        draw();
        if (settle_while_idle()) continue; // Something changed: draw it.
        wint_t key = 0;
        if (edge_drag_) timeout(60);
        int status = get_wch(&key);
        if (status == ERR) {
            if (edge_drag_) { const auto event = *edge_drag_; handle_mouse(event); }
            continue;
        }
        if (!settings_.view.layout) show_key_first(status, key);
        handle_key(status, key);
        // Take in everything typed meanwhile before drawing: the PC keyboard
        // buffer holds only 15 keys, and a slow computer must not lose any.
        // Holding a key down still shows progress, as each round is limited.
        constexpr int most_keys = 16;
        for (int taken = 1; taken < most_keys && !quit_; ++taken) {
            nodelay(stdscr, TRUE);
            const int waiting = get_wch(&key);
            nodelay(stdscr, FALSE);
            if (waiting == ERR) break;
            handle_key(waiting, key);
        }
    }
#if defined(__DJGPP__)
    // DOS leaves the last picture standing, which would now show in other colours.
    attrset(A_NORMAL);
    clear();
    refresh();
#endif
    ui::enable_mouse(false);
    ui::restore_screen_colors();
    endwin();
    return 0;
}

// Keep screen dimensions out of the editor and avoid duplicated row arithmetic.
ui::ViewGeometry Screen::geometry() const {
    if (column_geometry_) return *column_geometry_;
    const auto& layout = editor_.layout();
    if (!settings_.view.layout) return ui::view_geometry(settings_.view, LINES, COLS, layout.widest_columns(), 0, 0, layout.overflow());
    const int columns = layout.text_columns() + 4;
    const auto sheet = layout.sheet_span(0); // The first page decides where all of them stand.
    return ui::view_geometry(settings_.view, LINES, COLS, columns, -sheet.left, std::max(0, sheet.end - columns));
}

void Screen::draw_behind() {
    // What is on the screen can stay, unless the hidden menu bar now needs its row.
    if (!settings_.view.menu) screen_valid_ = false;
    if (settings_.view.layout) draw_layout();
    else if (mouse_viewport_) draw_mouse_draft();
    else draw_base();
    // Whatever asked for this draws over it next.
    screen_valid_ = false;
}

bool Screen::settle_while_idle() {
    const Layout& layout = editor_.layout();
    // Each step takes a few hundredths of a second on a 386.
    constexpr size_t lines_at_a_time = 60, moves_at_a_time = 60;
    if (settings_.view.layout) {
        auto& pages = editor_.page_view();
        const size_t known_pages = pages.known_pages();
        const size_t wrapped_revision = layout.revision();
        nodelay(stdscr, TRUE);
        wint_t key = 0;
        bool fields_ready = false;
        while (!pages.settled(layout) || !fields_ready) {
            const int waiting = get_wch(&key);
            if (waiting != ERR) {
                nodelay(stdscr, FALSE);
                handle_key(waiting, key);
                return true;
            }
            if (!pages.settled(layout)) pages.settle_some(editor_.document(), layout);
            else fields_ready = editor_.settle_page_fields(lines_at_a_time);
        }
        nodelay(stdscr, FALSE);
        if (pages.known_pages() != known_pages || layout.revision() != wrapped_revision) return true;
    }
    const bool was_settled = layout.settled();
    if (was_settled && editor_.prepare_typing(moves_at_a_time)) return false;
    nodelay(stdscr, TRUE);
    wint_t key = 0;
    int waiting = ERR;
    // Page numbers first, since they show; then what makes the next key quick.
    while ((waiting = get_wch(&key)) == ERR) {
        if (!layout.settled()) layout.settle_some(lines_at_a_time);
        else if (editor_.prepare_typing(moves_at_a_time)) break;
    }
    nodelay(stdscr, FALSE);
    if (waiting == ERR) return !was_settled; // Getting ready for typing changes nothing on the screen.
    // Somebody typed: that goes first, and the rest is done in the next pause.
    if (!settings_.view.layout) show_key_first(waiting, key);
    handle_key(waiting, key);
    return true;
}

void Screen::draw() {
    if (settings_.view.layout) {
        editor_.view_width(1);
        draw_layout();
    } else if (mouse_viewport_) draw_mouse_draft();
    else draw_base();
    screen_valid_ = true;
    move_to_cursor();
    refresh();
}

// Put the screen's cursor where the text cursor is, in either view.
void Screen::move_to_cursor() {
    const auto view = geometry();
    if (settings_.view.layout) {
        const auto place = editor_.page_view().locate(editor_.cursor(), editor_.document(), editor_.layout());
        if (place.row < first_row_ || place.row >= first_row_+view.text_height ||
            place.left+editor_.column()-1 < first_column_ || place.left+editor_.column()-1 >= first_column_+view.text_width) {
            curs_set(0); return;
        }
        curs_set(1);
        move(view.text_top + static_cast<int>(place.row - first_row_),
             view.text_left + place.left + static_cast<int>(editor_.column() - 1) - static_cast<int>(first_column_));
        return;
    }
    const size_t row = editor_.layout().row_of(editor_.line());
    if (row < first_row_ || row >= first_row_+view.text_height || editor_.column()-1 < first_column_ ||
        editor_.column()-1 >= first_column_+view.text_width) { curs_set(0); return; }
    curs_set(1);
    move(view.text_top + static_cast<int>(row - first_row_),
         view.text_left + static_cast<int>(editor_.column() - 1 - first_column_));
}

void Screen::handle_key(int status, wint_t key) {
    if (status == KEY_CODE_YES && key == KEY_MOUSE) {
        if (auto event = ui::read_mouse()) handle_mouse(*event);
        return;
    }
    mouse_selecting_ = false;
    if (edge_drag_) { edge_drag_.reset(); timeout(-1); }
    mouse_viewport_ = false;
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
            if (next_status == KEY_CODE_YES) ungetch(static_cast<int>(next_key));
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
        case L'\t': editor_.type(U'\t'); break;
        default:
            if (key >= 32) editor_.type(static_cast<char32_t>(key));
            break;
    }
}
}  // namespace ep
