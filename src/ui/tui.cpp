#include "ui/tui.hpp"
#include "ui/appearance.hpp"
#include "core/codepage.hpp"
#include "ui/dialog_keys.hpp"
#include "ui/file_places.hpp"
#include "core/file_browser.hpp"

#include <curses.h>

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <filesystem>
#include <string>
#include <vector>

#include "core/utf8.hpp"

namespace fs = std::filesystem;

namespace ep::ui {

namespace {

// ASCII Escape begins terminal Alt sequences.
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

// Keep shortcut attributes on the item's surface, including monochrome reverse video.
int shortcut_attribute(int base_attribute) {
    // Disabled commands must keep the same dim appearance across the entire label.
    if (base_attribute & A_DIM) return base_attribute;
    const int surface_pair = PAIR_NUMBER(base_attribute);
    Pair letter_pair = DIALOG_LETTER;
    if (surface_pair == MENU) letter_pair = MENU_LETTER;
    if (surface_pair == MENU_SEL) letter_pair = MENU_SELECTED_LETTER;
    if (surface_pair == BUTTON_SEL) letter_pair = DIALOG_SELECTED_LETTER;
    if (monochrome_theme()) return base_attribute | A_BOLD | A_UNDERLINE;
    return (base_attribute & ~A_COLOR) | COLOR_PAIR(letter_pair) | A_UNDERLINE;
}

// Draws a label with its & letter highlighted; returns its width.
int draw_label(int row, int column, const std::string& label_text, int base_attribute) {
    const int hot_attribute = shortcut_attribute(base_attribute);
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

// Decode terminal Esc prefixes here; native ports can replace this one adapter.
DialogInput read_dialog_key(int& status, wint_t& key) {
    status = get_wch(&key);
    DialogInput input;
    if (status == OK && key == kEsc) {
        key = alt_letter();
        if (!key) { input.key = DialogKey::Escape; return input; }
        input.alt = true;
    }
    if (status == OK && key == L'\t') input.key = DialogKey::Next;
    else if (status == KEY_CODE_YES && key == KEY_BTAB) input.key = DialogKey::Previous;
    else if ((status == KEY_CODE_YES && key == KEY_ENTER) ||
             (status == OK && (key == L'\n' || key == L'\r'))) input.key = DialogKey::Enter;
    else if (status == OK && key == L' ') input.key = DialogKey::Space;
    else if (status == OK && std::iswalpha(key)) input.key = DialogKey::Letter;
    input.letter = static_cast<wchar_t>(key);
    return input;
}

// Draw every action row with the same delimiters and default-button emphasis.
void buttons_row(int row, int dialog_left, int dialog_width, const std::vector<std::string>& buttons,
                 int focus, int disabled = -1, int default_button = 0) {
    int total = 0;
    for (const auto& button : buttons) total += width_of(strip_ampersand(button)) + 6;
    int column = dialog_left + std::max(dialog_width - total - 3, 1);
    for (int button_index = 0; button_index < static_cast<int>(buttons.size()); ++button_index) {
        auto label = buttons[button_index];
        if (label == "Yes" || label == "No") label = "&" + label;
        const int base = attribute(button_index == default_button || button_index == focus ? BUTTON_SEL : BUTTON) |
            (focus < 0 && button_index == default_button ? A_BOLD : 0) | (button_index == disabled ? A_DIM : 0);
        draw_label(row, column, "  " + label + "  ", base | (button_index == focus ? A_BOLD | A_UNDERLINE : 0));
        attrset(attribute(EDGE_DARK));
        text(row, column + width_of(strip_ampersand(label)) + 4, symbol(Symbol::HalfLower));
        for (int cell = 0; cell < width_of(strip_ampersand(label)) + 4; ++cell)
            text(row + 1, column + 1 + cell, symbol(Symbol::HalfUpper));
        column += width_of(strip_ampersand(label)) + 6;
    }
    attrset(A_NORMAL);
}

// Recognise the terminal and curses forms of Backspace.
bool is_backspace(int status, wint_t key) {
    return (status == KEY_CODE_YES && key == KEY_BACKSPACE) || (status != KEY_CODE_YES && (key == 127 || key == 8));
}

}  // namespace

// The keys that work right now, on the bottom line of the screen.
static void hint_line(const std::string& keys) {
    fill(LINES - 1, 0, 1, COLS, MESSAGE);
    attrset(attribute(MESSAGE));
    text(LINES - 1, 1, keys, COLS - 2);
}

bool choice_dialog(const Redraw& redraw, const std::string& title, std::vector<ChoiceRow>& rows) {
    // Tab order: the rows, then OK, then Cancel.
    const int row_count = static_cast<int>(rows.size());
    const int ok_focus = row_count;
    const int cancel_focus = row_count + 1;
    const int focus_stops = row_count + 2;
    int focus = 0;
    std::vector<std::string> plain_labels;
    for (const auto& row : rows) plain_labels.push_back(row.label);
    const auto labels = choice_labels(plain_labels);
    while (true) {
        redraw();
        const int width = std::min(COLS - 2, 64);
        const int visible_rows = std::max(1, std::min(row_count, LINES - 8));
        const int height = visible_rows + 6;   // title, blank lines, buttons and lower edge
        const int top = std::max(0, (LINES - height) / 2);
        const int left = std::max(0, (COLS - width) / 2);
        box(top, left, height, width, DIALOG, title);

        // Scroll just far enough to keep the focused row in view.
        const int first_visible = std::clamp(focus - visible_rows + 1, 0, std::max(0, row_count - visible_rows));
        for (int row_index = first_visible; row_index < std::min(row_count, first_visible + visible_rows); ++row_index) {
            const ChoiceRow& row = rows[static_cast<size_t>(row_index)];
            // One line each, so all the character formats fit on a 25-line screen.
            const int control_row = top + 2 + row_index - first_visible;
            draw_label(control_row, left+2, labels[row_index]+":", attribute(DIALOG));
            fill(control_row, left+28, 1, width-31, row_index == focus ? BUTTON_SEL : FIELD);
            attrset(attribute(row_index == focus ? BUTTON_SEL : FIELD));
            text(control_row, left+29, row.options[static_cast<size_t>(row.chosen)], width-33);
        }
        if (focus < row_count) hint_line("Up/Down  Field    Left/Right  Change    Enter  OK    Esc  Cancel");
        buttons_row(top + height - 3, left, width, {"OK", "Cancel"}, focus - ok_focus);
        curs_set(0);
        refresh();

        wint_t key = 0;
        int status = 0;
        const auto input = read_dialog_key(status, key);
        const auto action = dialog_action(input, false, focus >= ok_focus);
        if (status == ERR) continue;
        if (action == DialogAction::Cancel) return false;
        if (action == DialogAction::Accept) return focus != cancel_focus;
        if (action == DialogAction::Shortcut) {
            bool toggle = false;
            for (int row_index = 0; row_index < row_count; ++row_index) {
                if (hot_letter(labels[row_index]) != static_cast<wchar_t>(std::towlower(key))) continue;
                focus = row_index;
                // Only on/off rows toggle; two named choices still just take focus.
                toggle = rows[row_index].options == std::vector<std::string>{"Off", "On"};
                break;
            }
            if (!toggle) continue;
            status = OK;
            key = L' ';
        }
        const bool forward = (action == DialogAction::Next) || (status == KEY_CODE_YES && key == KEY_DOWN);
        const bool backward = action == DialogAction::Previous || (status == KEY_CODE_YES && key == KEY_UP);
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

// Five focus stops leave colour letters available everywhere.
enum ColorFocus { SchemeChoice, PartChoice, OkButton, CancelButton, ResetButton };
// Scratch pairs follow live pairs; the last eight-colour swatch uses pair 63.
// Keep private shortcut pairs before this range so an eight-colour screen still fits.
constexpr short kDraftPair = BUTTON_SEL + 1;
// Swatches have their own pairs so neither previews nor swatches recolour the editor.
constexpr short kSwatchPair = kDraftPair + static_cast<short>(kColorPartCount) - 3;
// Count the scheme, list and three actions.
constexpr int kColorFocusCount = ResetButton + 1;
// Colour screens need the base palette; smaller palettes use terminal attributes.
static bool usable_colors() { return has_colors() && COLORS >= kBasicColorCount; }
// Sixteen swatches require their own pairs as well as both live and draft palettes.
static int shown_color_count() {
    // Monochrome names still permit editing the whole saved palette without allocating pairs.
    if (!usable_colors()) return kColorCount;
    return COLORS >= kColorCount && COLOR_PAIRS >= kSwatchPair + kColorCount ?
        kColorCount : kBasicColorCount;
}
// Curses and DOS order their base colours differently; brightness adds eight in both.
static short terminal_color(Color color) {
    const short colors[] = {COLOR_BLACK, COLOR_RED, COLOR_GREEN, COLOR_YELLOW,
                            COLOR_BLUE, COLOR_MAGENTA, COLOR_CYAN, COLOR_WHITE};
    const int index = static_cast<int>(color);
    if (index >= kColorCount) return static_cast<short>(index);
    return colors[index % kBasicColorCount] + (index >= kBasicColorCount ? kBasicColorCount : 0);
}
// Never allocate a pair outside the terminal's advertised table.
static void install_pair(short pair, PartColor chosen, bool swatch = false) {
    if (!usable_colors() || pair >= COLOR_PAIRS) return;
    if (!swatch) chosen = display_color(chosen, COLORS >= 256 ? 256 : shown_color_count());
    init_pair(pair, terminal_color(chosen.foreground), terminal_color(chosen.background));
}
// Missing pairs use plain attributes on unusually limited terminals.
static int pair_attribute(short pair) {
    return usable_colors() && pair < COLOR_PAIRS ? COLOR_PAIR(pair) : A_NORMAL;
}
// These three samples never contain shortcut letters; reuse their private preview pairs.
static short draft_pair(ColorPart part) {
    if (part == ColorPart::Combination) return DRAFT_SELECTED_LETTER;
    if (part == ColorPart::Bold) return PREVIEW;
    if (part == ColorPart::Underline) return DRAFT_MENU_LETTER;
    return kDraftPair + static_cast<short>(part);
}
// Install only private pairs; cancelled drafts never alter live pair definitions.
static void draft_pairs(const Palette& original) {
    const auto palette=terminal_palette(original);
    for (size_t index = 0; index < kColorPartCount; ++index)
        install_pair(draft_pair(static_cast<ColorPart>(index)),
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
    int result = pair_attribute(draft_pair(surface));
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
// The compact header leaves the part editor its existing space.
static void draw_schemes(int row, int column, const Palette& palette, int focus) {
    draw_label(row,column,"Scheme: ",attribute(focus==SchemeChoice?BUTTON_SEL:DIALOG));
    attrset(attribute(DIALOG));
    text(row,column+8,std::string(scheme_name(palette.scheme))+"  (Tab to browse)");
}
// Group headings occupy rows but never become keyboard stops.
static void draw_scheme_list(int top,int left,int rows,int selected) {
    std::vector<std::pair<std::string,int>> entries;
    std::string_view previous;
    int selected_row=0;
    for(int scheme=0;scheme<kColorSchemeCount;++scheme) {
        if(scheme_group(scheme)!=previous) {
            previous=scheme_group(scheme); entries.push_back({std::string(previous),-1});
        }
        if(scheme==selected) selected_row=static_cast<int>(entries.size());
        entries.push_back({std::string(scheme_name(scheme)),scheme});
    }
    const int first=std::max(0,selected_row-rows+1);
    for(int offset=0;offset<rows;++offset) {
        const int entry=first+offset;
        attrset(attribute(FIELD)); text(top+offset,left,std::string(27,' '));
        if(entry>=static_cast<int>(entries.size())) continue;
        const auto& choice=entries[entry];
        attrset(attribute(choice.second==selected?BUTTON_SEL:FIELD)|(choice.second<0?A_BOLD:0));
        text(top+offset,left,(choice.second==selected?"* ":"  ")+choice.first,27);
    }
}
// Keep the current part visible and show explicit scroll directions on the border.
static void draw_parts(int top, int left, int rows, int selected, int focus) {
    constexpr int kListWidth = 28; // Leaves room for both named colour columns at eighty columns.
    draw_label(top-1, left+1, "Part", attribute(DIALOG));
    well(top+1, left+1, rows, kListWidth-2, static_cast<int>(kColorPartCount), std::max(0, selected-rows+1));
    const int first = std::clamp(selected - rows + 1, 0, std::max(0, static_cast<int>(kColorPartCount) - rows));
    for (int offset = 0; offset < rows && first + offset < static_cast<int>(kColorPartCount); ++offset) {
        const int index = first + offset;
        attrset(attribute(index == selected ? BUTTON_SEL : DIALOG));
        // Paint the whole row first so selection remains solid beyond short labels.
        text(top + 1 + offset, left + 1, std::string(kListWidth - 3, ' '));
        text(top + 1 + offset, left + 1, std::string(index == selected && focus == PartChoice ? "> " : "  ") +
             std::string(static_cast<ColorPart>(index) == ColorPart::CapitalsBaseline ?
                 "Small caps / baseline" : color_part_label(static_cast<ColorPart>(index))), kListWidth - 3);
    }
    attrset(attribute(DIALOG));
    // The shared scroll thumb already shows the remaining range.
}
// One stretch of a sample line, drawn in the colours of its own part.
struct SamplePiece { ColorPart part; std::string words; };
// Describe a sample as the pieces around and including the chosen part. The first piece's part
// also fills the box, so a small detail such as a highlighted button keeps its real surroundings.
static std::vector<SamplePiece> sample_pieces(ColorPart part) {
    switch (part) {
        case ColorPart::Text: return {{part, "The document contains a plain sentence."}};
        case ColorPart::Frame: return {{part, "┌──────── Document ────────┐"}};
        case ColorPart::Ribbon: return {{part, "Font:[Pica] 12 pt     Bld Ital Ul"}};
        case ColorPart::Ruler: return {{part, "[.......1.......2.......3.......]"}};
        case ColorPart::Status: return {{part, "Pg1 Li1 Co1       <F1=Help>"}};
        case ColorPart::Message: return {{part, "Esc or F10 for menus"}};
        case ColorPart::Menu: return {{part, " File   Edit   View "}};
        case ColorPart::MenuLetter:
            return {{ColorPart::Menu, " "}, {part, "F"}, {ColorPart::Menu, "ile   "}, {part, "E"},
                    {ColorPart::Menu, "dit   "}, {part, "V"}, {ColorPart::Menu, "iew"}};
        case ColorPart::MenuHighlight:
            return {{ColorPart::Menu, ""}, {part, " File "}, {ColorPart::Menu, "  Edit   View"}};
        case ColorPart::HighlightedLetter:
            return {{ColorPart::Menu, ""}, {ColorPart::MenuHighlight, " "}, {part, "F"},
                    {ColorPart::MenuHighlight, "ile "}, {ColorPart::Menu, "  Edit   View"}};
        case ColorPart::Dialog: return {{part, "File name:  ( ) Choice   [X] Option"}};
        case ColorPart::Field: return {{ColorPart::Dialog, "File name: "}, {part, "[LETTER.DOC      ]"}};
        case ColorPart::DialogHighlight:
            return {{ColorPart::Dialog, "   "}, {part, "< OK >"}, {ColorPart::Dialog, "     < Cancel >"}};
        case ColorPart::AutoBreak: return {{ColorPart::Text, ""}, {part, "────────── page 2 ──────────"}};
        case ColorPart::UserBreak: return {{ColorPart::Text, ""}, {part, "──────── page break ────────"}};
        case ColorPart::SectionBreak:
            return {{ColorPart::Text, ""}, {part, "══════ Section 2: 1 column ══════"}};
        default: break;
    }
    // Everything left is character formatting, shown as formatted words in a plain sentence.
    std::string words(color_part_label(part));
    words[0] = static_cast<char>(std::tolower(words[0]));
    return {{ColorPart::Text, "This is "}, {part, words}, {ColorPart::Text, "."}};
}
// Shortcut letters use their item's background, and its text colour if they would vanish on it.
static int sample_attribute(const Palette& palette, ColorPart part) {
    if (part != ColorPart::MenuLetter && part != ColorPart::HighlightedLetter) {
        // Combinations stand for several formats at once, so show two the screen can draw.
        const int extra = part == ColorPart::Combination ? A_BOLD | A_UNDERLINE : A_NORMAL;
        return draft_attribute(palette, part) | extra;
    }
    const auto item = part == ColorPart::MenuLetter ? ColorPart::Menu : ColorPart::MenuHighlight;
    if (!usable_colors() || palette.monochrome)
        return draft_attribute(palette, item) | A_BOLD | A_UNDERLINE;
    const short pair = part == ColorPart::MenuLetter ? DRAFT_MENU_LETTER : DRAFT_SELECTED_LETTER;
    install_pair(pair, shortcut_color(effective_color(palette, item),
        palette.parts[static_cast<size_t>(part)].foreground, COLORS >= 256 ? 256 : shown_color_count()));
    return pair_attribute(pair) | A_UNDERLINE;
}
// Show only the chosen part, in its natural setting and without gaps of dialog colour.
static void draw_sample(int top, int left, int rows, int width, const Palette& palette, ColorPart part) {
    // A sunken area, as a second raised box would cast its shadow on the description.
    attrset(attribute(DIALOG));
    text(top - 1, left, "Sample: " + std::string(color_part_label(part)), width);
    well(top + 1, left, rows, width);
    const auto pieces = sample_pieces(part);
    attrset(sample_attribute(palette, pieces.front().part));
    for (int offset = 0; offset < rows; ++offset)
        text(top + 1 + offset, left, std::string(width, ' '));
    const int row = top + 1 + rows / 2;
    // Break lines only make sense between lines of the document.
    const bool between_lines = part == ColorPart::AutoBreak || part == ColorPart::UserBreak ||
                               part == ColorPart::SectionBreak;
    if (between_lines && rows >= 3) {
        text(row - 1, left + 2, "The line before.", width - 4);
        text(row + 1, left + 2, "The line after.", width - 4);
    }
    move(row, left + 2);
    for (const auto& piece : pieces) {
        attrset(sample_attribute(palette, piece.part));
        addstr(piece.words.c_str());
    }
}
// Both channel markers stay beside their saved choices, including inherited text.
static void draw_color_grid(int top, int left, PartColor chosen, bool optional, bool inherited) {
    attrset(attribute(DIALOG));
    if (optional) text(top, left, chosen.foreground == Color::Inherit ?
        "Fore S Same as document text" : "     S Same as document text");
    constexpr int kColumnWidth = 21; // Fits two named columns beside the part list at eighty columns.
    for (int position = 0; position < shown_color_count(); ++position) {
        const auto color = color_grid_entry(position % kBasicColorCount, position / kBasicColorCount);
        const int column = left + position / kBasicColorCount * kColumnWidth;
        const int row = top + 1 + position % kBasicColorCount;
        const bool foreground = chosen.foreground == color;
        const bool background = !inherited && chosen.background == color;
        attrset(attribute(DIALOG));
        text(row, column, foreground && background ? "Both" : foreground ? "Fore" : background ? "Back" : "    ");
        text(row, column + 5, std::string(1, static_cast<char>('A' + position)));
        if (usable_colors() && kSwatchPair + static_cast<int>(color) < COLOR_PAIRS) {
            text(row, column + 6, "[");
            attrset(pair_attribute(kSwatchPair + static_cast<int>(color)));
            text(row, column + 7, "  ");
            attrset(attribute(DIALOG));
            text(row, column + 9, "]");
        }
        std::string name(color_name(color));
        name[0] = static_cast<char>(std::towupper(name[0]));
        text(row, column + (usable_colors() ? 11 : 7), name);
    }
}
// Navigation keys always move the part, leaving letters for colours at every focus stop.
static void move_part(int status, wint_t key, int rows, int& selected) {
    if (status != KEY_CODE_YES) return;
    if (key == KEY_UP) --selected;
    if (key == KEY_DOWN) ++selected;
    if (key == KEY_PPAGE) selected -= rows;
    if (key == KEY_NPAGE) selected += rows;
    if (key == KEY_HOME) selected = 0;
    if (key == KEY_END) selected = static_cast<int>(kColorPartCount) - 1;
    selected = std::clamp(selected, 0, static_cast<int>(kColorPartCount) - 1);
}
// Draw the action area and the hint for the currently focused control.
static void draw_color_actions(int row, int left, int focus, bool inherited, bool optional, bool invalid) {
    buttons_row(row, left, std::min(COLS - 2, 110), {"OK", "Cancel", "&Reset this part"}, focus - OkButton, invalid ? 0 : -1);
    attrset(attribute(DIALOG));
    // Name only keys that do something for this part and focus.
    std::string hint = "Letter: fore  ";
    if (optional) hint += "S: same  ";
    if (!inherited) hint += "Shift+letter: back  ";
    hint += focus == SchemeChoice ? "Arrows: scheme  Initial: jump" : "Up/Down: part";
    fill(LINES-1, 0, 1, COLS, MESSAGE);
    attrset(attribute(MESSAGE));
    text(LINES-1, 1, hint, COLS-2);
}
// Scheme arrows replace the draft and remember the scheme used by Reset.
static void change_scheme(wint_t key, int& last_scheme, Palette& draft) {
    if (key != KEY_LEFT && key != KEY_RIGHT && key != KEY_UP && key != KEY_DOWN) return;
    const int direction = (key == KEY_LEFT || key == KEY_UP) ? -1 : 1;
    last_scheme = (last_scheme + direction + kColorSchemeCount) % kColorSchemeCount;
    draft = color_scheme(static_cast<ColorScheme>(last_scheme));
    draft.scheme_selected = true;
}
// Apply only recognized colour keys; ignored keys must also preserve monochrome attributes.
static void change_color(wint_t key, ColorPart part, Palette& draft) {
    auto& choice = draft.parts[static_cast<size_t>(part)];
    const bool optional = part == ColorPart::Bold || part == ColorPart::Underline;
    if (optional && key == 's') choice.foreground = Color::Inherit;
    else {
        if (key > 127) return;
        const auto color = color_from_letter(static_cast<char>(key), shown_color_count());
        if (!color) return;
        if (key >= 'a' && key <= 'p') choice.foreground = *color;
        else if (key >= 'A' && key <= 'P' && !text_color_only(part)) choice.background = *color;
        else return;
    }
    if (part >= ColorPart::Italic) draft.monochrome = false;
}
// Edit a private draft; acceptance immediately persists through the owner's callback.
static bool colors_dialog(const Redraw& redraw, Palette& palette, const Redraw& save_colors) {
    auto draft = palette;
    int focus = PartChoice;
    int selected = 0;
    int last_scheme = palette.scheme;
    bool had_custom_changes = matching_scheme(palette)<0; // Keep the replacement notice after a scheme replaces edits.
    while (true) {
        had_custom_changes = had_custom_changes || matching_scheme(draft)<0;
        init_theme(draft);
        redraw();
        // Cap the dialog at a readable desktop width; leave a cell at either side.
        const int width = std::min(COLS - 2, 110);
        // The list uses all space above the buttons; the sample stays below the fixed grid.
        // Eight rows of other furniture surround a list long enough for every part.
        const int height = std::min(LINES-1, static_cast<int>(kColorPartCount) + 8);
        const int rows = height - 8;
        // Five rows fit under the grid at 25 lines; more would only add empty space.
        const int sample_rows = std::min(height - 20, 5);
        const int top = (LINES - height) / 2;
        // Two rows directly under the sample's border describe it.
        const int description_row = top + 15 + sample_rows;
        const int left = (COLS - width) / 2;
        const auto part = static_cast<ColorPart>(selected);
        const bool inherited = text_color_only(part);
        const bool optional = (part == ColorPart::Bold || part == ColorPart::Underline);
        const auto chosen = draft.parts[static_cast<size_t>(part)];
        draft_pairs(draft);
        box(top, left, height, width, DIALOG, "Colors");
        draw_schemes(top + 1, left + 2, draft, focus);
        if (focus == SchemeChoice) draw_scheme_list(top+4,left+3,rows,last_scheme);
        else draw_parts(top + 3, left + 2, rows, selected, focus);
        // Leave the longest bright-colour name inside the border at eighty columns.
        draw_color_grid(top + 3, left + 30, chosen, optional, inherited);
        draw_sample(top + 13, left + 31, sample_rows, width - 33, draft, part);
        const auto invisible = invisible_part(draft);
        const auto effective = effective_color(draft, part);
        attrset(attribute(DIALOG));
        std::string description = std::string(color_name(effective.foreground)) + " on " +
            std::string(color_name(effective.background));
        if (draft.parts[static_cast<size_t>(part)] == color_scheme(static_cast<ColorScheme>(last_scheme)).parts[static_cast<size_t>(part)])
            description = "Scheme colour";
        description[0] = static_cast<char>(std::towupper(description[0]));
        if (const auto separator = description.find(" on "); separator != std::string::npos)
            description[separator + 4] = static_cast<char>(std::towupper(description[separator + 4]));
        // Say where a colour comes from when this part does not set it itself.
        if (chosen.foreground == Color::Inherit) description += " (same as document)";
        else if (inherited) description += " (document background)";
        text(description_row, left + 31, description, width - 34);
        std::string detail = had_custom_changes ? "Scheme replaces changes; Cancel restores" : "";
        // An unreadable part blocks OK, so it takes the row before any warning.
        if (invisible) detail = std::string(color_part_label(*invisible)) + ": same colours";
        else if (!had_custom_changes && hard_to_read(effective)) detail = "Hard to read";
        text(description_row + 1, left + 31, detail, width - 34);
        draw_color_actions(top + height - 3, left, focus, inherited, optional, invisible.has_value());
        curs_set(0);
        refresh();
        wint_t key = 0;
        int status = 0;
        const auto input = read_dialog_key(status, key);
        const auto action = dialog_action(input, focus == SchemeChoice, focus >= OkButton, true);
        if (status == ERR) continue;
        if (action == DialogAction::Cancel) { init_theme(palette); return false; }
        bool press = action == DialogAction::Accept;
        if (action == DialogAction::Shortcut) {
            if (std::towlower(key) == L'r') { focus = ResetButton; press = true; }
            if (!press) continue;
        }
        if (press) {
            if (focus == CancelButton) { init_theme(palette); return false; }
            if (focus == ResetButton) reset_color_part(draft, part, static_cast<ColorScheme>(last_scheme));
            else if (!invisible) {
                palette = draft;
                init_theme(palette);
                save_colors();
                return true;
            }
            continue;
        }
        if (focus >= OkButton && status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)) {
            focus = OkButton + (focus - OkButton + (key == KEY_LEFT ? 2 : 1)) % 3;
            if (invisible && focus == OkButton) focus = key == KEY_LEFT ? ResetButton : CancelButton;
            continue;
        }
        if (action == DialogAction::Next || action == DialogAction::Previous) {
            const int direction = action == DialogAction::Next ? 1 : -1;
            focus = (focus + direction + kColorFocusCount) % kColorFocusCount;
            // An invisible draft cannot be accepted, so its disabled OK is not a stop.
            if (invisible && focus == OkButton)
                focus = (focus + direction + kColorFocusCount) % kColorFocusCount;
            continue;
        }
        if (focus == PartChoice) move_part(status, key, rows, selected);
        if (focus == SchemeChoice) {
            if (status == OK && key == L' ') change_scheme(KEY_RIGHT, last_scheme, draft);
            else if (status == KEY_CODE_YES) change_scheme(key, last_scheme, draft);
            else if (status == OK && key < 128) {
                // Repeated initials cycle through names and wrap at the end.
                for(int distance=1;distance<=kColorSchemeCount;++distance) {
                    const int candidate=(last_scheme+distance)%kColorSchemeCount;
                    if(std::towlower(scheme_name(candidate).front())==std::towlower(key)) {
                        last_scheme=candidate; draft=color_scheme(static_cast<ColorScheme>(candidate)); draft.scheme_selected=true; break;
                    }
                }
            }
            continue;
        }
        if (status == OK) change_color(key, part, draft);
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
            draw_label(top + check.row, left + 7, check.label, base);
        }
        buttons_row(top + 16, left, width, {"C&olors...", "Customize..."},
                    focus == colors_focus ? 0 : -1, 1, -1);
        attrset(attribute(DIALOG));
        // The bottom hint line leaves both button shadows unobstructed.
        buttons_row(top + 18, left, width, {"OK", "Cancel"}, focus - ok_focus);
        curs_set(0);
        refresh();
        wint_t key = 0;
        int status = 0;
        const auto input = read_dialog_key(status, key);
        const auto action = dialog_action(input, false, focus >= colors_focus);
        if (status == ERR) continue;
        if (action == DialogAction::Cancel) return false;
        if (action == DialogAction::Accept) {
            if (focus == colors_focus) { colors_dialog(redraw, palette, save_colors); continue; }
            return focus != cancel_focus;
        }
        if (focus >= colors_focus && status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)) {
            focus = colors_focus + (focus - colors_focus + (key == KEY_LEFT ? 2 : 1)) % 3;
            continue;
        }
        // Checkbox rows also accept choice arrows, matching the other column forms.
        if (focus < colors_focus && status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)) {
            status = OK;
            key = L' ';
        }
        if (action == DialogAction::Next || (status == KEY_CODE_YES && key == KEY_DOWN)) {
            focus = (focus + 1) % focus_count;
        } else if (action == DialogAction::Previous || (status == KEY_CODE_YES && key == KEY_UP)) {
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
static Palette active_palette = color_scheme(ColorScheme::Platen);

// Keep the precedence decision shared with the core tests.
Pair formatting_pair(Pair kind, bool bold, bool underline) {
    const auto part = formatting_part(active_palette, kind == TEXT ? ColorPart::Text : ColorPart::Italic,
                                      bold, underline);
    return part == ColorPart::Bold ? FORMAT_BOLD : part == ColorPart::Underline ? FORMAT_UNDERLINE : kind;
}

bool monochrome_theme() { return !usable_colors() || active_palette.monochrome; }

// Quieter or accented text on a surface. The pairs follow the swatches, so
// terminals with few pairs simply go without them.
enum class Tint : short { FieldSoft, FieldIcon, FieldAccent, PanelAccent, MenuSoft, Count };
// Which tints suit the current colours: a changed surface uses its plain ink.
static std::array<bool, static_cast<size_t>(Tint::Count)> usable_tints{};
constexpr short kTintPair = kSwatchPair + kColorCount;

// Derive quieter and accented inks on each scheme's own surfaces.
static void install_tints(const Palette& palette) {
    constexpr ColorPart surfaces[] = {ColorPart::Field, ColorPart::Field, ColorPart::Field, ColorPart::Dialog, ColorPart::Menu};
    const auto platen = color_scheme(ColorScheme::Platen);
    const auto inks = scheme_tints(palette);
    for (size_t index = 0; index < usable_tints.size(); ++index) {
        const auto part = static_cast<size_t>(surfaces[index]);
        const short pair = kTintPair + static_cast<short>(index);
        usable_tints[index] = has_colors() && COLORS >= 256 && pair < COLOR_PAIRS && !palette.monochrome &&
                              (palette.scheme != 0 || palette.parts[part] == platen.parts[part]);
        if (usable_tints[index]) install_pair(pair, inks[index]);
    }
}
// The tint's attribute, or the surface's normal one where it can't be used.
static int tinted(Tint tint, Pair surface) {
    return usable_tints[static_cast<size_t>(tint)] ? COLOR_PAIR(kTintPair + static_cast<short>(tint)) : attribute(surface);
}

void init_theme(const Palette& original) {
    active_palette = original;
    const auto palette=terminal_palette(original);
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
    // Furniture shades have the same named fallbacks as editable colours.
    // Edges take the dialog's own background, or older schemes show pale patches.
    const auto panel = effective_color(palette, ColorPart::Dialog).background;
    install_pair(EDGE_LIGHT, {scheme_shade(palette,Color::EdgeLight), panel});
    install_pair(EDGE_DARK, {scheme_shade(palette,Color::EdgeDark), panel});
    install_tints(palette);
    install_pair(SHADOW, {scheme_shade(palette,Color::ShadowInk), scheme_shade(palette,Color::ShadowBack)});
    install_pair(BUTTON, {scheme_shade(palette,Color::InkBlack), scheme_shade(palette,Color::ButtonGrey)});
    // Each surface needs its own pair because curses pairs also fix the background.
    const std::pair<Pair, ColorPart> letter_surfaces[] = {
        {MENU_LETTER, ColorPart::Menu}, {MENU_SELECTED_LETTER, ColorPart::MenuHighlight},
        {DIALOG_LETTER, ColorPart::Dialog}, {DIALOG_SELECTED_LETTER, ColorPart::DialogHighlight}
    };
    for (const auto& entry : letter_surfaces) {
        const bool highlighted = entry.first == MENU_SELECTED_LETTER || entry.first == DIALOG_SELECTED_LETTER;
        const auto letter = highlighted ? ColorPart::HighlightedLetter : ColorPart::MenuLetter;
        install_pair(entry.first, shortcut_color(effective_color(palette, entry.second),
            palette.parts[static_cast<size_t>(letter)].foreground, COLORS >= 256 ? 256 : shown_color_count()));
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

// MS 1989 Appendix CHP clr definitions also define PAP border colours.
int border_attribute(unsigned color) {
    if (!usable_colors() || monochrome_theme()) return attribute(TEXT);
    constexpr short border_pairs = 240; // Eight private pairs for stored border inks.
    // COLOR_PAIR holds eight bits, so a higher pair would wrap to another one;
    // below them lie the normal pairs and their shadowed copies.
    static_assert(border_pairs + 8 <= 256);
    static_assert(border_pairs >= 2 * (kTintPair + static_cast<short>(Tint::Count)));
    constexpr Color inks[] = {Color::Black, Color::Red, Color::Green, Color::Blue,
        Color::Magenta, Color::Magenta, Color::Yellow, Color::White};
    const auto page = effective_color(active_palette, ColorPart::Text);
    auto ink = inks[color & 7]; // PAP bclr is a three-bit colour index.
    if (color_contrast(ink, page.background) < 3.0) ink = page.foreground;
    const short pair = border_pairs + static_cast<short>(color & 7);
    if (pair >= COLOR_PAIRS) return attribute(TEXT);
    install_pair(pair, {ink, page.background});
    return COLOR_PAIR(pair);
}

// Derive a quiet page shade through the scheme's existing colour mixer.
void paragraph_shade(int row, int left, int width, unsigned percent) {
    if (!percent || !usable_colors() || COLORS < 256 || monochrome_theme()) return;
    // Beyond every other pair, with room for the shadows cast on those.
    constexpr short shade_pairs = 2048;
    const auto page = effective_color(active_palette, ColorPart::Text);
    const auto surface = paragraph_shade_color(active_palette, percent);
    for (int column = left; column < left + width; ++column) {
        cchar_t cell{};
        wchar_t characters[CCHARW_MAX]{};
        attr_t attributes = 0;
        short pair = 0;
        if (mvin_wch(row, column, &cell) == ERR) continue;
        getcchar(&cell, characters, &attributes, &pair, nullptr);
        short foreground = 0, background = 0;
        const short derived = shade_pairs + pair;
        if (derived >= COLOR_PAIRS || pair_content(pair, &foreground, &background) == ERR) continue;
        auto ink = terminal_rgb(foreground);
        if (color_contrast(ink, surface) < 4.5) ink = page.foreground;
        install_pair(derived, {ink, surface});
        setcchar(&cell, characters, attributes, derived, nullptr);
        mvadd_wch(row, column, &cell);
    }
}

// Change attributes only: covered letters remain recognisable beneath the shadow.
void shadow(int top, int left, int height, int width) {
    const auto darken = [](int row, int column) {
        if (row < 0 || row >= LINES || column < 0 || column >= COLS) return;
        cchar_t cell{};
        wchar_t characters[CCHARW_MAX]{};
        attr_t attributes = 0;
        short pair = 0;
        if (mvin_wch(row, column, &cell) == ERR) return;
        getcchar(&cell, characters, &attributes, &pair, nullptr);
        short shadow_pair=usable_colors()?SHADOW:0;
        // Preserve Platen's approved shadow; other schemes dim each covered surface.
        const short derived_pair=kTintPair+static_cast<short>(Tint::Count)+pair;
        if(usable_colors() && COLORS>=256 && active_palette.scheme>=4 && derived_pair<COLOR_PAIRS) {
            short foreground=0, background=0;
            if(pair_content(pair,&foreground,&background)!=ERR && foreground>=0 && background>=0) {
                const auto page=effective_color(active_palette,ColorPart::Text).background;
                const auto page_rgb=terminal_rgb(shade_index(page,256));
                // Contrast against white identifies the preview's dark-page branch.
                const bool dark_page=color_contrast(page_rgb,rgb_color(255,255,255))>4.2;
                install_pair(derived_pair,shadow_colors({terminal_rgb(foreground),terminal_rgb(background)},dark_page));
                shadow_pair=derived_pair;
            }
        }
        setcchar(&cell, characters, usable_colors() ? A_NORMAL : A_DIM, shadow_pair, nullptr);
        mvadd_wch(row, column, &cell);
    };
    for (int row = 1; row <= height; ++row) {
        darken(top + row, left + width);
        darken(top + row, left + width + 1);
    }
    for (int column = 2; column < width + 2; ++column) darken(top + height, left + column);
}

// A sunken field shares its rim and scroll metrics with every list.
void well(int top, int left, int height, int width, int total, int first) {
    fill(top, left, height, width, FIELD);
    for (int column = 0; column < width; ++column) {
        attrset(attribute(EDGE_DARK)); text(top-1, left+column, symbol(Symbol::Bottom));
        attrset(attribute(EDGE_LIGHT)); text(top+height, left+column, symbol(Symbol::Top));
    }
    if (height < 3 || total <= height) return;
    const auto thumb = scroll_thumb(total, height, first, height-2);
    attrset(attribute(EDGE_DARK));
    mvaddch(top, left+width-1, ACS_UARROW);
    mvaddch(top+height-1, left+width-1, ACS_DARROW);
    for (int offset = 0; offset < height-2; ++offset) {
        attrset(attribute(offset >= thumb.offset && offset < thumb.offset+thumb.length ? BUTTON_SEL : BUTTON));
        mvaddch(top+1+offset, left+width-1, ' ');
    }
}

// Raised panels use a title strip, lit left edge and shaded lower and right edges.
void box(int top, int left, int height, int width, Pair pair, const std::string& title) {
    shadow(top, left, height, width);
    fill(top, left, height, width, pair);
    if (pair == DIALOG && !title.empty() && top+height < LINES) {
        fill(LINES-1, 0, 1, COLS, MESSAGE);
        attrset(attribute(MESSAGE));
        text(LINES-1, 1, "Tab  Next    Enter  Choose    Esc  Cancel", COLS-2);
    }
    if (!title.empty()) {
        fill(top, left, 1, width, BUTTON_SEL);
        attrset(attribute(BUTTON_SEL) | A_BOLD);
        text(top, left+2, title, width-4);
    }
    for (int row = 1; row < height-1; ++row) {
        attrset(attribute(EDGE_LIGHT)); text(top+row, left, symbol(Symbol::LeftEdge));
        attrset(attribute(EDGE_DARK)); text(top+row, left+width-1, symbol(Symbol::RightEdge));
    }
    attrset(attribute(EDGE_DARK));
    for (int column = 0; column < width; ++column) text(top+height-1, left+column, symbol(Symbol::Bottom));
    attrset(A_NORMAL);
}

// --- Menu bar ---------------------------------------------------------------

int MenuBar::column_of(int menu) const {
    // Help sits at the right-hand end, as in Word; the rest from the left.
    // At 44 columns a single gap keeps every title, including Help, visible.
    int title_width = 0;
    for (const auto& entry : menus_) title_width += width_of(strip_ampersand(entry.title));
    const bool compact = title_width + static_cast<int>(menus_.size()) * 2 > COLS;
    const int gap = compact ? 1 : 3;
    int column = compact ? 0 : 2;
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
        draw_label(0, column, menus_[menu_index].title, base_attribute);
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
    for (const auto& menu_item : items) width = std::max(width, width_of(strip_ampersand(menu_item.label)) +
        (menu_item.shortcut.empty() ? 0 : width_of(menu_item.shortcut) + 3));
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
        box(1, left, count + 1, width, MENU);
        for (int item_index = 0; item_index < count; ++item_index) {
            int row = 1 + item_index;
            if (items[item_index].command == 0) {
                attrset(attribute(EDGE_DARK));
                for (int column = 1; column < width-1; ++column) text(row, left+column, "─");
                continue;
            }
            int base_attribute = item_index == item ? attribute(MENU_SEL) : attribute(MENU);
            // A grey ink shows on every terminal; some ignore the dim attribute.
            if (!items[item_index].enabled)
                base_attribute = item_index == item ? base_attribute | A_DIM : tinted(Tint::MenuSoft, MENU) | A_DIM;
            attrset(base_attribute);
            mvhline(row, left, ' ', width);
            mvaddch(row, left + 2, items[item_index].checked ? '*' : ' ');
            draw_label(row, left + 4, items[item_index].label, base_attribute);
            attrset(base_attribute);
            text(row, left + width - 2 - width_of(items[item_index].shortcut), items[item_index].shortcut);
        }
        help(items[item].enabled ? items[item].help : items[item].help + " (" + items[item].why_disabled + ")");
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

int ask(const Redraw& redraw, const std::string& title, const std::vector<std::string>& lines,
        const std::vector<std::string>& buttons, int focus) {
    int width = 0;
    for (const auto& line : lines) width = std::max(width, width_of(line));
    int buttons_width = 0;
    for (const auto& button : buttons) buttons_width += width_of(button) + 6;
    width = std::min(std::max({width + 6, buttons_width + 4, width_of(title) + 6}), COLS);
    int height = static_cast<int>(lines.size()) + 6;   // a blank line sets the buttons apart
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
        buttons_row(top + height - 3, left, width, buttons, focus);
        curs_set(0);
        refresh();
        wint_t key = 0;
        int status = 0;
        const auto input = read_dialog_key(status, key);
        const auto action = dialog_action(input, false, true);
        if (status == ERR) continue;
        const int button_count = static_cast<int>(buttons.size());
        if (action == DialogAction::Cancel) { curs_set(1); return -1; }
        if (action == DialogAction::Accept) { curs_set(1); return focus; }
        if (action == DialogAction::Next || (status == KEY_CODE_YES && key == KEY_RIGHT))
            focus = (focus + 1) % button_count;
        if (action == DialogAction::Previous || (status == KEY_CODE_YES && key == KEY_LEFT))
            focus = (focus + button_count - 1) % button_count;
        if (action == DialogAction::Shortcut) {
            for (int button_index = 0; button_index < button_count; ++button_index) {
                const auto& label = buttons[button_index];
                const wchar_t letter = label == "Yes" ? L'y' : label == "No" ? L'n' : hot_letter(label);
                if (letter && letter == static_cast<wchar_t>(std::towlower(key))) { curs_set(1); return button_index; }
            }
        }
    }
}

// Bound displayed names by cells, retaining a visible truncation mark and valid UTF-8.
static std::string clipped_file_label(const std::string& value, int cells, bool keep_end = false) {
    return shortened_name(value, cells, keep_end);
}

// Draw one independently scrolling column, with markers on its border.
static void file_list_area(int top, int left, int height, int width, const std::string& title,
                           const std::vector<std::string>& entries, int selected, int& scroll, bool focused, const std::map<std::string, FileMetadata>* metadata = nullptr) {
    draw_label(top-1, left + 1, title, attribute(DIALOG));
    if (selected < scroll) scroll = selected;
    if (selected >= scroll + height) scroll = selected - height + 1;
    const bool scrolls = static_cast<int>(entries.size()) > height; // The bar takes the last cell.
    well(top+1, left+1, height, width-2, static_cast<int>(entries.size()), scroll);
    // Entries after the separator are places, not folders of the listed folder.
    const auto separator = std::find(entries.begin(), entries.end(), "--- Places ---");
    const int place_start = metadata || separator == entries.end() ? -1 : static_cast<int>(separator - entries.begin());
    for (int row = 0; row < height && scroll + row < static_cast<int>(entries.size()); ++row) {
        attrset(scroll + row == selected ? attribute(focused ? BUTTON_SEL : FIELD) : attribute(FIELD));
        if (focused && scroll+row == selected) mvhline(top+1+row, left+1, ' ', width - (scrolls ? 3 : 2));
        else if (scroll+row == selected) attrset(attribute(FIELD) | A_UNDERLINE);
        const auto& name = entries[static_cast<size_t>(scroll+row)];
        const bool is_place = place_start >= 0 && scroll + row > place_start;
        const int name_width = metadata ? width-26 : width-5;   // a blank cell at either side
        const auto displayed = metadata ? name : name == ".." ? symbol(Symbol::Up) + " Up one level" :
            name == "--- Places ---" ? "─────────────────" :
            symbol(name == "Home" ? Symbol::Home : is_place ? Symbol::Place : Symbol::Folder) + " " + name;
        text(top + 1 + row, left + 2, clipped_file_label(displayed, name_width));
        const bool chosen = scroll + row == selected;
        if (!metadata && !chosen && name != "--- Places ---") {
            // Colour the mark alone: folders one way, places and "up" another.
            attrset(tinted(is_place || name == ".." ? Tint::FieldAccent : Tint::FieldIcon, FIELD));
            text(top + 1 + row, left + 2, displayed, 1);
        }
        if (metadata && !chosen) attrset(tinted(Tint::FieldSoft, FIELD));
        if (metadata) {
            const auto found = metadata->find(name);
            if (found != metadata->end()) {
                const auto& details = found->second;
                const auto size = details.size_known ? file_size_label(details.bytes) : "";
                text(top+1+row, left+width-19-static_cast<int>(size.size()), size);
                if (details.date_known) {
                    const auto stamp = std::chrono::round<std::chrono::seconds>(   // the two clock reads differ slightly
                        details.changed - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
                    text(top+1+row, left+width-17, file_date_label(std::chrono::system_clock::to_time_t(stamp), std::time(nullptr)), 15);
                }
            }
        }
    }
    if (entries.empty()) {
        attrset(attribute(FIELD));
        text(top + 1, left + 2, "(no matching files)", width - 4);
    }
}

// Handle list motion consistently for both columns; shared policy handles Tab, letters and acceptance.
static void file_list_motion(wint_t key, int count, int page, int& selected) {
    if (key == KEY_UP) --selected;
    else if (key == KEY_DOWN) ++selected;
    else if (key == KEY_HOME) selected = 0;
    else if (key == KEY_END) selected = count - 1;
    else if (key == KEY_PPAGE) selected -= page;
    else if (key == KEY_NPAGE) selected += page;
    selected = std::clamp(selected, 0, std::max(count - 1, 0));
}

// Draw the editable name and the path, keeping the path's most useful end visible.
static void file_name_area(int top, int left, int width, const std::u32string& name, const fs::path& folder) {
    draw_label(top + 2, left + 3, "File &name", attribute(DIALOG));
    well(top + 2, left + 14, 1, width - 17);
    attrset(attribute(FIELD));
    text(top + 2, left + 15, clipped_file_label(to_utf8(name), width - 19, true));
    attrset(attribute(DIALOG));
    std::string steps;
    for (const auto& part : folder) {
        if (!steps.empty()) steps += " " + symbol(Symbol::Step) + " ";
        steps += part.string();
    }
    text(top + 3, left + 3, "Folder");
    attrset(tinted(Tint::PanelAccent, DIALOG) | A_BOLD);
    text(top + 3, left + 14, clipped_file_label(steps, width - 17, true));
}

// Keep the options area independent of either list's height or contents.
static void file_type_area(int row, int left, int type, bool saving, bool focused) {
    draw_label(row, left+3, saving ? "Save as" : "Show", attribute(DIALOG));
    const std::vector<std::string> labels = saving ? std::vector<std::string>{"Word", "Text"} :
        std::vector<std::string>{"Documents", "Word", "Text", "All files"};
    int column = left+12;
    for (int choice = 0; choice < static_cast<int>(labels.size()); ++choice) {
        attrset(attribute(DIALOG) | (focused && choice == type ? A_UNDERLINE : 0));
        text(row, column, symbol(choice == type ? Symbol::RadioOn : Symbol::RadioOff) + " " + labels[choice]);
        column += static_cast<int>(labels[choice].size())+5;
    }
}

// Edit Unicode code points while leaving shared navigation and Ctrl keys to their existing rules.
static void edit_file_name(int status, wint_t key, std::u32string& name) {
    if (is_backspace(status, key)) { if (!name.empty()) name.pop_back(); }
    else if (status != KEY_CODE_YES && key >= 32 && key != 127)
        name.push_back(static_cast<char32_t>(key));
}

// Cycle the focused type using the choice keys shared with other dialog choices.
static bool change_file_type(int status, wint_t key, DialogInput input, int count, int& type) {
    const bool arrow = status == KEY_CODE_YES &&
        (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN);
    if (!arrow && input.key != DialogKey::Space) return false;
    const bool backwards = status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_UP);
    type = (type + (backwards ? count - 1 : 1)) % count;
    return true;
}

// Focus stops follow the visual order, with buttons last for the shared renderer.
enum FileFocus { NameFocus, FolderFocus, FilesFocus, TypeFocus, OkFocus, CancelFocus, FileFocusCount };

// Run Open or Save As using the common dialog policy and independent columns.
std::optional<std::string> file_dialog(const Redraw& redraw, const std::string& title,
                                       const std::string& initial, FormatChoice* format,
                                       std::string* last_folder, const std::string& starting_folder) {
    // Open's filter is session state, while Save As belongs to the current document.
    static int open_filter = 0;
    const std::vector<std::string> open_types = {
        "Documents (.DOC, .TXT)", "Word documents (.DOC)", "Text files (.TXT)", "All files"};
    const std::vector<std::string> save_types = {"Word document (.DOC)", "Plain text (.TXT)"};
    const auto& types = format ? save_types : open_types;
    int& type = format ? format->chosen : open_filter;
    // Resolve just the selected folder; places remain untouched until explicitly opened.
    fs::path dir = last_folder ? fs::path(*last_folder) : fs::current_path();
    if (read_folder(dir, FileFilter::All).error)
        dir = starting_folder.empty() ? fs::current_path() : fs::path(starting_folder);
    std::u32string name = from_utf8(initial);
    if (!initial.empty()) {
        const auto path = fs::absolute(initial);
        if (!read_folder(path.parent_path(), FileFilter::All).error) {
            dir = path.parent_path();
            name = from_utf8(path.filename().string());
        }
    }
    dir = dir.lexically_normal();
    const auto places = file_places();
    std::vector<std::string> folders, files;
    std::map<std::string, FileMetadata> metadata; // Only the currently listed folder supplies labels.
    std::vector<fs::path> destinations;
    int folder_selected = 0, file_selected = 0, folder_scroll = 0, file_scroll = 0;
    std::string error_message;
    // Read into a draft so a failed destination never destroys the current listing.
    auto navigate = [&](const fs::path& destination, const std::string& highlight = "") {
        const auto filter = format ? (type == 0 ? FileFilter::Word : FileFilter::Text)
                                   : static_cast<FileFilter>(type);
        const auto contents = read_folder(destination, filter);
        if (contents.error) {
            error_message = "Cannot read folder: " + contents.error.message();
            return false;
        }
        dir = destination.lexically_normal();
        if (last_folder) *last_folder = dir.string();
        folders.clear();
        destinations.clear();
        if (dir != dir.root_path()) {
            folders.push_back("..");
            destinations.push_back(parent_folder(dir).first);
        }
        for (const auto& folder : contents.folders) {
            folders.push_back(folder);
            destinations.push_back(dir / folder);
        }
        // A nonselectable separator distinguishes jump targets from local children.
        folders.push_back("--- Places ---");
        destinations.emplace_back();
        for (const auto& place : places) {
            folders.push_back(place.label);
            destinations.push_back(place.path);
        }
        files = contents.files;
        metadata = contents.metadata;
        folder_selected = file_selected = folder_scroll = file_scroll = 0;
        folder_selected = folder_selection(folders, highlight);
        if (destinations[static_cast<size_t>(folder_selected)].empty()) ++folder_selected;
        error_message.clear();
        return true;
    };
    navigate(dir);
    // Focus order is filename, folders, files, type, OK, Cancel.
    int focus = NameFocus;
    // Derive the Save As type only from recognised endings.
    auto name_type = [&] {
        if (!format) return;
        const auto ending = folded_name(fs::path(to_utf8(name)).extension().string());
        const int previous = type;
        if (ending == ".doc") type = 0;
        else if (ending == ".txt") type = 1;
        if (previous != type) navigate(dir);
    };
    name_type();
    while (true) {
        // Keep one options row separate so later options can extend the area.
        const int options_rows = 1;
        // Cap growth so columns remain easy to scan on very large terminals.
        const int width = COLS >= 110 ? 84 : 72;
        const int list_height = std::max(3, std::min(LINES - 18, 11));
        const int height = list_height + 12 + options_rows;
        const int top = std::max(0, (LINES - height) / 2), left = (COLS - width) / 2;
        // Reserve three fifths of the list space for document filenames.
        const int folder_width = (width - 6) * 3 / 8;
        const int files_left = left + folder_width + 4;
        const int field_width = width - 17;
        redraw();
        box(top, left, height, width, DIALOG, title);
        file_name_area(top, left, width, name, dir);
        file_list_area(top + 6, left + 2, list_height, folder_width, "Fol&ders",
                       folders, folder_selected, folder_scroll, focus == FolderFocus);
        file_list_area(top + 6, files_left, list_height, width - folder_width - 6, "&Files",
                       files, file_selected, file_scroll, focus == FilesFocus, &metadata);
        attrset(attribute(DIALOG));
        text(top+5, left+width-26, "Size   Changed");
        file_type_area(top + list_height + 8, left, type, format != nullptr, focus == TypeFocus);
        attrset(attribute(DIALOG));
        text(top + height - 4, left + 2, clipped_file_label(error_message, width - 4));
        attrset(attribute(EDGE_DARK));
        for (int column = 1; column < width-1; ++column) text(top+height-4, left+column, "─");
        buttons_row(top + height - 3, left, width, {format ? "Save" : "Open", "Cancel"}, focus - OkFocus);
        fill(LINES-1, 0, 1, COLS, MESSAGE);
        attrset(attribute(MESSAGE));
        text(LINES-1, 1, error_message.empty() ? "Tab  Next    Enter  " + std::string(format ? "Save" : "Open") + "    Esc  Cancel    Type a letter to jump" : error_message, COLS-2);
        curs_set(focus == NameFocus ? 1 : 0);
        if (focus == NameFocus) move(top + 2, left + 15 + std::min(width_of(to_utf8(name)), field_width - 2));
        refresh();
        wint_t key = 0;
        int status = 0;
        const auto input = read_dialog_key(status, key);
        const auto action = dialog_action(input, focus <= FilesFocus, focus >= OkFocus);
        if (status == ERR) continue;
        if (action == DialogAction::Cancel) { curs_set(1); return std::nullopt; }
        if (action == DialogAction::Shortcut) {
            const auto letter = std::towlower(key);
            if (letter == L'n') focus = NameFocus;
            else if (letter == L'd') focus = FolderFocus;
            else if (letter == L'f') focus = FilesFocus;
            else if (letter == L't') focus = TypeFocus;
            continue;
        }
        if (action == DialogAction::Next || action == DialogAction::Previous) {
            focus = (focus + (action == DialogAction::Next ? 1 : FileFocusCount - 1)) % FileFocusCount;
            continue;
        }
        if (action == DialogAction::Accept) {
            if (focus == CancelFocus) { curs_set(1); return std::nullopt; }
            if (focus == FolderFocus) {
                const auto destination = destinations[static_cast<size_t>(folder_selected)];
                if (destination.empty()) continue;
                const auto child = folders[static_cast<size_t>(folder_selected)] == ".."
                    ? parent_folder(dir).second : "";
                // Save As keeps the name while the user looks for a folder to put it in.
                if (navigate(destination, child) && !format) name.clear();
                continue;
            }
            if (focus == FilesFocus && files.empty()) continue;
            // Tab alone does not pick a file, so the name may still be what was typed.
            if (focus == FilesFocus) name = from_utf8(files[static_cast<size_t>(file_selected)]);
            if (name.empty()) { beep(); continue; }
            auto path = (dir / fs::path(to_utf8(name))).lexically_normal();
            std::error_code path_error;
            if (fs::is_directory(path, path_error)) {
                // The focus stays in the field, ready for a file name.
                if (navigate(path)) name.clear();
                continue;
            }
            if (format) path = accepted_file_path(path, type == 0, initial);
            if (last_folder) *last_folder = path.parent_path().string();
            curs_set(1);
            return path.string();
        }
        if (focus == NameFocus) {
            edit_file_name(status, key, name);
            if (status == KEY_CODE_YES && key == KEY_DOWN) focus = FolderFocus;
            name_type();
        } else if (focus == FolderFocus || focus == FilesFocus) {
            auto& selected = focus == FolderFocus ? folder_selected : file_selected;
            const auto& entries = focus == FolderFocus ? folders : files;
            if (input.key == DialogKey::Letter) selected = next_initial(entries, selected, static_cast<char>(key));
            else if (status == KEY_CODE_YES)
                file_list_motion(key, static_cast<int>(entries.size()), list_height, selected);
            if (focus == FolderFocus && destinations[static_cast<size_t>(selected)].empty()) {
                const int step = key == KEY_UP || key == KEY_PPAGE ? -1 : 1;
                selected = std::clamp(selected + step, 0, static_cast<int>(folders.size()) - 1);
            }
            if (focus == FilesFocus && !files.empty()) {
                const auto& file = files[static_cast<size_t>(selected)];
                // A letter that matches no file must not fill in whichever one is highlighted.
                const bool letter_matches = input.key == DialogKey::Letter &&
                    folded_name(file.substr(0, 1)) == folded_name(std::string(1, static_cast<char>(key)));
                const bool moved = status == KEY_CODE_YES && key != KEY_RESIZE;
                // Picking a file fills in its name for good, so Tab and OK can follow.
                if (letter_matches || moved) name = from_utf8(file);
            }
        } else if (focus == TypeFocus) {
            if (change_file_type(status, key, input, static_cast<int>(types.size()), type)) {
                if (format) name = from_utf8(change_file_ending(to_utf8(name), type == 0));
                navigate(dir);
            }
        } else if (status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)) {
            focus = focus == OkFocus ? CancelFocus : OkFocus;
        }
    }
}

}  // namespace ep::ui

namespace ep::ui {
// Keep a compact form near the bottom, leaving document text visible above it.
void search_dialog(const Redraw& redraw, Editor& editor, bool replacing,
                   const std::function<void(const std::string&)>& message) {
    // Replace has no direction to choose, so it always works towards the end.
    if (replacing) editor.search.up = false;
    int focus = 0;
    bool field_selected = true;
    size_t field_cursor = editor.search.text.size();
    const int field_count = replacing ? 2 : 1;
    const int button_start = field_count + (replacing ? 2 : 3);
    const std::vector<std::string> buttons = replacing ?
        std::vector<std::string>{"&Find Next", "&Replace", "Replace &All", "Cancel"} :
        std::vector<std::string>{"&Find Next", "Cancel"};
    const int stops = button_start + static_cast<int>(buttons.size());
    const std::vector<std::string> labels = replacing ?
        std::vector<std::string>{"&Text to find", "Replace &with", "Match &case", "Whole w&ord"} :
        std::vector<std::string>{"&Text to find", "Match &case", "Whole w&ord", "&Direction"};
    while (true) {
        redraw();
        const int width = 76, height = field_count * 3 + 9;
        // Put the box opposite the found text where the small screen permits it.
        const int top = getcury(stdscr) > LINES / 2 ? 2 : LINES - height - 2;
        const int left = (COLS - width) / 2;
        box(top, left, height, width, DIALOG, replacing ? "Replace" : "Search");
        // The part of a long text to find or replacement that fits beside its label at 80 columns.
        constexpr size_t kVisibleFieldCharacters = 48;
        const int field_left = left + 17;   // just past "Replace with: ", so both fields line up
        size_t first_visible = 0;           // scrolls the field in use, to keep the cursor in sight
        for (int control = 0; control < button_start; ++control) {
            const int row = top + 2 + (control < field_count ? control * 3 : field_count * 3 + control-field_count);
            const bool focused = control == focus;
            if (control < field_count) {
                const auto& value = control == 0 ? editor.search.text : editor.search.replacement;
                size_t first = 0;
                if (focused) {
                    const size_t cursor = field_selected ? value.size() : std::min(field_cursor, value.size());
                    if (cursor >= kVisibleFieldCharacters) first = cursor - kVisibleFieldCharacters + 1;
                    first_visible = first;
                }
                draw_label(row, left + 2, labels[control] + ":", attribute(DIALOG));
                well(row, field_left, 1, static_cast<int>(kVisibleFieldCharacters));
                attrset(attribute(FIELD));
                // Text that the next key will replace is shown highlighted, as in other programs.
                if (focused && field_selected && !value.empty()) attrset(attribute(BUTTON_SEL));
                text(row, field_left, to_utf8(value.substr(first, kVisibleFieldCharacters)));
            } else {
                std::string label = labels[control];
                if (control == field_count) label = (editor.search.match_case ? "[X] " : "[ ] ") + label;
                else if (control == field_count + 1) label = (editor.search.whole_word ? "[X] " : "[ ] ") + label;
                else label += editor.search.up ? ": Up" : ": Down";
                draw_label(row, left + 2, label, attribute(focused ? BUTTON_SEL : DIALOG));
            }
        }
        buttons_row(top + height - 3, left, width, buttons, focus - button_start);
        curs_set(focus < field_count ? 1 : 0);
        if (focus < field_count) {
            const auto& value = focus == 0 ? editor.search.text : editor.search.replacement;
            const size_t cursor = field_selected ? value.size() : std::min(field_cursor, value.size());
            move(top + 2 + focus * 3, field_left + static_cast<int>(cursor - first_visible));
        }
        refresh();
        int status = 0;
        wint_t key = 0;
        const auto input = read_dialog_key(status, key);
        const auto action = dialog_action(input, focus < field_count, focus >= button_start);
        if (action == DialogAction::Cancel) return;
        if (action == DialogAction::Next) { focus = (focus + 1) % stops; field_selected = true; continue; }
        if (action == DialogAction::Previous) { focus = (focus + stops - 1) % stops; field_selected = true; continue; }
        if (action == DialogAction::Shortcut) {
            bool handled = false;
            for (int control = 0; control < button_start; ++control)
                if (hot_letter(labels[control]) == static_cast<wchar_t>(std::towlower(key))) {
                    focus = control; handled = true;
                }
            for (int button = 0; button < static_cast<int>(buttons.size()); ++button)
                if (hot_letter(buttons[button]) == static_cast<wchar_t>(std::towlower(key))) {
                    focus = button_start + button; handled = true;
                }
            if (!handled || focus < field_count) continue;
        }
        if (action == DialogAction::Accept || (action == DialogAction::Shortcut && focus >= button_start)) {
            const int button = focus >= button_start ? focus - button_start : 0;
            if (button == static_cast<int>(buttons.size()) - 1) return;
            if (replacing && button == 2) {
                const size_t replaced = editor.replace_all();
                message(std::to_string(replaced) + (replaced == 1 ? " replacement" : " replacements"));
                continue;
            }
            if (replacing && button == 1) editor.replace();
            bool wrapped = false;
            if (!editor.find_next(wrapped)) message("Text not found");
            else if (wrapped) message("Search continued from the other end");
            if (!replacing) return;
            continue;
        }
        if (focus < field_count && !input.alt) {
            auto& value = focus == 0 ? editor.search.text : editor.search.replacement;
            if (field_selected) field_cursor = value.size();
            field_cursor = std::min(field_cursor, value.size());
            if (status == KEY_CODE_YES) {
                if (key == KEY_LEFT && field_cursor) --field_cursor;
                if (key == KEY_RIGHT && field_cursor < value.size()) ++field_cursor;
                if (key == KEY_HOME) field_cursor = 0;
                if (key == KEY_END) field_cursor = value.size();
                if (key == KEY_DC) {
                    if (field_selected) value.clear();
                    else if (field_cursor < value.size()) value.erase(field_cursor, 1);
                }
                if (key != KEY_BACKSPACE) { field_selected = false; continue; }
            }
            if (status == OK && key == 1) { field_selected = true; continue; }
            if (is_backspace(status, key)) {
                if (field_selected) value.clear();
                else if (field_cursor) value.erase(--field_cursor, 1);
                field_selected = false;
            } else if (status == OK && key >= 32 && encode_char(static_cast<char32_t>(key), 437)) {
                if (field_selected) { value.clear(); field_cursor = 0; }
                field_selected = false;
                value.insert(field_cursor++, 1, static_cast<char32_t>(key));
            }
        } else if (focus < button_start && (key == ' ' || action == DialogAction::Shortcut ||
                   (status == KEY_CODE_YES && (key == KEY_LEFT || key == KEY_RIGHT)))) {
            if (focus == field_count) editor.search.match_case = !editor.search.match_case;
            else if (focus == field_count + 1) editor.search.whole_word = !editor.search.whole_word;
            else if (!replacing) editor.search.up = !editor.search.up;
        } else if (focus >= button_start && status == KEY_CODE_YES) {
            if (key == KEY_LEFT) focus = button_start + (focus - button_start + buttons.size() - 1) % buttons.size();
            if (key == KEY_RIGHT) focus = button_start + (focus - button_start + 1) % buttons.size();
        }
    }
}
} // namespace ep::ui
