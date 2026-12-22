#include "ui/tui.hpp"

#include <curses.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>

#include "core/utf8.hpp"

namespace fs = std::filesystem;

namespace ep::ui {

namespace {

constexpr int kEsc = 27;

// A label without the & that marks its hot letter.
std::string strip_ampersand(const std::string& label_text) {
    std::string stripped;
    for (char character : label_text)
        if (character != '&') stripped.push_back(character);
    return stripped;
}

// The letter after the &, in lower case, or 0 if there is none.
wchar_t hot_letter(const std::string& label_text) {
    auto ampersand = label_text.find('&');
    if (ampersand == std::string::npos || ampersand + 1 >= label_text.size()) return 0;
    return std::towlower(static_cast<unsigned char>(label_text[ampersand + 1]));
}

// Draws a label with its & letter highlighted; returns its width.
int draw_label(int row, int column, const std::string& label_text, int base_attribute, int hot_attribute) {
    int next_column = column;
    bool next_is_hot = false;
    for (char character : label_text) {
        if (character == '&') { next_is_hot = true; continue; }
        attrset(next_is_hot ? hot_attribute : base_attribute);
        mvaddch(row, next_column++, static_cast<unsigned char>(character));
        next_is_hot = false;
    }
    attrset(A_NORMAL);
    return next_column - column;
}

// After an Esc: a letter that follows at once means Alt+letter. Returns it,
// or 0 for Esc on its own.
wchar_t alt_letter() {
    timeout(50);
    wint_t next_key = 0;
    int status = get_wch(&next_key);
    timeout(-1);
    return status == OK ? static_cast<wchar_t>(next_key) : 0;
}

bool is_enter(int status, wint_t key) {
    return (status == KEY_CODE_YES && key == KEY_ENTER) || (status != KEY_CODE_YES && (key == L'\n' || key == L'\r'));
}

bool is_backspace(int status, wint_t key) {
    return (status == KEY_CODE_YES && key == KEY_BACKSPACE) || (status != KEY_CODE_YES && (key == 127 || key == 8));
}

}  // namespace

bool choice_dialog(const Redraw& redraw, const std::string& title, std::vector<ChoiceRow>& rows) {
    // Tab order: the rows, then OK, then Cancel.
    const int row_count = static_cast<int>(rows.size());
    const int ok_focus = row_count;
    const int cancel_focus = row_count + 1;
    const int focus_stops = row_count + 2;
    int focus = 0;
    while (true) {
        redraw();
        const int width = std::min(COLS - 2, 64);
        const int visible_rows = std::max(1, std::min(row_count, LINES - 9));
        const int height = visible_rows + 7;   // borders, blank lines, hint and buttons
        const int top = std::max(0, (LINES - height) / 2);
        const int left = std::max(0, (COLS - width) / 2);
        box(top, left, height, width, DIALOG, title);

        // Scroll just far enough to keep the focused row in view.
        const int first_visible = std::clamp(focus - visible_rows + 1, 0, std::max(0, row_count - visible_rows));
        for (int row_index = first_visible; row_index < std::min(row_count, first_visible + visible_rows); ++row_index) {
            const ChoiceRow& row = rows[static_cast<size_t>(row_index)];
            attrset(attribute(row_index == focus ? BUTTON_SEL : DIALOG));
            text(top + 2 + row_index - first_visible, left + 2,
                 row.label + ": " + row.options[static_cast<size_t>(row.chosen)], width - 4);
        }
        attrset(attribute(DIALOG));
        text(top + height - 4, left + 2, "Left/Right/Space: change; Tab: next", width - 4);
        attrset(attribute(focus == ok_focus ? BUTTON_SEL : DIALOG));
        text(top + height - 2, left + 3, "[ OK ]");
        attrset(attribute(focus == cancel_focus ? BUTTON_SEL : DIALOG));
        text(top + height - 2, left + 13, "[ Cancel ]");
        curs_set(0);
        refresh();

        wint_t key = 0;
        const int status = get_wch(&key);   // OK: a character; KEY_CODE_YES: a special key
        if (status == ERR) continue;
        if (status == OK && key == kEsc) return false;
        if (is_enter(status, key)) return focus != cancel_focus;

        const bool forward = (status == OK && key == L'\t') || (status == KEY_CODE_YES && key == KEY_DOWN);
        const bool backward = status == KEY_CODE_YES && (key == KEY_UP || key == KEY_BTAB);
        const bool previous_option = status == KEY_CODE_YES && key == KEY_LEFT;
        const bool next_option = (status == OK && key == L' ') || (status == KEY_CODE_YES && key == KEY_RIGHT);
        if (forward) {
            focus = (focus + 1) % focus_stops;
        } else if (backward) {
            focus = (focus + focus_stops - 1) % focus_stops;
        } else if (previous_option || next_option) {
            if (focus >= row_count) {   // on a button: go to the other one
                focus = focus == ok_focus ? cancel_focus : ok_focus;
                continue;
            }
            ChoiceRow& row = rows[static_cast<size_t>(focus)];
            const int option_count = static_cast<int>(row.options.size());
            row.chosen = (row.chosen + (previous_option ? option_count - 1 : 1)) % option_count;
            row.changed = true;
            // Choosing one of a group (such as the two kinds of capitals)
            // turns the others off.
            if (row.exclusive_group && row.chosen) {
                for (int other_index = 0; other_index < row_count; ++other_index) {
                    ChoiceRow& other = rows[static_cast<size_t>(other_index)];
                    if (other_index == focus || other.exclusive_group != row.exclusive_group) continue;
                    other.chosen = 0;
                    other.changed = true;
                }
            }
        }
    }
}

// Focus follows the visible controls, including the optional background row.
enum ColorFocus { SchemeChoice, PartChoice, TextChoice, BackgroundChoice, OkButton, CancelButton, ResetButton };
// Scratch pairs follow live pairs; eight swatches still fit a 64-pair screen.
constexpr short kDraftPair = BUTTON_SEL + 1;
// Swatches have their own pairs so neither previews nor swatches recolour the editor.
constexpr short kSwatchPair = kDraftPair + static_cast<short>(kColorPartCount);
// Seven focus stops follow the approved tab order.
constexpr int kColorFocusCount = ResetButton + 1;
// Colour screens need the base palette; smaller palettes use terminal attributes.
static bool usable_colors() { return has_colors() && COLORS >= kBasicColorCount; }
// Sixteen swatches require their own pairs as well as both live and draft palettes.
static int shown_color_count() {
    return COLORS >= kColorCount && COLOR_PAIRS >= kSwatchPair + kColorCount ?
        kColorCount : kBasicColorCount;
}
// Curses and DOS order their base colours differently; brightness adds eight in both.
static short terminal_color(Color color) {
    const short colors[] = {COLOR_BLACK, COLOR_RED, COLOR_GREEN, COLOR_YELLOW,
                            COLOR_BLUE, COLOR_MAGENTA, COLOR_CYAN, COLOR_WHITE};
    const int index = static_cast<int>(color);
    return colors[index % kBasicColorCount] + (index >= kBasicColorCount ? kBasicColorCount : 0);
}
// Never allocate a pair outside the terminal's advertised table.
static void install_pair(short pair, PartColor chosen, bool swatch = false) {
    if (!usable_colors() || pair >= COLOR_PAIRS) return;
    if (!swatch) chosen = display_color(chosen, shown_color_count());
    init_pair(pair, terminal_color(chosen.foreground), terminal_color(chosen.background));
}
// Missing pairs use plain attributes on unusually limited terminals.
static int pair_attribute(short pair) {
    return usable_colors() && pair < COLOR_PAIRS ? COLOR_PAIR(pair) : A_NORMAL;
}
// Install only private pairs; cancelled drafts never alter live pair definitions.
static void draft_pairs(const Palette& palette) {
    for (size_t index = 0; index < kColorPartCount; ++index)
        install_pair(kDraftPair + static_cast<short>(index),
                     effective_color(palette, static_cast<ColorPart>(index)));
    for (short index = 0; index < shown_color_count(); ++index) {
        const auto color = static_cast<Color>(index);
        install_pair(kSwatchPair + index, {color, color}, true);
    }
}
// Use the editor's formatting approximations while keeping preview pairs private.
static int draft_attribute(const Palette& palette, ColorPart part) {
    const bool monochrome = !usable_colors() || palette.monochrome;
    auto surface = monochrome && part >= ColorPart::Italic ? ColorPart::Text : part;
    int result = pair_attribute(kDraftPair + static_cast<short>(surface));
    if (!usable_colors()) {
        switch (part) {
            case ColorPart::Menu: case ColorPart::Status: case ColorPart::Message:
            case ColorPart::Ribbon: case ColorPart::Ruler: case ColorPart::Dialog:
                result |= A_REVERSE; break;
            case ColorPart::MenuLetter: result |= A_REVERSE | A_UNDERLINE; break;
            case ColorPart::AutoBreak: result |= A_DIM; break;
            default: break;
        }
    }
    if (part == ColorPart::Bold) result |= A_BOLD;
    if (part == ColorPart::Underline) result |= A_UNDERLINE;
    if (part == ColorPart::Frame || part == ColorPart::MenuLetter) result |= A_BOLD;
    if (part == ColorPart::DoubleUnderline || (monochrome && part == ColorPart::Strike)) result |= A_UNDERLINE;
    if (part == ColorPart::Italic) {
#ifdef A_ITALIC
        result |= (termattrs() & A_ITALIC) ? A_ITALIC : (monochrome ? A_UNDERLINE : A_NORMAL);
#else
        if (monochrome) result |= A_UNDERLINE;
#endif
    }
    if (monochrome && (part == ColorPart::Hidden || part == ColorPart::CapitalsBaseline)) result |= A_DIM;
    return result;
}
// All scheme choices remain visible, including an empty mark for custom colours.
static void draw_schemes(int row, int column, const Palette& palette, int focus) {
    attrset(attribute(DIALOG) | (focus == SchemeChoice ? A_UNDERLINE : A_NORMAL));
    const char* names[] = {"Blue", "Black", "Black and White"};
    text(row, column, "Scheme: ");
    column += 8;
    for (int scheme = 0; scheme < kColorSchemeCount; ++scheme) {
        const std::string label = std::string(matching_scheme(palette) == scheme ? "(*) " : "( ) ") + names[scheme];
        text(row, column, label);
        column += static_cast<int>(label.size()) + 3;
    }
}
// Keep the current part visible and show explicit scroll directions on the border.
static void draw_parts(int top, int left, int rows, int selected, int focus) {
    constexpr int kListWidth = 30; // Fits the longest part label without clipping.
    box(top, left, rows + 2, kListWidth, DIALOG, "Part");
    const int first = std::clamp(selected - rows + 1, 0, std::max(0, static_cast<int>(kColorPartCount) - rows));
    for (int offset = 0; offset < rows && first + offset < static_cast<int>(kColorPartCount); ++offset) {
        const int index = first + offset;
        attrset(attribute(index == selected && focus == PartChoice ? BUTTON_SEL : DIALOG));
        text(top + 1 + offset, left + 1, std::string(index == selected ? "> " : "  ") +
             std::string(color_part_label(static_cast<ColorPart>(index))));
    }
    attrset(attribute(DIALOG));
    if (first > 0) text(top, left + 22, "^ more");
    if (first + rows < static_cast<int>(kColorPartCount)) text(top + rows + 1, left + 22, "v more");
}
// A miniature screen scrolls only when needed to keep the edited surface visible.
static void draw_preview(int top, int left, int rows, int width, const Palette& palette, ColorPart selected) {
    // One sample per independently editable surface makes the selection unambiguous.
    // Each preview row belongs to one editable screen part.
    struct Sample { ColorPart part; const char* label; };
    const Sample samples[] = {
        {ColorPart::Menu, " File  Edit  View"}, {ColorPart::Ribbon, "Font:[Pica]     Bld Ital Ul"},
        {ColorPart::Ruler, "[.......1.......2.......3....]"}, {ColorPart::Frame, "┌──────── Document ────────┐"},
        {ColorPart::Text, "Normal"}, {ColorPart::Bold, "Bold"}, {ColorPart::Underline, "Underline"},
        {ColorPart::Italic, "Italic"},
        {ColorPart::DoubleUnderline, "Double underline"}, {ColorPart::Strike, "Strikethrough"},
        {ColorPart::CapitalsBaseline, "SMALL CAPS  Raised/lowered"}, {ColorPart::Hidden, "Hidden"},
        {ColorPart::Combination, "Bold italic underline"}, {ColorPart::AutoBreak, "─────────── page 2 ────────"},
        {ColorPart::UserBreak, "───────── page break ──────"},
        {ColorPart::SectionBreak, "═════════ Section 2 ═══════"}, {ColorPart::Status, "Pg1 Li1 Co1"},
        {ColorPart::Message, "Esc or F10 for menus"}, {ColorPart::Dialog, "+--- Sample dialog ---+"},
        {ColorPart::Field, "Name: [Document]"}
    };
    const int sample_count = static_cast<int>(sizeof(samples) / sizeof(samples[0]));
    // Menu titles and dialog controls share rows, just as they do in the editor.
    const auto selected_surface = selected == ColorPart::MenuHighlight || selected == ColorPart::MenuLetter ?
        ColorPart::Menu : selected == ColorPart::DialogHighlight ? ColorPart::Field : selected;
    int selected_row = 0;
    for (int index = 0; index < sample_count; ++index)
        if (samples[index].part == selected_surface) selected_row = index;
    const int first = std::clamp(selected_row - rows + 1, 0, std::max(0, sample_count - rows));
    box(top, left, rows + 2, width, DIALOG, "Preview");
    for (int offset = 0; offset < rows && first + offset < sample_count; ++offset) {
        const auto& sample = samples[first + offset];
        attrset(attribute(DIALOG));
        text(top + 1 + offset, left + 1, sample.part == selected_surface ? ">" : " ");
        attrset(draft_attribute(palette, sample.part));
        mvhline(top + 1 + offset, left + 2, ' ', width - 3);
        text(top + 1 + offset, left + 2, sample.label);
        if (sample.part == ColorPart::Menu) {
            attrset(draft_attribute(palette, ColorPart::MenuHighlight));
            text(top + 1 + offset, left + 2, " File ");
            attrset(draft_attribute(palette, ColorPart::MenuLetter));
            text(top + 1 + offset, left + 9, "E");
            text(top + 1 + offset, left + 15, "V");
        }
        if (sample.part == ColorPart::Field) {
            attrset(draft_attribute(palette, ColorPart::DialogHighlight));
            text(top + 1 + offset, left + 20, "[ OK ]");
        }
        if (sample.part == ColorPart::Combination) {
            attrset(draft_attribute(palette, ColorPart::Combination) | A_BOLD | A_UNDERLINE);
            text(top + 1 + offset, left + 2, sample.label);
        }
    }
}
// Brackets mark a swatch without relying on contrast; space remains for sixteen swatches.
static void draw_color_row(int row, int left, Color chosen, bool background, bool inherited, bool focused) {
    attrset(attribute(DIALOG) | (focused ? A_UNDERLINE : A_NORMAL));
    text(row, left, background ? "Background:" : "Text:");
    if (!usable_colors() || inherited) {
        text(row, left + 13, std::string(color_name(chosen)) + (inherited ? " (same as document)" : ""));
        return;
    }
    for (int index = 0; index < shown_color_count(); ++index) {
        // Three cells per swatch leave room for sixteen before the colour name.
        const int column = left + 13 + index * 3;
        attrset(attribute(DIALOG));
        mvaddch(row, column, static_cast<int>(chosen) == index ? '[' : '|');
        attrset(pair_attribute(kSwatchPair + index));
        mvaddch(row, column + 1, ' ');
        attrset(attribute(DIALOG));
        mvaddch(row, column + 2, static_cast<int>(chosen) == index ? ']' : ' ');
    }
    text(row, left + 61, chosen == Color::Inherit ? "[document]" :
         std::string(color_name(chosen)), COLS - left - 63);
}
// Edit a private draft; acceptance immediately persists through the owner's callback.
static bool colors_dialog(const Redraw& redraw, Palette& palette, const Redraw& save_colors) {
    auto draft = palette;
    int focus = SchemeChoice;
    int selected = 0;
    int last_scheme = std::max(0, matching_scheme(palette));
    while (true) {
        redraw();
        const int width = std::min(COLS - 2, 110);
        // Reserve borders, schemes, swatches, validation, actions and hints at 80x25.
        const int rows = std::min(static_cast<int>(kColorPartCount), LINES - 14);
        const int height = rows + 12;
        const int top = (LINES - height) / 2;
        const int left = (COLS - width) / 2;
        const auto part = static_cast<ColorPart>(selected);
        const bool inherited = text_color_only(part);
        const auto chosen = effective_color(draft, part);
        draft_pairs(draft);
        box(top, left, height, width, DIALOG, "Colors");
        draw_schemes(top + 1, left + 2, draft, focus);
        draw_parts(top + 3, left + 2, rows, selected, focus);
        draw_preview(top + 3, left + 34, rows, width - 36, draft, part);
        draw_color_row(top + rows + 6, left + 2, draft.parts[static_cast<size_t>(part)].foreground,
                       false, false, focus == TextChoice);
        draw_color_row(top + rows + 7, left + 2, chosen.background, true, inherited, focus == BackgroundChoice);
        const auto invisible = invisible_part(draft);
        attrset(attribute(DIALOG));
        if (invisible) text(top + rows + 8, left + 2,
            std::string(color_part_label(*invisible)) + ": text matches background; cannot read it.");
        const char* buttons[] = {"< OK >", "< Cancel >", "< Reset this part >"};
        for (int button = 0; button < 3; ++button) {
            attrset(attribute(focus == OkButton + button ? BUTTON_SEL : DIALOG));
            text(top + rows + 9, left + 8 + button * 19, buttons[button]);
        }
        const char* hints[] = {"Left/Right: apply scheme; Tab: next",
            "Up/Down, PgUp/PgDn, Home/End; letter: next part; Tab: next",
            "Left/Right: colour or same as document text; Tab: next", "Left/Right: background; Tab: next",
            "Enter: save colours; Esc: discard", "Enter: discard colours; Tab: next",
            "Enter: reset this part to last chosen scheme; Tab: next"};
        attrset(attribute(DIALOG));
        text(top + rows + 10, left + 2, hints[focus]);
        curs_set(0);
        refresh();
        wint_t key = 0;
        const int status = get_wch(&key);
        if (status == ERR) continue;
        if (status == OK && key == kEsc) return false;
        if (is_enter(status, key) || (status == OK && key == ' ' && focus >= OkButton)) {
            if (focus == CancelButton) return false;
            if (focus == ResetButton) {
                reset_color_part(draft, part, static_cast<ColorScheme>(last_scheme));
            } else if (!invisible) {
                palette = draft;
                init_theme(palette);
                save_colors();
                return true;
            }
            continue;
        }
        if ((status == OK && key == '\t') || (status == KEY_CODE_YES && key == KEY_BTAB)) {
            const int direction = status == OK ? 1 : -1;
            do { focus = (focus + direction + kColorFocusCount) % kColorFocusCount; }
            while (inherited && focus == BackgroundChoice);
            continue;
        }
        if (focus == PartChoice) {
            if (status == KEY_CODE_YES) {
                if (key == KEY_UP) --selected;
                if (key == KEY_DOWN) ++selected;
                if (key == KEY_PPAGE) selected -= rows;
                if (key == KEY_NPAGE) selected += rows;
                if (key == KEY_HOME) selected = 0;
                if (key == KEY_END) selected = static_cast<int>(kColorPartCount) - 1;
                selected = std::clamp(selected, 0, static_cast<int>(kColorPartCount) - 1);
            } else if (std::iswalpha(key)) {
                for (int distance = 1; distance <= static_cast<int>(kColorPartCount); ++distance) {
                    const int candidate = (selected + distance) % static_cast<int>(kColorPartCount);
                    if (std::towlower(color_part_label(static_cast<ColorPart>(candidate))[0]) == std::towlower(key)) {
                        selected = candidate;
                        break;
                    }
                }
            }
        }
        if (status != KEY_CODE_YES || (key != KEY_LEFT && key != KEY_RIGHT)) continue;
        const int direction = key == KEY_LEFT ? -1 : 1;
        if (focus == SchemeChoice) {
            last_scheme = (last_scheme + direction + kColorSchemeCount) % kColorSchemeCount;
            draft = color_scheme(static_cast<ColorScheme>(last_scheme));
        }
        if (focus == TextChoice || focus == BackgroundChoice) {
            auto& color = focus == TextChoice ? draft.parts[static_cast<size_t>(selected)].foreground :
                                               draft.parts[static_cast<size_t>(selected)].background;
            const bool optional = focus == TextChoice && (part == ColorPart::Bold || part == ColorPart::Underline);
            const int count = shown_color_count() + (optional ? 1 : 0);
            const int current = color == Color::Inherit ? count - 1 : static_cast<int>(color);
            const int next = (current + direction + count) % count;
            color = optional && next == count - 1 ? Color::Inherit : static_cast<Color>(next);
            if (part >= ColorPart::Italic) draft.monochrome = false;
        }
    }
}

// Preferences lays out its check boxes before Colors and the action buttons.
bool preferences_dialog(const Redraw& redraw, ViewSettings& draft, Palette& palette, const Redraw& save_colors) {
    // Each row has a unique shortcut so a letter toggles exactly one check box.
    // Row offsets reserve a heading above each group and a gap before the buttons.
    // One labelled preference, its draft member, and its row inside the dialog.
    struct CheckBox {
        const char* label;
        bool ViewSettings::*member;
        int row;
    };
    const std::vector<CheckBox> checks = {
        {"Show &All", nullptr, 2},
        {"&Tabs", &ViewSettings::tabs, 3},
        {"&Paragraph Marks", &ViewSettings::paragraph_marks, 4},
        {"&Spaces", &ViewSettings::spaces, 5},
        {"&Menu", &ViewSettings::menu, 7},
        {"&Window Borders", &ViewSettings::window_borders, 8},
        {"Message &Bar", &ViewSettings::message_bar, 9},
        {"&Horizontal", &ViewSettings::horizontal_scroll, 11},
        {"&Vertical", &ViewSettings::vertical_scroll, 12},
        {"Show &Line Numbers", &ViewSettings::line_numbers, 14},
    };
    const int colors_focus = static_cast<int>(checks.size());
    const int ok_focus = colors_focus + 1;
    const int cancel_focus = ok_focus + 1;
    const int focus_count = cancel_focus + 1;
    int focus = 0;
    while (true) {
        redraw();
        constexpr int kDialogHeight = 21; // Groups, disabled buttons, hint and action buttons.
        const int width = std::min(COLS - 2, 48);
        const int top = std::max(0, (LINES - kDialogHeight) / 2);
        const int left = std::max(0, (COLS - width) / 2);
        box(top, left, kDialogHeight, width, DIALOG, "Preferences");
        attrset(attribute(DIALOG) | A_BOLD);
        text(top + 1, left + 2, "Non-printing characters", width - 4);
        text(top + 6, left + 2, "Show", width - 4);
        text(top + 10, left + 2, "Scroll Bars", width - 4);
        for (int check_index = 0; check_index < colors_focus; ++check_index) {
            const auto& check = checks[static_cast<size_t>(check_index)];
            const int base = attribute(focus == check_index ? BUTTON_SEL : DIALOG);
            attrset(base);
            text(top + check.row, left + 3, (check.member ? draft.*(check.member) : show_all(draft))
                 ? "[X] " : "[ ] ");
            draw_label(top + check.row, left + 7, check.label, base, base | A_UNDERLINE);
        }
        draw_label(top + 16, left + 3, "[ C&olors... ]",
                   attribute(focus == colors_focus ? BUTTON_SEL : DIALOG), attribute(DIALOG) | A_UNDERLINE);
        attrset(attribute(DIALOG) | A_DIM);
        text(top + 16, left + 17, "[ Customize... ]", width - 20);
        attrset(attribute(DIALOG));
        text(top + 17, left + 3, "Tab: next  Space: change", width - 6);
        draw_label(top + 19, left + 3, "[ O&K ]",
                   attribute(focus == ok_focus ? BUTTON_SEL : DIALOG), attribute(DIALOG) | A_UNDERLINE);
        draw_label(top + 19, left + 14, "[ &Cancel ]",
                   attribute(focus == cancel_focus ? BUTTON_SEL : DIALOG), attribute(DIALOG) | A_UNDERLINE);
        curs_set(0);
        refresh();
        wint_t key = 0;
        const int status = get_wch(&key);
        if (status == ERR) continue;
        if (status == OK && key == kEsc) {
            // Alt+letter and a plain letter share the same check-box shortcuts.
            key = static_cast<wint_t>(alt_letter());
            if (!key) return false;
        }
        if (is_enter(status, key)) {
            if (focus == colors_focus) { colors_dialog(redraw, palette, save_colors); continue; }
            return focus != cancel_focus;
        }
        if ((status == OK && key == L'\t') || (status == KEY_CODE_YES && key == KEY_DOWN)) {
            focus = (focus + 1) % focus_count;
        } else if (status == KEY_CODE_YES && (key == KEY_BTAB || key == KEY_UP)) {
            focus = (focus + focus_count - 1) % focus_count;
        } else if (status == OK && key == L' ') {
            if (focus == ok_focus) return true;
            if (focus == cancel_focus) return false;
            if (focus == colors_focus) { colors_dialog(redraw, palette, save_colors); continue; }
            const auto member = checks[static_cast<size_t>(focus)].member;
            if (member) draft.*member = !(draft.*member);
            else set_show_all(draft, !show_all(draft));
        } else if (status == OK) {
            const auto letter = static_cast<wchar_t>(std::towlower(key));
            if (letter == L'o') { colors_dialog(redraw, palette, save_colors); continue; }
            if (letter == L'k') return true;
            if (letter == L'c') return false;
            for (int check_index = 0; check_index < colors_focus; ++check_index) {
                const auto& check = checks[static_cast<size_t>(check_index)];
                if (hot_letter(check.label) != letter) continue;
                focus = check_index;
                if (check.member) draft.*(check.member) = !(draft.*(check.member));
                else set_show_all(draft, !show_all(draft));
                break;
            }
        }
    }
}

// --- Theme and drawing ------------------------------------------------------

// Active palette also controls the monochrome formatting approximations.
static Palette active_palette = color_scheme(ColorScheme::Blue);

// Keep the precedence decision shared with the core tests.
Pair formatting_pair(Pair kind, bool bold, bool underline) {
    const auto part = formatting_part(active_palette, kind == TEXT ? ColorPart::Text : ColorPart::Italic,
                                      bold, underline);
    return part == ColorPart::Bold ? FORMAT_BOLD : part == ColorPart::Underline ? FORMAT_UNDERLINE : kind;
}

bool monochrome_theme() { return !usable_colors() || active_palette.monochrome; }

void init_theme(const Palette& palette) {
    active_palette = palette;
    if (!has_colors()) return;
    start_color();
    // Semantic pair identifiers stay stable when the user changes a palette.
    const std::pair<Pair, ColorPart> pairs[] = {
        {MENU, ColorPart::Menu}, {MENU_SEL, ColorPart::MenuHighlight}, {MENU_KEY, ColorPart::MenuLetter},
        {TEXT, ColorPart::Text}, {FRAME, ColorPart::Frame}, {BREAK, ColorPart::AutoBreak},
        {USER_BREAK, ColorPart::UserBreak}, {SECTION_BREAK, ColorPart::SectionBreak},
        {STATUS, ColorPart::Status}, {MESSAGE, ColorPart::Message}, {RIBBON, ColorPart::Ribbon},
        {RULER, ColorPart::Ruler}, {DIALOG, ColorPart::Dialog}, {FIELD, ColorPart::Field},
        {BUTTON_SEL, ColorPart::DialogHighlight}, {FORMAT_ITALIC, ColorPart::Italic},
        {FORMAT_DOUBLE_UNDERLINE, ColorPart::DoubleUnderline}, {FORMAT_STRIKE, ColorPart::Strike},
        {FORMAT_CAPITALS_BASELINE, ColorPart::CapitalsBaseline}, {FORMAT_HIDDEN, ColorPart::Hidden},
        {FORMAT_COMBINATION, ColorPart::Combination},
        {FORMAT_BOLD, ColorPart::Bold}, {FORMAT_UNDERLINE, ColorPart::Underline}
    };
    for (const auto& entry : pairs) {
        const auto chosen = effective_color(palette, entry.second);
        install_pair(entry.first, chosen);
    }
}

int attribute(Pair pair) {
    if (usable_colors()) {
        int result = pair_attribute(pair);
        if (pair == FRAME || pair == MENU_KEY) result |= A_BOLD;
        return result;
    }
    switch (pair) {
        case MENU: case STATUS: case MESSAGE: case RIBBON: case RULER: case DIALOG: return A_REVERSE;
        case MENU_KEY: return A_REVERSE | A_UNDERLINE;
        case BREAK: return A_DIM;
        case FRAME: return A_BOLD;
        default: return A_NORMAL;
    }
}

int width_of(const std::string& utf8_text) { return static_cast<int>(from_utf8(utf8_text).size()); }

void text(int row, int column, const std::string& utf8_text, int max_width) {
    std::u32string characters = from_utf8(utf8_text);
    if (max_width >= 0 && static_cast<int>(characters.size()) > max_width) characters.resize(static_cast<size_t>(max_width));
    std::wstring wide_text(characters.begin(), characters.end());
    mvaddnwstr(row, column, wide_text.c_str(), static_cast<int>(wide_text.size()));
}

void fill(int row, int column, int height, int width, Pair pair) {
    attrset(attribute(pair));
    for (int row_offset = 0; row_offset < height; ++row_offset) mvhline(row + row_offset, column, ' ', width);
    attrset(A_NORMAL);
}

void box(int top, int left, int height, int width, Pair pair, const std::string& title) {
    fill(top, left, height, width, pair);
    attrset(attribute(pair));
    mvhline(top, left + 1, ACS_HLINE, width - 2);
    mvhline(top + height - 1, left + 1, ACS_HLINE, width - 2);
    mvvline(top + 1, left, ACS_VLINE, height - 2);
    mvvline(top + 1, left + width - 1, ACS_VLINE, height - 2);
    mvaddch(top, left, ACS_ULCORNER);
    mvaddch(top, left + width - 1, ACS_URCORNER);
    mvaddch(top + height - 1, left, ACS_LLCORNER);
    mvaddch(top + height - 1, left + width - 1, ACS_LRCORNER);
    if (!title.empty()) {
        std::string title_text = " " + title + " ";
        int title_width = std::min(width_of(title_text), width - 2);
        text(top, left + (width - title_width) / 2, title_text, title_width);
    }
    attrset(A_NORMAL);
}

// --- Menu bar ---------------------------------------------------------------

int MenuBar::column_of(int menu) const {
    // Help sits at the right-hand end, as in Word; the rest from the left.
    // At 44 columns a single gap keeps every title, including Help, visible.
    int title_width = 0;
    for (const auto& entry : menus_) title_width += width_of(strip_ampersand(entry.title));
    const bool compact = title_width + static_cast<int>(menus_.size()) * 2 > COLS;
    const int gap = compact ? 1 : 2;
    int column = compact ? 0 : 1;
    for (int menu_index = 0; menu_index < menu; ++menu_index)
        column += width_of(strip_ampersand(menus_[menu_index].title)) + gap;
    if (menu == static_cast<int>(menus_.size()) - 1 && strip_ampersand(menus_[menu].title) == "Help")
        column = std::max(column, COLS - width_of("Help") - 2);   // at the right end when there is room
    return column;
}

void MenuBar::draw(int highlighted) const {
    fill(0, 0, 1, COLS, MENU);
    for (int menu_index = 0; menu_index < static_cast<int>(menus_.size()); ++menu_index) {
        int column = column_of(menu_index);
        int base_attribute = menu_index == highlighted ? attribute(MENU_SEL) : attribute(MENU);
        if (menu_index == highlighted) {
            attrset(base_attribute);
            if (column > 0) mvaddch(0, column - 1, ' ');
            const int after_title = column + width_of(strip_ampersand(menus_[menu_index].title));
            if (after_title < COLS) mvaddch(0, after_title, ' ');
        }
        draw_label(0, column, menus_[menu_index].title, base_attribute,
                   menu_index == highlighted ? base_attribute | A_UNDERLINE : attribute(MENU_KEY));
    }
}

int MenuBar::menu_for_key(wchar_t letter) const {
    letter = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(letter)));
    for (int menu_index = 0; menu_index < static_cast<int>(menus_.size()); ++menu_index)
        if (hot_letter(menus_[menu_index].title) == letter) return menu_index;
    return -1;
}

