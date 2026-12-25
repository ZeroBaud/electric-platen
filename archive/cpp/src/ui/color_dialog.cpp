// The Colors box: choosing a scheme and changing the colour of single parts.
#include "ui/tui_parts.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "core/utf8.hpp"

namespace ep::ui {

// Five focus stops leave colour letters available everywhere.
enum ColorFocus { SchemeChoice, PartChoice, OkButton, CancelButton, ResetButton };

// Count the scheme, list and three actions.
constexpr int kColorFocusCount = ResetButton + 1;

// These three samples never contain shortcut letters; reuse their private preview pairs.
static short draft_pair(ColorPart part) {
    if (part == ColorPart::Combination) return DRAFT_SELECTED_LETTER;
    if (part == ColorPart::Bold) return PREVIEW;
    if (part == ColorPart::Underline) return DRAFT_MENU_LETTER;
    return kDraftPair + static_cast<short>(part);
}

// Install only private pairs; cancelled drafts never alter live pair definitions.
static void draft_pairs(const Palette& original) {
    const auto palette=shown_palette(original);
    for (size_t index = 0; index < kColorPartCount; ++index)
        install_pair(draft_pair(static_cast<ColorPart>(index)),
                     effective_color(palette, static_cast<ColorPart>(index)));
    for (short index = 0; index < shown_color_count(); ++index) {
        const auto color = static_cast<Color>(index);
        // Samples show the PC's own colours on a screen that looks colours up.
        const auto sample = colors_matched ? standard_screen_colors()[static_cast<size_t>(index)] : color;
        install_pair(kSwatchPair + index, {sample, sample}, true);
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
static std::vector<std::pair<MouseRect,int>> draw_scheme_list(int top, int left, int rows, int selected) {
    std::vector<std::pair<MouseRect,int>> areas;
    constexpr int kSchemeListWidth = 27; // Matches the scheme well beside the colour grid.
    const auto entries = scheme_list_entries();
    int selected_row = 0;
    for (size_t entry = 0; entry < entries.size(); ++entry) {
        if (entries[entry].second == selected) selected_row = static_cast<int>(entry);
    }
    const int first = std::max(0, selected_row - rows + 1);
    for (int offset = 0; offset < rows; ++offset) {
        const int entry = first + offset;
        attrset(attribute(FIELD));
        text(top + offset, left, std::string(kSchemeListWidth, ' '));
        if (entry >= static_cast<int>(entries.size())) continue;
        const auto& choice = entries[entry];
        if (choice.second >= 0) areas.push_back({{top+offset,left,1,kSchemeListWidth},choice.second});
        attrset(attribute(choice.second == selected ? BUTTON_SEL : FIELD) | (choice.second < 0 ? A_DIM : 0));
        if (choice.second < 0) {
            text(top + offset, left, symbol(Symbol::BorderSingle) + symbol(Symbol::BorderSingle) + " " + choice.first + " ");
            for (int column = 4 + static_cast<int>(choice.first.size()); column < kSchemeListWidth; ++column)
                text(top + offset, left + column, symbol(Symbol::BorderSingle));
        } else {
            text(top + offset, left, (choice.second == selected ? "  * " : "    ") + choice.first, kSchemeListWidth);
        }
    }
    return areas;
}

// Keep the current part visible and show explicit scroll directions on the border.
static std::vector<std::pair<MouseRect,int>> draw_parts(int top, int left, int rows, int selected, int focus, MouseRect& bar) {
    std::vector<std::pair<MouseRect,int>> areas;
    constexpr int kListWidth = 28; // Leaves room for both named colour columns at eighty columns.
    draw_label(top-1, left+1, "Part", attribute(DIALOG));
    const MouseRect well_area{top+1,left+1,rows,kListWidth-2};
    bar = {well_area.top,well_area.left+well_area.width-1,well_area.height,1};
    well(well_area.top,well_area.left,well_area.height,well_area.width, static_cast<int>(kColorPartCount), std::max(0, selected-rows+1));
    const int first = std::clamp(selected - rows + 1, 0, std::max(0, static_cast<int>(kColorPartCount) - rows));
    for (int offset = 0; offset < rows && first + offset < static_cast<int>(kColorPartCount); ++offset) {
        const int index = first + offset;
        areas.push_back({{top+1+offset,left+1,1,kListWidth-3},index});
        attrset(attribute(index == selected ? BUTTON_SEL : DIALOG));
        // Paint the whole row first so selection remains solid beyond short labels.
        text(top + 1 + offset, left + 1, std::string(kListWidth - 3, ' '));
        text(top + 1 + offset, left + 1, std::string(index == selected && focus == PartChoice ? "> " : "  ") +
             std::string(static_cast<ColorPart>(index) == ColorPart::CapitalsBaseline ?
                 "Small caps / baseline" : color_part_label(static_cast<ColorPart>(index))), kListWidth - 3);
    }
    attrset(attribute(DIALOG));
    // The shared scroll thumb already shows the remaining range.
    return areas;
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
static std::vector<std::pair<MouseRect,wint_t>> draw_color_grid(int top, int left, PartColor chosen, bool optional, bool inherited) {
    attrset(attribute(DIALOG));
    std::vector<std::pair<MouseRect,wint_t>> areas;
    if (optional) areas.push_back({{top,left,1,27},L's'});
    if (optional) text(top, left, chosen.foreground == Color::Inherit ?
        "Fore S Same as document text" : "     S Same as document text");
    constexpr int kColumnWidth = 21; // Fits two named columns beside the part list at eighty columns.
    for (int position = 0; position < shown_color_count(); ++position) {
        const auto color = color_grid_entry(position % kBasicColorCount, position / kBasicColorCount);
        const int column = left + position / kBasicColorCount * kColumnWidth;
        const int row = top + 1 + position % kBasicColorCount;
        areas.push_back({{row,column,1,kColumnWidth},static_cast<wint_t>(L'a'+position)});
        const bool foreground = chosen.foreground == color;
        const bool background = !inherited && chosen.background == color;
        attrset(attribute(DIALOG));
        text(row, column, foreground && background ? "Both" : foreground ? "Fore" : background ? "Back" : "    ");
        text(row, column + 5, std::string(1, static_cast<char>('A' + position)));
        // With sixteen colours of its own, a scheme may have no red to show; its name must do.
        const bool shows = !colors_matched || screen_can_show(screen_colors, color);
        if (shows && usable_colors() && kSwatchPair + static_cast<int>(color) < COLOR_PAIRS) {
            text(row, column + 6, "[");
            attrset(pair_attribute(kSwatchPair + static_cast<int>(color)));
            text(row, column + 7, "  ");
            attrset(attribute(DIALOG));
            text(row, column + 9, "]");
        }
        std::string name(color_name(color));
        name[0] = static_cast<char>(shortcut_upper(name[0]));
        text(row, column + (usable_colors() ? 11 : 7), name);
    }
    return areas;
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
bool colors_dialog(const Redraw& redraw, Palette& palette, const Redraw& save_colors) {
    auto draft = palette;
    int focus = PartChoice;
    MouseButton capture; // Controls activate on their matching release.
    MouseScroll part_scroll; // The part list uses the common marker grab policy.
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
        MouseRect part_bar; // The painter returns the actual marker column for pointer dragging.
        const auto list_areas = focus == SchemeChoice ? draw_scheme_list(top+4,left+3,rows,last_scheme) :
            draw_parts(top + 3, left + 2, rows, selected, focus, part_bar);
        // Leave the longest bright-colour name inside the border at eighty columns.
        const auto color_areas = draw_color_grid(top + 3, left + 30, chosen, optional, inherited);
        draw_sample(top + 13, left + 31, sample_rows, width - 33, draft, part);
        const auto invisible = invisible_part(draft);
        const auto effective = effective_color(draft, part);
        attrset(attribute(DIALOG));
        std::string description = std::string(color_name(effective.foreground)) + " on " +
            std::string(color_name(effective.background));
        if (draft.parts[static_cast<size_t>(part)] == color_scheme(static_cast<ColorScheme>(last_scheme)).parts[static_cast<size_t>(part)])
            description = "Scheme colour";
        description[0] = static_cast<char>(shortcut_upper(description[0]));
        if (const auto separator = description.find(" on "); separator != std::string::npos)
            description[separator + 4] = static_cast<char>(shortcut_upper(description[separator + 4]));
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
        read_input:
        wint_t key = 0;
        int status = 0;
        auto input = read_dialog_key(status, key);
        if (status == KEY_CODE_YES && key == KEY_MOUSE) {
            const auto event = read_mouse();
            if (!event) goto read_input;
            int hit = button_at(*event, top+height-3, left, width, {"OK", "Cancel", "&Reset this part"}, invisible ? 0 : -1);
            if (hit >= 0) hit += OkButton;
            if (MouseRect{top+1,left+2,1,width-4}.contains(event->row,event->column)) hit = SchemeChoice;
            for (size_t entry = 0; entry < list_areas.size(); ++entry)
                if (list_areas[entry].first.contains(event->row,event->column)) hit = 100+static_cast<int>(entry);
            for (size_t color = 0; color < color_areas.size(); ++color)
                if (color_areas[color].first.contains(event->row,event->column)) hit = 200+static_cast<int>(color);
            const bool over_list = event->row >= top+4 && event->row < top+4+rows && event->column >= left+3 && event->column < left+30;
            const bool wheel = event->kind == MouseKind::WheelUp || event->kind == MouseKind::WheelDown;
            if (wheel && over_list) {
                if (focus == SchemeChoice) change_scheme(event->kind == MouseKind::WheelUp ? KEY_UP : KEY_DOWN, last_scheme, draft);
                else selected = std::clamp(selected+(event->kind == MouseKind::WheelUp ? -3 : 3),0,static_cast<int>(kColorPartCount)-1);
                if (mouse_input_waiting()) goto read_input;
                continue;
            }
            if (focus != SchemeChoice) {
                const auto bar = part_bar;
                const int first = std::clamp(selected-rows+1,0,std::max(0,static_cast<int>(kColorPartCount)-rows));
                const int next = part_scroll.update(*event,bar,true,static_cast<int>(kColorPartCount),rows,first);
                if (next != first) {
                    selected = std::min(next+rows-1,static_cast<int>(kColorPartCount)-1);
                    if (mouse_input_waiting()) goto read_input;
                    continue;
                }
                if (bar.contains(event->row,event->column)) goto read_input;
            }
            const int activated = capture.update(*event,hit);
            if (activated < 0) goto read_input;
            if (activated >= 200) {
                focus = PartChoice;
                key = color_areas[static_cast<size_t>(activated-200)].second;
                if (event->shift && key != L's') key = shortcut_upper(key);
                status = OK; input.key = DialogKey::Control;
            } else if (activated >= 100) {
                const int picked = list_areas[static_cast<size_t>(activated-100)].second;
                if (focus == SchemeChoice) { last_scheme = picked; draft = color_scheme(static_cast<ColorScheme>(picked)); draft.scheme_selected = true; }
                else { focus = PartChoice; selected = picked; }
                continue;
            } else {
                focus = activated;
                if (focus == SchemeChoice) continue;
                status = OK; key = L'\n'; input.key = DialogKey::Enter;
            }
        }
        const auto action = dialog_action(input, focus == SchemeChoice, focus >= OkButton, true);
        if (status == ERR) continue;
        if (action == DialogAction::Cancel) { init_theme(palette); return false; }
        bool press = action == DialogAction::Accept;
        if (action == DialogAction::Shortcut) {
            if (shortcut_lower(key) == L'r') { focus = ResetButton; press = true; }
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
                    if(shortcut_lower(scheme_name(candidate).front())==shortcut_lower(key)) {
                        last_scheme=candidate; draft=color_scheme(static_cast<ColorScheme>(candidate)); draft.scheme_selected=true; break;
                    }
                }
            }
            continue;
        }
        if (status == OK) change_color(key, part, draft);
    }
}

}  // namespace ep::ui
