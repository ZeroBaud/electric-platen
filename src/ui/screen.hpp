#pragma once
// The editor screen in the style of Word 5.5: menu bar, ribbon, blue document
// window with title and scroll bars, status bar and help line.
#include <cwchar>
#include <string>

#include "core/editor.hpp"
#include "core/printer.hpp"
#include "ui/tui.hpp"
#include "ui/view.hpp"

namespace ep {

class Screen {
public:
    explicit Screen(std::string start_file, std::string printer_folder, const std::string& program_path);
    int run();

private:
    // Apply the Preferences draft only on OK and save accepted changes.
    void preferences_dialog();
    // Save through the safe writer, reporting failure without losing the live choices.
    void save_settings();
    // Compute the one shared rectangle for drawing, movement and cursor placement.
    ui::ViewGeometry geometry() const;
    SettingsFile settings_;       // original lines preserve future settings on save
    std::string settings_path_;    // chosen once by the UI for this platform
    bool menu_active_ = false;     // reveal a hidden menu only while it is in use
    void draw_base();            // everything except placing the cursor
    void draw();                 // draw_base, cursor, refresh
    void handle_key(int status, wint_t key);
    void open_menu(int menu);    // -1: just highlight the bar
    void command(int id);
    bool confirm_discard();      // true if it's fine to lose unsaved edits
    void do_open();
    bool do_save(bool ask_name); // true if saved
    void about();
    void character_dialog();     // Format > Character
    void printer_dialog();       // File > Printer Setup
    void message(const std::string& text) { message_ = text; }   // shown on the help line until the next key
    ui::Redraw redraw() { return [this] { draw_base(); }; }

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
