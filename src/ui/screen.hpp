#pragma once
// The editor screen in the style of Word 5.5: menu bar, ribbon, blue document
// window with title and scroll bars, status bar and help line.
#include <cwchar>
#include <array>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "core/editor.hpp"
#include "core/printer.hpp"
#include "ui/tui.hpp"
#include "ui/view.hpp"

namespace ep {

struct LayoutCanvas; // Private curses scratch surface, defined in layout_view.cpp.

class PrintPages;
class Screen {
public:
    explicit Screen(std::string start_file, std::string printer_folder, const std::string& program_path);
    int run();
    // Release the row surface used by Layout view.
    ~Screen();

private:
    // Edit selected paragraph properties in one reversible operation.
    void paragraph_dialog();
    // Stage tab-stop edits until a single accepted document change.
    void tabs_dialog();
    // Edit paragraph borders and shading as one reversible operation.
    void borders_dialog();
    // Edit page dimensions and margins for the selected sections.
    void margins_dialog();
    // Edit section starts, columns and documented numbering settings.
    void section_dialog();
    // Edit running paragraphs using the shared mixed-value form.
    void header_footer_dialog();
    void position_dialog();
    // Choose an existing sheet, create a new empty one, or detach.
    void attach_styles_dialog();
    // Pick a style in a described list, or drop the status bar's compact list.
    void apply_styles_dialog();
    // Sheet editing is exposed only alongside complete close/save/discard handling.
    void record_styles_dialog(bool blank = false);
    // Manage definitions through the program's ordinary modal dialogs.
    void define_styles_dialog();
    bool confirm_sheet_discard();
    // Run something that needs styles. A document without a sheet gets the Normal one, but keeps it
    // only if a style was used or changed.
    void with_styles(const std::string& title, const std::function<void()>& action);
    // Save a sheet: a named one after a question, the Normal one only under another name.
    bool save_styles(const std::shared_ptr<StyleSession>& session);
    bool save_styles_as(const std::shared_ptr<StyleSession>& session);
    // What a document stores to find this sheet again.
    std::string sheet_name_for(const std::string& path) const;
    void style_dropdown();
    // Apply the Preferences draft only on OK and save accepted changes.
    void preferences_dialog();
    // Save through the safe writer, reporting failure without losing the live choices.
    void save_settings();
    // Compute the one shared rectangle for drawing, movement and cursor placement.
    ui::ViewGeometry geometry() const;
    bool named_start_file_ = false; // A named file bypasses the startup picture.
    SettingsFile settings_;       // original lines preserve future settings on save
    std::string settings_path_;    // chosen once by the UI for this platform
    bool menu_active_ = false;     // reveal a hidden menu only while it is in use
    // Draws everything except placing the cursor. Parts that look the same as
    // last time are skipped, unless something else was drawn over them.
    void draw_base();
    // Its parts, each drawn when switched on. `everything` means the screen was cleared,
    // so that nothing may be skipped as unchanged.
    std::pair<int, const void*> drawn_style_{-1, nullptr}; // The paragraph style and sheet the status bar shows.
    void draw_ribbon(const ui::ViewGeometry& view, bool everything);
    void draw_title(const ui::ViewGeometry& view, bool everything);
    void draw_ruler(const ui::ViewGeometry& view, bool everything);
    void draw_page(const ui::ViewGeometry& view, bool everything);
    void draw_scroll_bars(const ui::ViewGeometry& view);
    // Reuse the horizontal track in both views with their actual document widths.
    void draw_horizontal_bar(const ui::ViewGeometry& view, int total, bool everything = false);
    void draw_status_bar(const ui::ViewGeometry& view, bool everything);
    // The style box in the status bar, the same in both views.
    void draw_status_style(const ui::ViewGeometry& view, bool everything);
    // One row of the document window as last drawn; equal pictures need no redrawing.
    struct RowPicture {
        enum Kind { Unknown, Empty, PageRule, Text } kind = Unknown;
        uint32_t stamp = 0;          // the paragraph's stamp in the document
        uint32_t content = 0;        // checksum of the line's characters and their formatting
        uint32_t paragraph_format = 0; // number of the paragraph's formatting in the document
        int section_width = 0;       // columns of its section, for borders
        size_t page_number = 0;      // for page rules and page fields only
        size_t selected_from = 0, selected_to = 0; // selected characters of the line
        bool mark_selected = false;  // the paragraph mark at its end is selected
        Line line{};                 // where the line begins and how it is arranged
        // Whether both would put the same characters and colours on the screen.
        bool same_as(const RowPicture& other) const;
    };
    // A visible column row remembers its arrangement for cheap cursor-only redraws.
    struct LayoutPicture {
        PageLine place; // Printed location of this row.
        RowPicture picture; // Shared Draft checksum and selection description.
        int row = 0; // Screen row after vertical scrolling.
        int left = 0; // Screen left edge after horizontal scrolling.
        int width = 0; // Visible cells, clipped to the viewport.
    };
    size_t drawn_layout_first_row_ = 0, drawn_layout_first_column_ = 0; // Mouse scrolling changes origins before drawing.
    size_t drawn_layout_revision_ = 0; // Cursor-only keys reuse the entire visible page picture.
    bool drawn_layout_selected_ = false; // Clearing a selection must repaint its old highlight.
    std::string drawn_layout_status_; // Printed-page status changes independently of text rows.
    std::vector<LayoutPicture> layout_pictures_; // Visible rows only, never the document tail.
    std::vector<PageNumberMark> drawn_page_numbers_; // on the sheet edges in view
    std::optional<ui::ViewGeometry> column_geometry_; // Temporary rectangle for Draft's renderer.
    LayoutCanvas* layout_canvas_ = nullptr; // Reused scratch row; owned by this screen.
    // Paint sheet edges and gaps on some screen rows, from the first to one past the last.
    void draw_layout_background(const ui::ViewGeometry& view, int screen_top, int screen_end);
    // Move the drawn page along after scrolling a little; returns the screen rows left empty.
    std::pair<int, int> scroll_layout(const ui::ViewGeometry& view, size_t previous_row);
    // Paint the bars with printed-page totals.
    void draw_layout_bars(const ui::ViewGeometry& view, bool everything);
    // Draw the editable sheet and its screen furniture.
    void draw_layout();
    // Share Draft's complete row renderer through a clipped scratch surface.
    void draw_layout_line(const LayoutPicture& tile);
    // Describe what belongs on a window row, given the line it shows.
    // `drawn` is what the row shows now; an unchanged paragraph's checksum is taken from it.
    RowPicture picture_of(size_t row, size_t line_index, const RowPicture& drawn, const Line* fragment = nullptr) const;
    // Whether a window row still shows what it should; quicker than making its picture.
    bool row_unchanged(size_t row, size_t line_index, const RowPicture& drawn) const;
    // Put a typed letter, or the gap a deleted one leaves, on the screen before the
    // lines are worked out again. For slow computers; draw() then sets everything right.
    void show_key_first(int status, wint_t key);
    // Finish counting pages while no key is waiting. True if the screen needs drawing again.
    bool settle_while_idle();
    // Move rows that are already on the screen to where `wanted` needs them.
    void shift_drawn_rows(const std::vector<RowPicture>& wanted, int first, int last, int text_top);
    void move_drawn_rows(int first, int last, int text_top, int shift);
    void shift_scrolled_rows(int text_top);
    // A paragraph's decoded layout, remembered because neighbouring rows ask for the same one.
    const ParagraphLayout& paragraph_layout_of(size_t paragraph) const;
    mutable FormatBytes known_layout_format_;
    mutable ParagraphLayout known_layout_ = paragraph_layout({});
    void draw_row(int window_row, const RowPicture& picture, size_t line_index);
    void draw_text_line(int screen_row, const Line& line, const RowPicture& picture);
    bool picture_file_found(const std::string& name);  // looked up once, not at every redraw
    std::vector<RowPicture> drawn_rows_;   // one per window row
    // Working lists of draw_page, kept so that a key need not ask for memory again.
    std::vector<size_t> row_lines_, changed_rows_; // the line each row shows; rows to look at closely
    std::vector<RowPicture> wanted_rows_;          // what those rows should show
    size_t drawn_first_row_ = 0; // document row at the top of the window when it was last drawn
    bool screen_valid_ = false;            // false after a menu, box or splash covered the page
    int drawn_lines_ = 0, drawn_columns_ = 0;   // screen size drawn for
    size_t drawn_first_column_ = 0;
    int drawn_layout_left_ = 0; // Where Layout's text began on the screen; new margins move it.
    int drawn_page_width_ = 0;             // widest section; it decides where the page sits
    ViewSettings drawn_settings_;
    std::string drawn_help_, drawn_title_, drawn_ribbon_;
    std::array<size_t, 4> drawn_status_{};  // page, pages, line and column
    std::string drawn_printer_;
    size_t drawn_position_size_ = 0;       // characters of the numbers in the status bar
    int drawn_printer_column_ = 0;
    int drawn_ruler_left_ = 0;              // where the ruler starts in the page, in Layout view
    // Tab stops on the ruler (ruler_tabs.cpp).
    std::optional<FormatBytes> ruler_preview_; // what the ruler shows while stops are being changed
    bool drawn_ruler_preview_ = false;         // the ruler on the screen is such a preview
    std::optional<int> ruler_grab_;            // ruler cell where the mouse button went down
    int ruler_cell(int column) const;
    void preview_ruler(const std::vector<TabEdit>& edits);
    void apply_ruler(const std::vector<TabEdit>& edits, const std::string& done);
    bool ruler_mouse(const ui::MouseEvent& event);
    void ruler_keys();
    std::pair<int, uint32_t> drawn_ruler_;  // column width, and number of the paragraph's formatting
    int drawn_thumbs_[4] = {-1, -1, -1, -1};   // place and length of both scroll markers
    std::string picture_looked_up_;        // folder and name of the last picture looked for
    bool picture_found_ = false;
    void draw();                 // draw_base, cursor, refresh
    void handle_key(int status, wint_t key);
    // Route portable pointer events without adding driver work to ordinary keys.
    void handle_mouse(const ui::MouseEvent& event);
    int ribbon_font_width() const;   // cells for the font's name in the ribbon
    // Drop the ribbon's list of fonts or sizes and apply what is picked.
    void format_list(CharacterField field);
    // Scroll the viewport while retaining the stored editing position.
    void mouse_scroll(int rows, int columns = 0);
    // Paint a wheel-scrolled Draft viewport while leaving the editing position alone.
    void draw_mouse_draft();
    bool mouse_viewport_ = false; // Mouse scrolling may leave the caret outside the viewport.
    ui::MouseButton mouse_button_; // Match ribbon and close-mark releases to their presses.
    ui::MouseScroll vertical_mouse_, horizontal_mouse_; // Preserve each thumb's grab point.
    std::optional<ui::MouseEvent> edge_drag_; // Repeat edge scrolling while a held pointer stays still.
    bool mouse_selecting_ = false; // Only a press in document text starts a selection drag.
    void open_menu(int menu, bool held = false);    // -1: just highlight the bar
    void command(int id);
    bool confirm_discard();      // true if it's fine to lose unsaved edits
    void do_open();
    // Puts a chosen file into the text at the cursor.
    void do_insert_file();
    void picture_dialog();
    void page_numbers_dialog();
    void annotation_dialog();
    void index_entry_dialog();
    void heading_dialog();
    void list_dialog(ListKind kind); // Insert > Index and Table of Contents
    struct AnnotationChoices { std::string mark; bool date = false, time = false; };
    AnnotationChoices annotation_; // As last used, until the program closes.
    bool do_save(bool ask_name); // true if saved
    void about();
    void character_dialog();     // Format > Character
    void printer_dialog();       // File > Printer Setup
    void print_preview();        // File > Print Preview, until Esc
    // The same with real pages, where the screen can show them; false, with the reason, where it can't.
    bool graphic_preview(PrintPages& pages, std::string& reason);
    std::string font_folder() const;
    void preview_screen_dialog(); // DOS: Preferences > Preview Screen
    void preview_bars(int page, int pages, const std::string& keys);
    void message(const std::string& text) { message_ = text; }   // shown on the help line until the next key
    // A box may ask where the cursor is, to stay clear of the text it stands in.
    ui::Redraw redraw() { return [this] { draw_behind(); move_to_cursor(); }; }
    void move_to_cursor();
    void draw_behind();          // the whole page, for a menu or box about to cover part of it

    void apply_line_breaks(); // Follow the View menu's choice and the printer.
    PrinterDescription printer_;     // the printer whose fonts are offered
    std::string printer_folder_;     // where the .epf files are

    std::string starting_folder_; // fallback captured before any file dialog
    std::string last_folder_;     // shared by Open and Save As for this session
    Editor editor_;
    ui::MenuBar menu_bar_;
    size_t first_row_ = 0;     // first window row shown (rows include page-break lines)
    size_t first_column_ = 0;    // first column shown, for windows narrower than a line
    std::string startup_warning_; // Opening warnings wait until curses is ready.
    std::string message_;
    std::string help_override_;   // help line while a menu is open
    bool quit_ = false;
};

}  // namespace ep