int MenuBar::run(int start, const std::function<void()>& redraw, const std::function<void(const std::string&)>& help) {
    int current = start < 0 ? 0 : start;
    bool open = start >= 0;
    int menu_count = static_cast<int>(menus_.size());
    while (true) {
        if (open) {
            int item = -1, menu_step = 0;
            int chosen = pull_down(current, item, redraw, help, menu_step);
            if (menu_step != 0) { current = ((current + menu_step) % menu_count + menu_count) % menu_count; continue; }
            return chosen;
        }
        redraw();
        draw(current);
        help("Choose a menu: arrows and Enter, or its letter. Esc cancels.");
        refresh();
        wint_t key = 0;
        int status = get_wch(&key);
        if (status == ERR) continue;
        if (status == KEY_CODE_YES) {
            if (key == KEY_LEFT) current = (current + menu_count - 1) % menu_count;
            else if (key == KEY_RIGHT) current = (current + 1) % menu_count;
            else if (key == KEY_DOWN || key == KEY_ENTER) open = true;
            continue;
        }
        if (key == kEsc) {
            int chosen_menu = menu_for_key(alt_letter());
            if (chosen_menu < 0) return 0;
            current = chosen_menu;
            open = true;
            continue;
        }
        if (key == L'\n' || key == L'\r') { open = true; continue; }
        int chosen_menu = menu_for_key(static_cast<wchar_t>(key));
        if (chosen_menu >= 0) { current = chosen_menu; open = true; }
    }
}

