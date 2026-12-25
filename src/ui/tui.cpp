// Drawing on the text screen: text, labels, buttons, boxes and sunken fields.
#include "ui/tui_parts.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "core/utf8.hpp"

namespace ep::ui {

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
    return shortcut_lower(static_cast<unsigned char>(label_text[ampersand + 1]));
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

// Draw every action row alike. Only the button that has the focus is highlighted; while the focus is
// elsewhere in the box, brackets mark the one that Enter presses.
void buttons_row(int row, int dialog_left, int dialog_width, const std::vector<std::string>& buttons,
                 int focus, int disabled, int default_button) {
    const auto areas = button_areas(row, dialog_left, dialog_width, buttons);
    for (int button_index = 0; button_index < static_cast<int>(buttons.size()); ++button_index) {
        const int column = areas[button_index].left;
        auto label = buttons[button_index];
        if (label == "Yes" || label == "No") label = "&" + label;
        const bool enter_presses = focus < 0 && button_index == default_button;
        const int base = attribute(button_index == focus ? BUTTON_SEL : BUTTON) | (button_index == disabled ? A_DIM : 0);
        draw_label(row, column, enter_presses ? "[ " + label + " ]" : "  " + label + "  ", base | (button_index == focus ? A_BOLD | A_UNDERLINE : 0));
        attrset(attribute(EDGE_DARK));
        text(row, column + width_of(strip_ampersand(label)) + 4, symbol(Symbol::HalfLower));
        for (int cell = 0; cell < width_of(strip_ampersand(label)) + 4; ++cell)
            text(row + 1, column + 1 + cell, symbol(Symbol::HalfUpper));

    }
    attrset(A_NORMAL);
}

std::vector<MouseRect> button_areas(int row, int left, int width, const std::vector<std::string>& labels) {
    int total = 0;
    for (const auto& label : labels) total += width_of(strip_ampersand(label)) + 6;
    int column = left + std::max(width - total - 3, 1);
    std::vector<MouseRect> areas;
    for (const auto& label : labels) {
        const int cells = width_of(strip_ampersand(label)) + 4;
        areas.push_back({row, column, 1, cells});
        column += cells + 2;
    }
    return areas;
}
int button_at(const MouseEvent& event, int row, int left, int width,
              const std::vector<std::string>& labels, int disabled) {
    const auto areas = button_areas(row, left, width, labels);
    for (size_t button = 0; button < areas.size(); ++button)
        if (static_cast<int>(button) != disabled && areas[button].contains(event.row, event.column))
            return static_cast<int>(button);
    return -1;
}

// The keys that work right now, on the bottom line of the screen.
void hint_line(const std::string& keys) {
    fill(LINES - 1, 0, 1, COLS, MESSAGE);
    attrset(attribute(MESSAGE));
    text(LINES - 1, 1, keys, COLS - 2);
}

int width_of(const std::string& utf8_text) { return static_cast<int>(from_utf8(utf8_text).size()); }

void put(int row, int column, const std::u32string& characters) {
    wchar_t wide[128];
    constexpr size_t longest = std::size(wide);
    for (size_t start = 0; start < characters.size(); start += longest) {
        const size_t count = std::min(longest, characters.size() - start);
        std::copy_n(characters.begin() + static_cast<std::ptrdiff_t>(start), count, wide);
        mvaddnwstr(row, column + static_cast<int>(start), wide, static_cast<int>(count));
    }
}

void text(int row, int column, const std::string& utf8_text, int max_width) {
    // Plain ASCII, nearly everything drawn, needs no decoding or temporary copies.
    wchar_t plain[128];
    if (utf8_text.size() <= std::size(plain) &&
        std::all_of(utf8_text.begin(), utf8_text.end(), [](char byte) { return static_cast<unsigned char>(byte) < 128; })) {
        std::copy(utf8_text.begin(), utf8_text.end(), plain);
        const int length = static_cast<int>(utf8_text.size());
        mvaddnwstr(row, column, plain, max_width >= 0 ? std::min(length, max_width) : length);
        return;
    }
    std::u32string characters = from_utf8(utf8_text);
    if (max_width >= 0 && static_cast<int>(characters.size()) > max_width) characters.resize(static_cast<size_t>(max_width));
    std::wstring wide_text(characters.begin(), characters.end());
    mvaddnwstr(row, column, wide_text.c_str(), static_cast<int>(wide_text.size()));
}

void fill(int row, int column, int height, int width, Pair pair) { fill(row, column, height, width, attribute(pair)); }

void fill(int row, int column, int height, int width, int attributes) {
    attrset(attributes);
    for (int row_offset = 0; row_offset < height; ++row_offset) mvhline(row + row_offset, column, ' ', width);
    attrset(A_NORMAL);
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
        attrset(edge_attribute(EDGE_LIGHT, pair)); text(top+row, left, symbol(Symbol::LeftEdge));
        attrset(edge_attribute(EDGE_DARK, pair)); text(top+row, left+width-1, symbol(Symbol::RightEdge));
    }
    attrset(edge_attribute(EDGE_DARK, pair));
    for (int column = 0; column < width; ++column) text(top+height-1, left+column, symbol(Symbol::Bottom));
    attrset(A_NORMAL);
}

}  // namespace ep::ui
