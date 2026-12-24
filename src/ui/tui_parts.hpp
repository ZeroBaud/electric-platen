#pragma once
// What the files that draw menus and boxes share among themselves. The rest of the
// program uses only tui.hpp.
#include <array>
#include <string>
#include <vector>

#include "ui/appearance.hpp"
#include "ui/curses.hpp"
#include "ui/dialog_keys.hpp"
#include "ui/tui.hpp"

namespace ep::ui {

// ASCII Escape begins terminal Alt sequences.
constexpr int kEsc = 27;

// --- Labels and buttons (tui.cpp) ---

// A label without the & that marks its hot letter.
std::string strip_ampersand(const std::string& label_text);
// The letter after the &, in lower case, or 0 if there is none.
wchar_t hot_letter(const std::string& label_text);
// Draws a label with its & letter highlighted; returns its width.
int draw_label(int row, int column, const std::string& label_text, int base_attribute);
// Draw every action row with the same delimiters and default-button emphasis.
void buttons_row(int row, int dialog_left, int dialog_width, const std::vector<std::string>& buttons,
                 int focus, int disabled = -1, int default_button = 0);
// Shared button geometry excludes the decorative shadow cell.
std::vector<MouseRect> button_areas(int row, int left, int width, const std::vector<std::string>& labels);
// Find the control under the pointer, or -1 outside the row.
int button_at(const MouseEvent& event, int row, int left, int width,
              const std::vector<std::string>& labels, int disabled = -1);
// The keys that work right now, on the bottom line of the screen.
void hint_line(const std::string& keys);

// Route modal controls on matching release. Field placement remains with the field owner.
bool control_mouse(int& status, wint_t& key, MouseButton& capture,
                   const std::vector<MouseRect>& areas, int buttons_begin, int& focus,
                   std::optional<MouseEvent>* pointer = nullptr);

// --- Keys (dialogs.cpp) ---

// After an Esc: a letter that follows at once means Alt+letter. Returns it,
// or 0 for Esc on its own.
wchar_t alt_letter();
// Decode terminal Esc prefixes here; native ports can replace this one adapter.
DialogInput read_dialog_key(int& status, wint_t& key);
// Recognise the terminal and curses forms of Backspace.
bool is_backspace(int status, wint_t key);

// --- Colours (colors.cpp) ---

// The pairs after the named ones in tui.hpp: samples in the Colors box, its swatches,
// then the tints. Keep private shortcut pairs before this range so an eight-colour
// screen still fits; its last swatch uses pair 63.
constexpr short kDraftPair = BUTTON_SEL + 1;
// Swatches have their own pairs so neither previews nor swatches recolour the editor.
constexpr short kSwatchPair = kDraftPair + static_cast<short>(kColorPartCount) - 3;
constexpr short kTintPair = kSwatchPair + kColorCount;
// Quieter or accented text on a surface. The pairs follow the swatches, so
// terminals with few pairs simply go without them.
enum class Tint : short { FieldSoft, FieldIcon, FieldAccent, PanelAccent, MenuSoft, Count };
// The sixteen colours a small screen shows now: a scheme's own on DOS with VGA, the
// standard ones elsewhere. Unused where 256 fixed colours are available.
extern ScreenColors screen_colors;
extern bool colors_matched; // Exact colours are looked up in screen_colors.
// Put sixteen colours on the screen itself, where that is possible.
void load_colors(const ScreenColors& wanted);
// Colour screens need the base palette; smaller palettes use terminal attributes.
bool usable_colors();
// Sixteen swatches require their own pairs as well as both live and draft palettes.
int shown_color_count();
// Only DOS gives the whole screen to one program. A Linux terminal's colours belong to its user.
bool may_load_colors();
// The palette as this screen can show it: 256 fixed shades need rounding first.
Palette shown_palette(const Palette& palette);
// Never allocate a pair outside the terminal's advertised table.
void install_pair(short pair, PartColor chosen, bool swatch = false);
// Missing pairs use plain attributes on unusually limited terminals.
int pair_attribute(short pair);
// The tint's attribute, or the surface's normal one where it can't be used.
int tinted(Tint tint, Pair surface);
// Raised edges are mixed for boxes. A menu of another colour uses its own quiet ink,
// or pale bands would cross it.
int edge_attribute(Pair edge, Pair surface);

// --- The Colors box (color_dialog.cpp) ---

// Edit a private draft; acceptance immediately persists through the owner's callback.
bool colors_dialog(const Redraw& redraw, Palette& palette, const Redraw& save_colors);

}  // namespace ep::ui
