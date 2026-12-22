#pragma once
// Text-mode user interface pieces in the style of Word 5.5: colours, boxes,
// the menu bar with pull-down menus, and dialog boxes. ncurses only; no
// editor knowledge here.
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/settings.hpp"

namespace ep::ui {

// Colour pairs. On a terminal without colour they fall back to plain
// attributes (see attr()).
enum Pair : short {
    MENU = 1,       // menu bar and pull-downs: black on white
    MENU_SEL,       // highlighted menu item: white on black
    MENU_KEY,       // a menu's hot letter
    TEXT,           // document window: white on blue
    FRAME,          // window border and title: white on blue, bold
    BREAK,          // line where the text fills a page: cyan on blue
    USER_BREAK,     // page break put in by the user: yellow on blue
    SECTION_BREAK,  // section break: green on blue
    STATUS,         // status bar, help line and ribbon: black on cyan
    DIALOG,         // dialog box: black on white
    FIELD,          // text field in a dialog: white on blue
    // Document formatting groups, using the current document background.
    FORMAT_ITALIC, FORMAT_DOUBLE_UNDERLINE, FORMAT_STRIKE, FORMAT_CAPITALS_BASELINE, FORMAT_HIDDEN, FORMAT_COMBINATION,
    RIBBON, RULER, MESSAGE, // Independent structural surfaces.
    FORMAT_BOLD, FORMAT_UNDERLINE, // Optional colours retain their formatting attributes.
    PREVIEW, // Scratch pair used only by the colour dialog sample.
    BUTTON_SEL,     // focused button or list item: white on black
};

// Apply a complete palette to the screen pairs.
void init_theme(const Palette& palette);
// Whether formatting should use terminal attribute approximations.
bool monochrome_theme();
// Resolve optional bold and underline colours after the established formatting kind.
Pair formatting_pair(Pair kind, bool bold, bool underline);
int attribute(Pair pair);   // the attribute to use for a pair

// Draw helpers. Text is UTF-8.
// `row` and `column` are where the top left corner goes; both count from 0.
void fill(int row, int column, int height, int width, Pair pair);
void box(int row, int column, int height, int width, Pair pair, const std::string& title = "");
void text(int row, int column, const std::string& utf8_text, int max_width = -1);
int width_of(const std::string& utf8_text);

// --- Menus -------------------------------------------------------------------

struct MenuItem {
    std::string label;      // "&Open..." marks the hot letter with &
    int command = 0;        // 0 = separator line
    std::string help;       // shown on the help line
    bool enabled = true;
    bool checked = false;   // a CP437 asterisk marks an enabled display option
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
    // Shows one menu until a command is chosen (returned) or it is left (0).
    // menu_step is then how many menus to move along, or 0 to close the menu.
    // `item` is the item highlighted; -1 picks the first.
    int pull_down(int menu, int& item, const std::function<void()>& redraw,
                  const std::function<void(const std::string&)>& help, int& menu_step);
    int column_of(int menu) const;
    std::vector<Menu> menus_;
};

// --- Dialogs -----------------------------------------------------------------

using Redraw = std::function<void()>;

// Buttons in a row; returns the chosen index, or -1 on Esc.
int ask(const Redraw& redraw, const std::string& title, const std::vector<std::string>& lines,
        const std::vector<std::string>& buttons, int focus = 0);

// One line of a choice dialog: a label and the option chosen for it.
struct ChoiceRow {
    std::string label;
    std::vector<std::string> options;
    int chosen = 0;            // index into options
    bool changed = false;      // set once the user has changed this row
    int exclusive_group = 0;   // not 0: choosing here resets the group's other rows
};
// A form that scrolls if it doesn't fit. Tab and Up/Down move between rows,
// Left/Right/Space change a value, Enter accepts. Returns false on Cancel or
// Esc; `rows` holds the choices.
bool choice_dialog(const Redraw& redraw, const std::string& title, std::vector<ChoiceRow>& rows);

// Grouped check boxes edit a draft; the caller applies it only after OK.
bool preferences_dialog(const Redraw& redraw, ViewSettings& draft, Palette& palette, const Redraw& save_colors);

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
// last_folder remembers browsing even on Cancel; starting_folder is its fallback.
std::optional<std::string> file_dialog(const Redraw& redraw, const std::string& title,
                                       const std::string& initial, bool with_list,
                                       FormatChoice* format = nullptr, std::string* last_folder = nullptr,
                                       const std::string& starting_folder = "");

}  // namespace ep::ui
