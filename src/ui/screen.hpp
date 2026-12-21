#pragma once
// The editor screen in the style of Word 5.5: menu bar, ribbon, blue document
// window with title and scroll bars, status bar and help line.
#include <cwchar>
#include <string>

#include "core/editor.hpp"
#include "ui/tui.hpp"

namespace ep {

class Screen {
public:
    explicit Screen(std::string start_file);
    int run();

private:
    void draw_base();            // everything except placing the cursor
    void draw();                 // draw_base, cursor, refresh
    void handle_key(int status, wint_t key);
    void open_menu(int menu);    // -1: just highlight the bar
    void command(int id);
    bool confirm_discard();      // true if it's fine to lose unsaved edits
    void do_open();
    bool do_save(bool ask_name); // true if saved
    void about();
    void message(const std::string& text) { message_ = text; }
    ui::Redraw redraw() { return [this] { draw_base(); }; }

    Editor ed_;
    ui::MenuBar menu_;
    size_t top_ = 0;     // first window row shown (rows include page-break lines)
    size_t left_ = 0;    // first column shown, for windows narrower than a line
    std::string message_;
    std::string help_override_;   // help line while a menu is open
    bool quit_ = false;
};

}  // namespace ep
