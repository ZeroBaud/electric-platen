#pragma once
// Text-mode user interface pieces in the style of Word 5.5: colours, boxes,
// the menu bar with pull-down menus, and dialog boxes. ncurses only; no
// editor knowledge here.
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ep::ui {

// Colour pairs. On a terminal without colour they fall back to plain
// attributes (see attr()).
enum Pair : short {
    MENU = 1,       // menu bar and pull-downs: black on white
    MENU_SEL,       // highlighted menu item: white on black
    MENU_KEY,       // a menu's hot letter
    TEXT,           // document window: white on blue
    FRAME,          // window border and title: white on blue, bold
    BREAK,          // page-break line: cyan on blue
    STATUS,         // status bar, help line and ribbon: black on cyan
    DIALOG,         // dialog box: black on white
    FIELD,          // text field in a dialog: white on blue
    BUTTON_SEL,     // focused button or list item: white on black
};

void init_theme();
int attr(Pair p);   // the attribute to use for a pair

// Draw helpers. Text is UTF-8.
void fill(int y, int x, int h, int w, Pair p);
void box(int y, int x, int h, int w, Pair p, const std::string& title = "");
void text(int y, int x, const std::string& utf8, int max_width = -1);
int width_of(const std::string& utf8);

// --- Menus -------------------------------------------------------------------

struct MenuItem {
    std::string label;      // "&Open..." marks the hot letter with &
    int command = 0;        // 0 = separator line
    std::string help;       // shown on the help line
    bool enabled = true;
};

struct Menu {
    std::string title;      // "&File"
    std::vector<MenuItem> items;
};

// The menu bar on row 0. run() lets the user pick a command: opening menu
// `start` (or just highlighting the bar when start is -1). Returns the chosen
// command, or 0 if cancelled. `redraw` repaints the screen under the menus;
// `help` shows a line of help text.
class MenuBar {
public:
    explicit MenuBar(std::vector<Menu> menus) : menus_(std::move(menus)) {}
    void draw(int highlighted = -1) const;
    int run(int start, const std::function<void()>& redraw, const std::function<void(const std::string&)>& help);
    int menu_for_key(wchar_t letter) const;   // Alt+letter -> menu index, or -1

private:
    int pull_down(int menu, int& item, const std::function<void()>& redraw,
                  const std::function<void(const std::string&)>& help, int& move);
    int x_of(int menu) const;
    std::vector<Menu> menus_;
};

// --- Dialogs -----------------------------------------------------------------

using Redraw = std::function<void()>;

// Buttons in a row; returns the chosen index, or -1 on Esc.
int ask(const Redraw& redraw, const std::string& title, const std::vector<std::string>& lines,
        const std::vector<std::string>& buttons, int focus = 0);

// A choice of file format shown in the dialog (Save As). `suggest` picks an
// option from the typed name until the user sets one by hand.
struct FormatChoice {
    std::vector<std::string> options;
    int chosen = 0;
    std::function<int(const std::string&)> suggest;
};

// File name with a list of files and folders in the field's folder (Open), or
// a plain field (Save As), optionally with a format choice. Returns the path,
// or nothing on Cancel; the chosen format is left in `format`.
std::optional<std::string> file_dialog(const Redraw& redraw, const std::string& title,
                                       const std::string& initial, bool with_list,
                                       FormatChoice* format = nullptr);

}  // namespace ep::ui
