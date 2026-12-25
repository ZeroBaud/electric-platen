#pragma once
// Text-mode user interface pieces in the style of Word 5.5: colours, boxes,
// the menu bar with pull-down menus, and dialog boxes. ncurses only; no
// editor knowledge here.
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/settings.hpp"
#include "ui/mouse.hpp"
#include "core/editor.hpp"

namespace ep::ui {

// Colour pairs. On a terminal without colour they fall back to plain
// attributes (see attr()).
enum Pair : short {
    MENU = 1,       // menu bar and pull-downs: black on white
    MENU_SEL,       // highlighted menu item: white on black
    CLOSE_MARK,     // Red title button has its own pair so modal samples cannot recolour it.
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
    // Private shortcut pairs preserve the four menu and dialog surface backgrounds.
    MENU_LETTER, MENU_SELECTED_LETTER, DIALOG_LETTER, DIALOG_SELECTED_LETTER,
    // Preview letters must not redefine live screen pairs.
    DRAFT_MENU_LETTER, DRAFT_SELECTED_LETTER,
    EDGE_LIGHT, EDGE_DARK, SHADOW, BUTTON, // Raised furniture and preserved-cell shadows.
    BUTTON_SEL,     // focused button or list item: white on black
};

// Give a DOS screen its own colours and blinking back before leaving the program.
void restore_screen_colors();
// Apply a complete palette to the screen pairs.
void init_theme(const Palette& palette);
// Whether formatting should use terminal attribute approximations.
bool monochrome_theme();
// Resolve optional bold and underline colours after the established formatting kind.
Pair formatting_pair(Pair kind, bool bold, bool underline);
int attribute(Pair pair);   // the attribute to use for a pair
// The black around a page in Layout view. Nothing where it would look like the page itself: on a
// screen without colours or in a scheme with a nearly black page. Lines show the page's edge there.
std::optional<int> desk_attribute();
void fill(int row, int column, int height, int width, int attributes); // With attributes of its own.

// Draw helpers. Text is UTF-8.
// `row` and `column` are where the top left corner goes; both count from 0.
void fill(int row, int column, int height, int width, Pair pair);
void box(int row, int column, int height, int width, Pair pair, const std::string& title = "");
// Writes characters already decoded, with the attributes set last.
void put(int row, int column, const std::u32string& characters);
void text(int row, int column, const std::string& utf8_text, int max_width = -1);
int width_of(const std::string& utf8_text);

// Show a stored border colour when it remains legible on the current page.
int border_attribute(unsigned color);
// Tint a paragraph surface while preserving formatting and selection attributes.
void paragraph_shade(int row, int left, int width, unsigned percent, unsigned color = 8);
void paper_shade(int row, int left, int width, unsigned percent); // The same on the print preview's paper.
// Darken existing cells while retaining their characters.
void shadow(int top, int left, int height, int width);
// Draw a sunken control, with a truthful optional vertical scroll thumb.
void well(int top, int left, int height, int width, int total = 0, int first = 0);
// Show the paper animation or the finished About picture, consuming the closing key.
void splash(const Palette& palette, const std::string& version, bool animate);

// --- Menus -------------------------------------------------------------------

struct MenuItem {
    std::string label;      // "&Open..." marks the hot letter with &
    int command = 0;        // 0 = separator line
    std::string help;       // shown on the help line
    bool enabled = true;
    bool checked = false;   // a dot marks an option that is on
    std::string shortcut = {}; // Binding text supplied by the command table.
    // Why a grey item can't be chosen; added to its help text.
    std::string why_disabled = "not available yet";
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
    int run(int start, const std::function<void()>& redraw, const std::function<void(const std::string&)>& help, bool held = false);
    // Share the actual pull-down bounds with hit testing and regression tests.
    MouseRect items_area(int menu, int columns = 0) const;
    // Resolve titles using the same columns as the menu painter.
    int menu_at(int row, int column, int columns = 0) const;
    int menu_for_key(wchar_t letter) const;   // Alt+letter -> menu index, or -1

private:
    // Shows one menu until a command is chosen (returned) or it is left (0).
    // menu_step is then how many menus to move along, or 0 to close the menu.
    // `item` is the item highlighted; -1 picks the first.
    int pull_down(int menu, int& item, const std::function<void()>& redraw,
                  const std::function<void(const std::string&)>& help, int& menu_step, bool& held);
    int column_of(int menu, int columns = 0) const;
    std::vector<Menu> menus_;
};

// --- Dialogs -----------------------------------------------------------------

using Redraw = std::function<void()>;

// Buttons in a row; returns the chosen index, or -1 on Esc.
int ask(const Redraw& redraw, const std::string& title, const std::vector<std::string>& lines,
        const std::vector<std::string>& buttons, int focus = 0);

// Where a list that drops from a field goes: below it, or above it if there is more room.
struct DropPlace {
    MouseRect box;     // with its bottom edge
    int visible = 0;   // entries shown at once
};
DropPlace drop_place(const MouseRect& field, int entries, int longest_entry, int lines, int columns);
// What was picked: an entry, or (entry -1) the number that was typed.
struct DropChoice { int entry = 0; std::string typed; };
// Whether typed text can be used. Lists without one take no typed numbers.
using TypedCheck = std::function<bool(const std::string&)>;
// Let the user pick from a list under a field. Nothing if they press Esc or click outside.
// It draws over the screen, which the caller redraws afterwards.
std::optional<DropChoice> drop_list(const MouseRect& field, const std::vector<std::string>& entries, int chosen,
                                    const TypedCheck& typed_check = {});

// One line of a choice dialog: a label and the option chosen for it.
struct ChoiceRow {
    std::string label;
    std::vector<std::string> options;
    int chosen = 0;            // index into options
    bool changed = false;      // set once the user has changed this row
    int exclusive_group = 0;   // not 0: choosing here resets the group's other rows
    // A click or Space drops a list instead of stepping to the next option.
    bool drops_list = false;
    std::vector<int> listed = {};   // the options in that list; all of them if empty
    // The option for a typed number, if the list takes any.
    std::function<std::optional<int>(const std::string&)> typed_option = {};
};
// A form that scrolls if it doesn't fit. Tab and Up/Down move between rows,
// Left/Right/Space change a value, Enter accepts. Returns false on Cancel or
// Esc; `rows` holds the choices.
bool choice_dialog(const Redraw& redraw, const std::string& title, std::vector<ChoiceRow>& rows);

// Choose what kind of break to insert. Nothing on Cancel or Esc.
std::optional<BreakKind> break_dialog(const Redraw& redraw);

// Add, delete or go to bookmarks. Returns what was done, for the message line.
std::string bookmark_dialog(const Redraw& redraw, Editor& editor);

// Grouped check boxes edit a draft; the caller applies it only after OK.
// `preview_screen` opens another box for the video mode of Print Preview; without it there is no such button.
bool preferences_dialog(const Redraw& redraw, ViewSettings& draft, Palette& palette, const Redraw& save_colors,
                        const Redraw& preview_screen = {});
// Brings the colours back after a change of video mode on DOS, and draws everything again.
void screen_was_replaced();

// Search and Replace retain their state in the core editor.
void search_dialog(const Redraw& redraw, Editor& editor, bool replacing,
                   const std::function<void(const std::string&)>& message);

// Save As returns its selected format: Word is zero, plain text is one.
struct FormatChoice {
    int chosen = 0;
};

// Two-column file browser; a format pointer selects Save As instead of Open.
// Returns the path or nothing on Cancel, leaving the selected format in format.
// last_folder remembers browsing even on Cancel; starting_folder is its fallback.
std::optional<std::string> file_dialog(const Redraw& redraw, const std::string& title,
                                       const std::string& initial,
                                       FormatChoice* format = nullptr, std::string* last_folder = nullptr,
                                       const std::string& starting_folder = "");

}  // namespace ep::ui