int MenuBar::pull_down(int menu, int& item, const std::function<void()>& redraw,
                       const std::function<void(const std::string&)>& help, int& menu_step) {
    const auto& items = menus_[menu].items;
    int count = static_cast<int>(items.size());
    int width = 0;
    for (const auto& menu_item : items) width = std::max(width, width_of(strip_ampersand(menu_item.label)));
    // Reserve both borders, padding, and a separate cell for the toggle mark.
    width += 6;
    int left = std::min(std::max(column_of(menu) - 1, 0), std::max(COLS - width, 0));
    // The next item up (step -1) or down (step 1), going round and skipping separators.
    auto next_item = [&](int start_item, int step) {
        for (int steps_tried = 1; steps_tried <= count; ++steps_tried) {
            int candidate = ((start_item + step * steps_tried) % count + count) % count;
            if (items[candidate].command != 0) return candidate;
        }
        return start_item;
    };
    if (item < 0) item = next_item(-1, 1);
    while (true) {
        redraw();
        draw(menu);
        box(1, left, count + 2, width, MENU);
        for (int item_index = 0; item_index < count; ++item_index) {
            int row = 2 + item_index;
            if (items[item_index].command == 0) {
                attrset(attribute(MENU));
                mvaddch(row, left, ACS_LTEE);
                mvhline(row, left + 1, ACS_HLINE, width - 2);
                mvaddch(row, left + width - 1, ACS_RTEE);
                continue;
            }
            int base_attribute = item_index == item ? attribute(MENU_SEL) : attribute(MENU);
            if (!items[item_index].enabled) base_attribute |= A_DIM;
            attrset(base_attribute);
            mvhline(row, left + 1, ' ', width - 2);
            const int hot_attribute = !items[item_index].enabled ? base_attribute   // greyed out: no hot letter
                                    : item_index == item         ? base_attribute | A_UNDERLINE
                                                                 : attribute(MENU_KEY);
            mvaddch(row, left + 2, items[item_index].checked ? '*' : ' ');
            draw_label(row, left + 4, items[item_index].label, base_attribute, hot_attribute);
        }
        help(items[item].enabled ? items[item].help : items[item].help + " (not available yet)");
        refresh();
        wint_t key = 0;
        int status = get_wch(&key);
        if (status == ERR) continue;
        if (status == KEY_CODE_YES) {
            if (key == KEY_UP) item = next_item(item, -1);
            else if (key == KEY_DOWN) item = next_item(item, 1);
            else if (key == KEY_LEFT) { menu_step = -1; return 0; }
            else if (key == KEY_RIGHT) { menu_step = 1; return 0; }
            else if (key == KEY_ENTER && items[item].enabled) return items[item].command;
            continue;
        }
        if (key == kEsc) {
            int chosen_menu = menu_for_key(alt_letter());   // Alt+letter jumps to that menu
            if (chosen_menu < 0) return 0;
            menu_step = chosen_menu - menu;
            if (menu_step == 0) continue;
            return 0;
        }
        if ((key == L'\n' || key == L'\r')) {
            if (items[item].enabled) return items[item].command;
            beep();
            continue;
        }
        for (int item_index = 0; item_index < count; ++item_index)
            if (items[item_index].command &&
                hot_letter(items[item_index].label) == static_cast<wchar_t>(std::towlower(key))) {
                if (items[item_index].enabled) return items[item_index].command;
                item = item_index;
                beep();
            }
    }
}

// --- Dialogs ------------------------------------------------------------------

namespace {

// Draws a dialog's buttons, centred. `focus` is the button highlighted, if any.
void buttons_row(int row, int dialog_left, int dialog_width, const std::vector<std::string>& buttons, int focus) {
    int total = 0;
    for (const auto& button : buttons) total += width_of(button) + 6;
    int column = dialog_left + std::max((dialog_width - total) / 2, 1);
    for (int button_index = 0; button_index < static_cast<int>(buttons.size()); ++button_index) {
        attrset(button_index == focus ? attribute(BUTTON_SEL) : attribute(DIALOG));
        text(row, column, "< " + buttons[button_index] + " >");
        column += width_of(buttons[button_index]) + 6;
    }
    attrset(A_NORMAL);
}

}  // namespace

int ask(const Redraw& redraw, const std::string& title, const std::vector<std::string>& lines,
        const std::vector<std::string>& buttons, int focus) {
    int width = 0;
    for (const auto& line : lines) width = std::max(width, width_of(line));
    int buttons_width = 0;
    for (const auto& button : buttons) buttons_width += width_of(button) + 6;
    width = std::min(std::max({width + 6, buttons_width + 4, width_of(title) + 6}), COLS);
    int height = static_cast<int>(lines.size()) + 5;
    int top = std::max((LINES - height) / 2, 0), left = std::max((COLS - width) / 2, 0);
    while (true) {
        redraw();
        box(top, left, height, width, DIALOG, title);
        attrset(attribute(DIALOG));
        for (size_t line_index = 0; line_index < lines.size(); ++line_index) {
            int line_width = width_of(lines[line_index]);
            text(top + 2 + static_cast<int>(line_index), left + std::max((width - line_width) / 2, 1),
                 lines[line_index], width - 2);
        }
        buttons_row(top + height - 2, left, width, buttons, focus);
        curs_set(0);
        refresh();
        wint_t key = 0;
        int status = get_wch(&key);
        if (status == ERR) continue;
        int button_count = static_cast<int>(buttons.size());
        if (status == KEY_CODE_YES) {
            if (key == KEY_LEFT || key == KEY_BTAB) focus = (focus + button_count - 1) % button_count;
            else if (key == KEY_RIGHT) focus = (focus + 1) % button_count;
            else if (key == KEY_ENTER) { curs_set(1); return focus; }
            continue;
        }
        if (key == kEsc) { curs_set(1); return -1; }
        if (key == L'\t') { focus = (focus + 1) % button_count; continue; }
        if (key == L'\n' || key == L'\r') { curs_set(1); return focus; }
        for (int button_index = 0; button_index < button_count; ++button_index)
            if (!buttons[button_index].empty() &&
                std::towlower(static_cast<unsigned char>(buttons[button_index][0])) == std::towlower(key)) {
                curs_set(1);
                return button_index;
            }
    }
}

std::optional<std::string> file_dialog(const Redraw& redraw, const std::string& title,
                                       const std::string& initial, bool with_list, FormatChoice* format,
                                       std::string* last_folder, const std::string& starting_folder) {
    // Opening an iterator checks readability as well as existence, without throwing.
    auto readable_folder = [](const fs::path& folder) {
        std::error_code error;
        fs::directory_iterator probe(folder, error);
        return !error;
    };
    fs::path dir = last_folder ? fs::path(*last_folder) : fs::current_path();
    if (!readable_folder(dir)) dir = starting_folder.empty() ? fs::current_path() : fs::path(starting_folder);
    // Keep the shared state current on navigation, including cancellation.
    auto remember_folder = [&] {
        if (last_folder) *last_folder = dir.string();
    };
    std::u32string name = from_utf8(initial);
    if (!initial.empty()) {
        const fs::path initial_path = fs::absolute(initial);
        if (readable_folder(initial_path.parent_path())) {
            dir = fs::absolute(initial_path.parent_path());
            name = from_utf8(initial_path.filename().string());
        }
    }
    // Without this, "../" would only strip the last name from a path such as
    // "start/../other", and could end up back in "start".
    dir = dir.lexically_normal();
    remember_folder();
    std::vector<std::string> entries;   // "../", "name/", "file"
    // Fills `entries` from the folder: "../" first, then folders, then files.
    auto refresh_list = [&] {
        entries.clear();
        std::vector<std::string> dirs, files;
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(dir, error)) {
            std::string entry_name = entry.path().filename().string();
            if (entry_name.empty() || entry_name[0] == '.') continue;
            (entry.is_directory(error) ? dirs : files).push_back(entry.is_directory(error) ? entry_name + "/" : entry_name);
        }
        std::sort(dirs.begin(), dirs.end());
        std::sort(files.begin(), files.end());
        if (dir.has_parent_path() && dir != dir.root_path()) entries.push_back("../");
        entries.insert(entries.end(), dirs.begin(), dirs.end());
        entries.insert(entries.end(), files.begin(), files.end());
    };
    if (with_list) refresh_list();
    if (format && format->suggest && !name.empty()) format->chosen = format->suggest(to_utf8(name));

    // Focus stops in Tab order: the field, the list (Open), the format
    // choice (Save As), then OK and Cancel.
    int focus = 0;
    int selected = 0, scroll = 0;
    const int list_focus = with_list ? 1 : -1;
    const int format_focus = format ? (with_list ? 2 : 1) : -1;
    const int buttons_focus = 1 + (with_list ? 1 : 0) + (format ? 1 : 0);
    const int list_height = with_list ? std::max(std::min(LINES - 14, 10), 3) : 0;
    const int width = std::min(COLS, 64);
    const int format_row = with_list ? list_height + 7 : 5;
    const int height = (with_list ? list_height + 9 : 7) + (format ? 2 : 0);
    const int top = std::max((LINES - height) / 2, 0), left = std::max((COLS - width) / 2, 0);
    const int field_width = width - 16;
    bool format_set_by_hand = false;
    // Lets the name typed pick the format, until the user picks one.
    auto suggest = [&] {
        if (format && !format_set_by_hand && format->suggest) format->chosen = format->suggest(to_utf8(name));
    };

    // The full path of the name typed, or nothing if it is empty.
    auto result = [&]() -> std::optional<std::string> {
        std::string typed_name = to_utf8(name);
        if (typed_name.empty()) return std::nullopt;
        fs::path typed_path(typed_name);
        return (typed_path.is_absolute() ? typed_path : dir / typed_path).lexically_normal().string();
    };

    while (true) {
        redraw();
        box(top, left, height, width, DIALOG, title);
        attrset(attribute(DIALOG));
        text(top + 2, left + 2, "File name:");
        fill(top + 2, left + 13, 1, field_width, FIELD);
        attrset(attribute(FIELD));
        std::string shown = to_utf8(name);
        // Show the end of a name too long for the field.
        int overflow = width_of(shown) - (field_width - 1);
        if (overflow > 0) shown = to_utf8(name.substr(static_cast<size_t>(overflow)));
        text(top + 2, left + 13, shown, field_width);
        attrset(attribute(DIALOG));
        std::string folder_text = dir.string();
        if (width_of(folder_text) > width - 4)
            folder_text = "..." + folder_text.substr(folder_text.size() - static_cast<size_t>(width - 7));
        text(top + 3, left + 2, folder_text, width - 4);
        if (with_list) {
            text(top + 5, left + 2, "Files:");
            fill(top + 6, left + 2, list_height, width - 4, FIELD);
            if (selected < scroll) scroll = selected;
            if (selected >= scroll + list_height) scroll = selected - list_height + 1;
            for (int visible_row = 0; visible_row < list_height && scroll + visible_row < static_cast<int>(entries.size());
                 ++visible_row) {
                bool is_selected = scroll + visible_row == selected;
                attrset(!is_selected          ? attribute(FIELD)
                        : focus == list_focus ? attribute(BUTTON_SEL)
                                              : attribute(MENU));
                text(top + 6 + visible_row, left + 3, entries[static_cast<size_t>(scroll + visible_row)], width - 6);
            }
        }
        if (format) {
            attrset(attribute(DIALOG));
            text(top + format_row, left + 2, "Format:");
            int option_column = left + 11;
            for (int option_index = 0; option_index < static_cast<int>(format->options.size()); ++option_index) {
                bool is_chosen = option_index == format->chosen;
                attrset(is_chosen && focus == format_focus ? attribute(BUTTON_SEL) : attribute(DIALOG));
                std::string option_text = std::string(is_chosen ? "(\u2022) " : "( ) ") +
                                          format->options[static_cast<size_t>(option_index)];
                text(top + format_row, option_column, option_text);
                option_column += width_of(option_text) + 3;
            }
            attrset(attribute(DIALOG));
        }
        buttons_row(top + height - 2, left, width, {"OK", "Cancel"}, focus - buttons_focus);
        if (focus == 0) {
            curs_set(1);
            move(top + 2, left + 13 + std::min(static_cast<int>(name.size()), field_width - 1));
        } else {
            curs_set(0);
        }
        refresh();

        wint_t key = 0;
        int status = get_wch(&key);
        if (status == ERR) continue;
        const int stops = buttons_focus + 2;
        if (status != KEY_CODE_YES && key == kEsc) { curs_set(1); return std::nullopt; }
        if ((status != KEY_CODE_YES && key == L'\t') || (status == KEY_CODE_YES && key == KEY_BTAB)) {
            focus = (focus + (key == L'\t' ? 1 : stops - 1)) % stops;
            continue;
        }
        if (is_enter(status, key)) {
            if (focus == buttons_focus + 1) { curs_set(1); return std::nullopt; }   // Cancel
            if (focus == list_focus && !entries.empty()) {
                const std::string& entry = entries[static_cast<size_t>(selected)];
                if (entry.back() == '/') {
                    dir = (entry == "../" ? dir.parent_path() : dir / entry.substr(0, entry.size() - 1));
                    remember_folder();
                    refresh_list();
                    selected = scroll = 0;
                    continue;
                }
                name = from_utf8(entry);
            }
            // A folder typed into the field opens it in the list.
            fs::path typed = dir / fs::path(to_utf8(name));
            if (!name.empty() && readable_folder(typed)) {
                dir = typed.lexically_normal();
                name.clear();
                remember_folder();
                refresh_list();
                selected = scroll = 0;
                continue;
            }
            auto chosen_path = result();
            if (chosen_path) {
                const fs::path parent = fs::path(*chosen_path).parent_path();
                if (readable_folder(parent)) dir = parent;
                remember_folder();
                curs_set(1);
                return chosen_path;
            }
            beep();
            continue;
        }
        if (focus == 0) {
            if (is_backspace(status, key)) { if (!name.empty()) name.pop_back(); }
            else if (status != KEY_CODE_YES && key >= 32 && key != 127) name.push_back(static_cast<char32_t>(key));
            else if (status == KEY_CODE_YES && key == KEY_DOWN && with_list) focus = list_focus;
            suggest();
        } else if (focus == format_focus) {
            // Left, Right or Space switch the choice; it then stays as set.
            int option_count = static_cast<int>(format->options.size());
            if ((status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)) ||
                (status != KEY_CODE_YES && key == L' ')) {
                const int step = key == KEY_LEFT && status == KEY_CODE_YES ? option_count - 1 : 1;
                format->chosen = (format->chosen + step) % option_count;
                format_set_by_hand = true;
            }
        } else if (focus == list_focus && status == KEY_CODE_YES) {
            int entry_count = static_cast<int>(entries.size());
            if (key == KEY_UP && selected > 0) --selected;
            else if (key == KEY_DOWN && selected + 1 < entry_count) ++selected;
            else if (key == KEY_PPAGE) selected = std::max(selected - list_height, 0);
            else if (key == KEY_NPAGE) selected = std::min(selected + list_height, std::max(entry_count - 1, 0));
            if (entry_count > 0 && entries[static_cast<size_t>(selected)].back() != '/')
                name = from_utf8(entries[static_cast<size_t>(selected)]);
            suggest();
        } else if (focus >= buttons_focus && status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)) {
            focus = focus == buttons_focus ? buttons_focus + 1 : buttons_focus;
        }
    }
}

}  // namespace ep::ui
