// The menus, their keyboard shortcuts and what the commands do.
#include "ui/screen_parts.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <vector>

#include "core/file_browser.hpp"
#include "core/splash.hpp"
#include "core/textio.hpp"
#include "core/utf8.hpp"
#include "ui/dos_graphics.hpp"
#include "ui/mouse_furniture.hpp"

namespace ep {

// Wrap messages within the smallest supported screen, reserving room for buttons.
std::vector<std::string> message_lines(const std::string& text) {
    std::vector<std::string> lines;
    size_t cursor = 0;
    while (cursor < text.size()) {
        const size_t newline = text.find('\n', cursor);
        const size_t end = std::min(newline, text.size());
        std::vector<std::string> item_lines;
        while (cursor < end) {
            size_t length = std::min(size_t{64}, end - cursor);
            if (cursor + length < end) {
                const size_t space = text.rfind(' ', cursor + length);
                if (space != std::string::npos && space > cursor) length = space - cursor;
            }
            item_lines.push_back(text.substr(cursor, length));
            cursor += length;
            while (cursor < end && text[cursor] == ' ') ++cursor;
        }
        if (lines.size() + item_lines.size() > 15) {
            // Count remaining list entries, rather than their wrapped screen lines.
            const size_t remaining = 1 + static_cast<size_t>(
                std::count(text.begin() + static_cast<std::ptrdiff_t>(end), text.end(), '\n'));
            lines.push_back("and " + std::to_string(remaining) + " more");
            break;
        }
        lines.insert(lines.end(), item_lines.begin(), item_lines.end());
        cursor = end + 1;
    }
    return lines;
}

// Terminal Ctrl+H is Backspace; native ports can assign it here.
const std::vector<Shortcut> shortcuts = {
    {UNDO, 26, false, "Ctrl+Z"}, {REDO, 25, false, "Ctrl+Y"},
    {CUT, 24, false, "Ctrl+X"}, {COPY, 3, false, "Ctrl+C"}, {PASTE, 22, false, "Ctrl+V"},
    {SELECT_ALL, 1, false, "Ctrl+A"}, {SEARCH, 6, false, "Ctrl+F"},
    {FIND_NEXT, KEY_F(3), true, "F3"}, {NEW, 14, false, "Ctrl+N"},
    {OPEN, 15, false, "Ctrl+O"}, {SAVE, 19, false, "Ctrl+S"}, {EXIT, 17, false, "Ctrl+Q"},
    {ABOUT, KEY_F(1), true, "F1"}, {LAYOUT, 12, false, "Ctrl+L"},
    {FONT, KEY_F(2), true, "F2"}, {FONT_SIZE, KEY_F(4), true, "F4"},
    {CHARACTER, 2, false, "Ctrl+B", CharacterField::Bold},
    {CHARACTER, 20, false, "Ctrl+T", CharacterField::Italic},
    {CHARACTER, 21, false, "Ctrl+U", CharacterField::Underline},
    {CHARACTER, 4, false, "Ctrl+D", CharacterField::DoubleUnderline},
    {CHARACTER, 11, false, "Ctrl+K", CharacterField::Strike},
#if defined(_WIN32) || defined(__DJGPP__)
    {REPLACE, 8, false, "Ctrl+H"},
#endif
#if defined(__DJGPP__)
    {CHARACTER, kCtrlIKey, true, "Ctrl+I", CharacterField::Italic},
#endif
};

// Build menu marks from the current settings whenever a menu is opened.
std::vector<ui::Menu> menus(const ViewSettings& settings, const Editor& editor) {
    using ui::MenuItem;
    std::vector<ui::Menu> result = {
        {"&File", {
            {"&New", NEW, "Starts a new, empty document"},
            {"&Open...", OPEN, "Opens an existing document"},
            {"&Save", SAVE, "Saves the document"},
            {"Save &As...", SAVE_AS, "Saves the document under a new name"},
            {"", 0, ""},
            {"&Print...", PRINT, "Prints the document", false},
            {"Print Pre&view", PRINT_PREVIEW, "Shows the pages as they will print"},
            {"Printer Set&up...", PRINTER_SETUP, "Selects a printer font description"},
            {"", 0, ""},
            {"E&xit", EXIT, "Leaves Electric Platen"},
        }},
        {"&Edit", {
            {"&Undo", UNDO, "Reverses the last change", editor.can_undo(), false, "", "nothing to undo"},
            {"Re&do", REDO, "Restores the last undone change", editor.can_redo(), false, "", "nothing to redo"},
            {"", 0, ""},
            {"Cu&t", CUT, "Moves the selection to the clipboard",
             editor.has_selection(), false, "", "select text first"},
            {"&Copy", COPY, "Copies the selection to the clipboard",
             editor.has_selection(), false, "", "select text first"},
            {"&Paste", PASTE, "Inserts the clipboard's text", editor.can_paste(), false, "", "nothing copied yet"},
            {"Select &All", SELECT_ALL, "Selects the whole document",
             editor.document().end() != Position{}, false, "", "the document is empty"},
            {"", 0, ""},
            {"&Search...", SEARCH, "Finds text"},
            {"Find &Next", FIND_NEXT, "Repeats the search", !editor.search.text.empty(), false, "", "search for something first"},
            {"&Replace...", REPLACE, "Finds and replaces text"},
        }},
        {"&View", {
            {"&Layout", LAYOUT, "Edits the page with its columns side by side", true, settings.layout},
            {"&Printed Line Breaks", PRINTED_BREAKS, "Breaks lines where the chosen printer will", true, settings.printed_breaks},
            {"&Ruler", RULER, "Shows a fixed-pitch ruler above the text", true, settings.ruler},
            {"Ri&bbon", RIBBON, "Shows the current character format", true, settings.ribbon},
            {"&Status Bar", STATUS_BAR, "Shows the document position", true, settings.status_bar},
            {"Pr&eferences...", PREFERENCES, "Chooses screen details and non-printing symbols"},
        }},
        {"&Insert", {
            {"&Break...", PAGE_BREAK, "Ends a page, column or section at the cursor"},
            editor.in_note() && !editor.in_annotation()
                ? MenuItem{"Leave Foot&note", FOOTNOTE, "Goes back to the footnote's number in the text"}
                : MenuItem{"Foot&note", FOOTNOTE, "Adds a number here and lets you write the note", !editor.in_note()},
            {"&File...", INSERT_FILE, "Puts everything in another file here"},
            {"Book&mark...", BOOKMARK, "Names a place in the text, to go back to it"},
            {"Page N&umbers...", PAGE_NUMBERS, "Prints a number on every page"},
            {"", 0, ""},
            editor.in_annotation()
                ? MenuItem{"Leave &Annotation", ANNOTATION, "Goes back to the annotation's number in the text"}
                : MenuItem{"&Annotation...", ANNOTATION, "Adds a remark with your mark on it", !editor.in_note()},
            {"&Picture...", PICTURE, "Puts a link to a picture here"},
            {"", 0, ""},
            {"Inde&x Entry...", INDEX_ENTRY, "Marks words to be listed in the index", !editor.in_note()},
            {"&Index...", INDEX, "Makes or updates the index from the marked words"},
            {"&Heading...", HEADING, "Marks a paragraph for the table of contents", !editor.in_note()},
            {"Table of &Contents...", CONTENTS, "Makes or updates the list of headings"},
        }},
        {"F&ormat", {
            {"&Character...", CHARACTER, "Font, size, bold, italic, underline"},
            {"&Font", FONT, "Drops the list of fonts"},
            {"&Size", FONT_SIZE, "Drops the list of font sizes"},
            {"", 0, ""},
            {"&Paragraph...", PARAGRAPH, "Indents, alignment, spacing and paragraph keeps"},
            {"&Tabs...", TABS, "Paragraph tab stops and leaders"},
            {"Tabs on R&uler", RULER_TABS, "Sets, moves and removes tab stops on the ruler"},
            {"&Borders...", BORDERS, "Paragraph borders and shading"},
            {"", 0, ""},
            {"S&ection...", SECTION, "Section starts, columns and numbering"},
            {"&Margins...", MARGINS, "Page size and margins"},
            {"&Header/Footer...", HEADER_FOOTER, "Running paragraphs and their page positions"},
            {"", 0, ""},
            {"P&osition...", POSITION, "Paragraph frames and page positions"},
            {"", 0, ""},
            {"&Define Styles...", DEFINE_STYLES, "Add, change, delete and save definitions"},
            {"&Record Style...", RECORD_STYLE, "Record the formatting at the cursor"},
            {"App&ly Style...", APPLY_STYLES, "Choose a paragraph, character or section style"},
            {"&Attach Style Sheet...", ATTACH_STYLES, "Attach or detach paragraph and letter styles"},
        }},
        {"&Utilities", {
            {"&Spelling...", SPELLING, "Checks spelling", false},
            {"&Word Count", WORD_COUNT, "Counts words, lines and paragraphs", false},
        }},
        {"&Help", {
            {"&About Electric Platen...", ABOUT, "Shows the version and what Electric Platen is"},
        }},
    };
    for (auto& menu : result)
        for (auto& item : menu.items)
            for (const auto& shortcut : shortcuts)
                if (shortcut.command == item.command && !shortcut.field) item.shortcut = shortcut.label;
    return result;
}

std::string base_name(const std::string& path) {
    return path.empty() ? "(Untitled)" : std::filesystem::path(path).filename().string();
}

// Choose the settings location in the UI; the core only handles its plain text.
std::string settings_path(const std::string& program_path) {
    namespace fs = std::filesystem;
#if defined(__MSDOS__) || defined(__DJGPP__)
    return (fs::path(program_path).parent_path() / "ep.ini").string();
#elif defined(_WIN32)
    (void)program_path;
    const char* appdata = std::getenv("APPDATA");
    if (!appdata || !*appdata) throw std::runtime_error("APPDATA is not set; preferences cannot be saved");
    return (fs::path(appdata) / "Electric Platen" / "ep.ini").string();
#else
    (void)program_path;
    const char* config_home = std::getenv("XDG_CONFIG_HOME");
    if (config_home && *config_home) return (fs::path(config_home) / "electric-platen" / "ep.ini").string();
    const char* home = std::getenv("HOME");
    if (!home || !*home) throw std::runtime_error("HOME is not set; preferences cannot be saved");
    return (fs::path(home) / ".config" / "electric-platen" / "ep.ini").string();
#endif
}

void Screen::open_menu(int menu, bool held) {
    menu_bar_ = ui::MenuBar(menus(settings_.view, editor_));
    menu_active_ = true;
    int id = menu_bar_.run(menu, [this] { help_override_.clear(); draw_behind(); },
                       [this](const std::string& help_text) {
                           attrset(ui::attribute(ui::MESSAGE));
                           mvhline(geometry().message_row, 0, ' ', COLS);
                           ui::text(geometry().message_row, 0, help_text, COLS);
                           attrset(A_NORMAL);
                       }, held);
    menu_active_ = false;
    if (id) command(id);
}

void Screen::command(int id) {
    switch (id) {
        case UNDO: {
            const auto sheet=editor_.document().display_sheet(); editor_.undo();
            if (sheet!=editor_.document().display_sheet()) screen_valid_=false;
            break;
        }
        case REDO: {
            const auto sheet=editor_.document().display_sheet(); editor_.redo();
            if (sheet!=editor_.document().display_sheet()) screen_valid_=false;
            break;
        }
        case COPY: editor_.copy(); break;
        case CUT: editor_.cut(); break;
        case PASTE: editor_.paste(); break;
        case SELECT_ALL: editor_.select_all(); break;
        case SEARCH: case REPLACE: {
            const auto selected = editor_.selected_text();
            if (!selected.empty()) editor_.search.text = selected;
            ui::search_dialog(redraw(), editor_, id == REPLACE,
                              [this](const std::string& note) { message(note); });
            break;
        }
        case FIND_NEXT: {
            bool wrapped = false;
            if (!editor_.find_next(wrapped)) message("Text not found");
            else if (wrapped) message("Search continued from the other end");
            break;
        }
        case LAYOUT:
            settings_.view.layout = !settings_.view.layout;
            editor_.view_width(settings_.view.layout ? 1 : 0);
            first_row_ = first_column_ = 0;
            screen_valid_ = false;
            save_settings();
            break;
        case PRINTED_BREAKS:
            settings_.view.printed_breaks = !settings_.view.printed_breaks;
            apply_line_breaks();
            save_settings();
            if (settings_.view.printed_breaks && !printer_.measured())
                message("No change with " + printer_.name + ": all its letters are one screen column wide");
            break;
        case RULER: settings_.view.ruler = !settings_.view.ruler; save_settings(); break;
        case RIBBON: settings_.view.ribbon = !settings_.view.ribbon; save_settings(); break;
        case STATUS_BAR: settings_.view.status_bar = !settings_.view.status_bar; save_settings(); break;
        case PREFERENCES: preferences_dialog(); break;
        case NEW:
            if (confirm_discard()) {
                editor_.clear();
                screen_valid_ = false;
                first_row_ = first_column_ = 0;
            }
            break;
        case OPEN: do_open(); break;
        case SAVE: do_save(editor_.filename().empty()); break;
        case SAVE_AS: do_save(true); break;
        case EXIT:
            if (confirm_discard()) quit_ = true;
            break;
        case ABOUT: about(); break;
        case CHARACTER: character_dialog(); break;
        case PARAGRAPH: paragraph_dialog(); break;
        case TABS: tabs_dialog(); break;
        case RULER_TABS: ruler_keys(); break;
        case BORDERS: borders_dialog(); break;
        case MARGINS: margins_dialog(); break;
        case DEFINE_STYLES: with_styles("Define Styles", [this] { define_styles_dialog(); }); break;
        case RECORD_STYLE: with_styles("Record Style", [this] { record_styles_dialog(); }); break;
        case APPLY_STYLES: with_styles("Apply Style", [this] { apply_styles_dialog(); }); break;
        case ATTACH_STYLES: attach_styles_dialog(); break;
        case POSITION: position_dialog(); break;
        case HEADER_FOOTER: header_footer_dialog(); break;
        case SECTION: section_dialog(); break;
        case FONT: format_list(CharacterField::Font); break;
        case FONT_SIZE: format_list(CharacterField::Size); break;
        case FOOTNOTE:
            if (editor_.in_note()) editor_.other_end_of_note();
            else editor_.insert_note();
            break;
        case ANNOTATION:
            if (editor_.in_note()) editor_.other_end_of_note();
            else annotation_dialog();
            break;
        case PAGE_BREAK:
            if (editor_.in_note()) {
                ui::ask(redraw(), "Break", {"A footnote can't hold a break."}, {"OK"});
            } else if (const auto kind = ui::break_dialog(redraw())) {
                editor_.insert_break(*kind);
            }
            break;
        case INSERT_FILE: do_insert_file(); break;
        case PICTURE: picture_dialog(); break;
        case INDEX_ENTRY: index_entry_dialog(); break;
        case HEADING: heading_dialog(); break;
        case INDEX: list_dialog(ListKind::Index); break;
        case CONTENTS: list_dialog(ListKind::Contents); break;
        case PAGE_NUMBERS: page_numbers_dialog(); break;
        case BOOKMARK: {
            const auto done = ui::bookmark_dialog(redraw(), editor_);
            if (!done.empty()) message(done);
            break;
        }
        case PRINTER_SETUP: printer_dialog(); break;
        case PRINT_PREVIEW: print_preview(); break;
        default: break;
    }
}

// Cancel discards the draft, including any check boxes changed by shortcuts.
static bool has_video_modes() {
#if defined(__DJGPP__)
    return true;
#else
    return false;
#endif
}

void Screen::preferences_dialog() {
    auto draft = settings_.view;
    // Colors commits independently, even when the surrounding check boxes are cancelled.
    if (!ui::preferences_dialog(redraw(), draft, settings_.palette, [this] { save_settings(); },
            has_video_modes() ? ui::Redraw([this] { preview_screen_dialog(); }) : ui::Redraw())) return;
    if (draft == settings_.view) return;
    settings_.view = draft;
    ui::enable_mouse(draft.mouse);
    save_settings();
}

// Which of the card's graphics modes Print Preview uses. A new one is tried first: the card can't tell
// whether the monitor can show it.
void Screen::preview_screen_dialog() {
    const auto modes = ui::video_modes();
    std::vector<ui::ChoiceRow> rows{{"Preview screen", {"Automatic"}, 0}};
    for (const auto& mode : modes) {
        rows[0].options.push_back(mode.label());
        if (mode.name() == settings_.preview_screen) rows[0].chosen = static_cast<int>(rows[0].options.size()) - 1;
    }
    if (!ui::choice_dialog(redraw(), "Preview Screen", rows)) return;
    if (!rows[0].chosen) settings_.preview_screen.clear();
    else {
        const auto& mode = modes[static_cast<size_t>(rows[0].chosen) - 1];
        bool works = false;
        try {
            PageArtist artist(font_folder(), printer_, {});
            works = ui::try_video_mode(mode, artist);
            ui::enable_mouse(settings_.view.mouse);
        } catch (const std::exception& error) {
            ui::ask(redraw(), "Preview Screen", message_lines(error.what()), {"OK"});
            return;
        }
        if (!works) { message("The preview screen stays as it was"); return; }
        settings_.preview_screen = mode.name();
    }
    save_settings();
}

// The same safe file replacement used for documents prevents partial preferences.
void Screen::save_settings() {
    try {
        if (settings_path_.empty()) throw std::runtime_error("No preferences file location is available");
        std::filesystem::create_directories(std::filesystem::path(settings_path_).parent_path());
        write_file(settings_path_, format_settings(settings_));
    } catch (const std::exception& error) {
        message(std::string("Cannot save preferences: ") + error.what());
    }
}

// Styles come first: saving them under a new name changes which sheet the document names.
bool Screen::confirm_discard() {
    if (!confirm_sheet_discard()) return false;
    if (!editor_.modified()) return true;
    const int choice=ui::ask(redraw(),"Electric Platen",{"Save changes to "+base_name(editor_.filename())+"?"},{"Yes","No","Cancel"});
    if (choice==1 || (choice==0 && do_save(editor_.filename().empty()))) return true;
    editor_.reconsider_style_saves(); // Nothing was closed, so nothing was given up.
    return false;
}

void Screen::do_open() {
    if (!confirm_discard()) return;
    auto path = ui::file_dialog(redraw(), "Open", "", nullptr, &last_folder_, starting_folder_);
    if (!path) return;
    try {
        std::string note = editor_.load(*path);
        picture_looked_up_.clear();
        screen_valid_ = false;
        first_row_ = first_column_ = 0;
        if (!note.empty()) ui::ask(redraw(), "Word file limitations", message_lines(note), {"OK"});
        message(editor_.style_notice().empty() ? "Opened " + base_name(*path) : editor_.style_notice());
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Open", message_lines(error.what()), {"OK"});
    }
}

void Screen::do_insert_file() {
    const auto path = ui::file_dialog(redraw(), "Insert File", "", nullptr, &last_folder_, starting_folder_);
    if (!path) return;
    try {
        const std::string note = editor_.insert_file(*path);
        picture_looked_up_.clear();
        message(note.empty() ? "Inserted " + base_name(*path) : note);
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Insert File", message_lines(error.what()), {"OK"});
    }
}

bool Screen::do_save(bool ask_name) {
    // Save keeps the format; Save As starts with it and recognises DOC and TXT endings.
    std::string path = editor_.filename();
    Editor::FileFormat file_format = editor_.file_format();
    if (ask_name || path.empty()) {
        ui::FormatChoice choice{file_format == Editor::FileFormat::Word ? 0 : 1};
        auto chosen = ui::file_dialog(redraw(), "Save As", path, &choice, &last_folder_, starting_folder_);
        if (!chosen) return false;
        path = *chosen;
        file_format = choice.chosen == 0 ? Editor::FileFormat::Word : Editor::FileFormat::Text;
        if (path != editor_.filename() && std::filesystem::exists(path) &&
            ui::ask(redraw(), "Save As", {base_name(path) + " already exists.", "Replace it?"}, {"Yes", "No"}, 1) != 0)
            return false;
    }
    if (file_format == Editor::FileFormat::Word && editor_.word_save_blocked()) {
        // The core still enforces this rule for every caller and destination name.
        if (ui::ask(redraw(), "Save", {"This document contains content we cannot save in Word format.",
                    "Save as plain text instead?"}, {"Plain text", "Cancel"}, 1) != 0) return false;
        ui::FormatChoice choice{1};
        auto chosen = ui::file_dialog(redraw(), "Save As", path, &choice, &last_folder_, starting_folder_);
        if (!chosen) return false;
        path = *chosen;
        file_format = choice.chosen == 0 ? Editor::FileFormat::Word : Editor::FileFormat::Text;
        if (std::filesystem::exists(path) &&
            ui::ask(redraw(), "Save As", {base_name(path) + " already exists.", "Replace it?"},
                    {"Yes", "No"}, 1) != 0) return false;
    }
    try {
        std::string note = editor_.save(path, file_format, [this](const std::string& warning) {
            return ui::ask(redraw(), "Save", message_lines(warning), {"Save", "Cancel"}, 1) == 0;
        });
        message(note.empty() ? "Saved " + base_name(path) +
                                   (editor_.file_format() == Editor::FileFormat::Word ? " (Word document)" : " (text)")
                             : note);
        return true;
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Save", message_lines(error.what()), {"OK"});
        return false;
    }
}

void Screen::format_list(CharacterField field) {
    const bool fonts = field == CharacterField::Font;
    const FormatBytes format = editor_.current_display_format();
    const int current = character_value(format, field);
    std::vector<int> values;
    std::vector<std::string> entries;
    if (fonts) {
        for (const auto& font : printer_.fonts) {
            values.push_back(font.code);
            entries.push_back(font.name);
        }
        // Text in a font this printer doesn't have keeps it unless another is picked.
        if (std::find(values.begin(), values.end(), current) == values.end()) {
            values.push_back(current);
            entries.push_back(font_label(printer_, format));
        }
    } else {
        values = size_choices(current);
        for (int half_points : values) entries.push_back(points_label(half_points));
    }
    redraw()();
    // With the ribbon hidden, its boxes show in the same place while the list is open.
    const int ribbon_row = std::max(1, geometry().ribbon_row);
    const auto box = ui::ribbon_boxes(ribbon_row, ribbon_font_width())[fonts ? 0 : 1];
    const int chosen = static_cast<int>(std::find(values.begin(), values.end(), current) - values.begin());
    const auto choice = ui::drop_list(box, entries, chosen, fonts ? ui::TypedCheck() :
        [](const std::string& typed) { return half_points_from(typed).has_value(); });
    if (!choice) return;
    const int value = choice->entry >= 0 ? values[static_cast<size_t>(choice->entry)] : *half_points_from(choice->typed);
    if (value != current || editor_.has_selection()) editor_.format_character(field, value);
}

void Screen::character_dialog() {
    using Field = CharacterField;
    struct LabelledField { Field field; const char* label; };
    const std::vector<LabelledField> fields = {
        {Field::Bold, "Bold"}, {Field::Italic, "Italic"}, {Field::Underline, "Underline"},
        {Field::DoubleUnderline, "Double underline"}, {Field::Strike, "Strikethrough"},
        {Field::SmallCapitals, "Small capitals"}, {Field::Capitals, "All capitals"}, {Field::Hidden, "Hidden"},
        {Field::Baseline, "Position"}, {Field::Font, "Font"}, {Field::Size, "Size"},
    };
    const FormatBytes format = editor_.current_display_format();
    auto index_of = [](const std::vector<int>& values, int wanted) {
        return static_cast<int>(std::find(values.begin(), values.end(), wanted) - values.begin());
    };

    // What the font and position options stand for, in the order shown. If the
    // text has a font or position not on the list, it is added at the end, so
    // that opening the dialog never loses it.
    const int current_font = character_value(format, Field::Font);
    std::vector<int> font_codes;
    for (const auto& font : printer_.fonts) font_codes.push_back(font.code);
    if (std::find(font_codes.begin(), font_codes.end(), current_font) == font_codes.end())
        font_codes.push_back(current_font);

    const int current_baseline = character_value(format, Field::Baseline);
    std::vector<int> baselines = {0, 6, -6};   // half points
    const bool custom_baseline = std::find(baselines.begin(), baselines.end(), current_baseline) == baselines.end();
    if (custom_baseline) baselines.push_back(current_baseline);

    std::vector<ui::ChoiceRow> rows;
    for (const auto& [field, label] : fields) {
        ui::ChoiceRow row{label, {"Off", "On"}, character_value(format, field)};
        if (field == Field::Capitals || field == Field::SmallCapitals) {
            row.exclusive_group = 1;   // only one kind of capitals at a time
        } else if (field == Field::Baseline) {
            row.options = {"Normal", "Superscript (+3 pt)", "Subscript (-3 pt)"};
            if (custom_baseline) row.options.push_back("Custom " + std::to_string(current_baseline) + " half points");
            row.chosen = index_of(baselines, current_baseline);
        } else if (field == Field::Font) {
            row.options.clear();
            for (int font_code : font_codes)
                row.options.push_back(font_label(printer_, character_change(format, Field::Font, font_code)));
            row.chosen = index_of(font_codes, current_font);
            row.drops_list = true;
        } else if (field == Field::Size) {
            // Option 0 is 1 half point, option 1 is 2, and so on.
            row.options.clear();
            for (int half_points = 1; half_points <= 255; ++half_points)
                row.options.push_back(size_label(character_change(format, Field::Size, half_points)));
            row.chosen = std::clamp(character_value(format, Field::Size) - 1, 0, 254);
            row.drops_list = true;
            for (int half_points : size_choices(row.chosen + 1)) row.listed.push_back(half_points - 1);
            row.typed_option = [](const std::string& typed) -> std::optional<int> {
                const auto half_points = half_points_from(typed);
                return half_points ? std::optional<int>(*half_points - 1) : std::nullopt;
            };
        }
        rows.push_back(std::move(row));
    }
    if (!ui::choice_dialog(redraw(), "Format Character", rows)) return;

    // Apply only what was changed, so a selection of mixed text keeps the rest.
    for (size_t row_index = 0; row_index < rows.size(); ++row_index) {
        if (!rows[row_index].changed) continue;
        const Field field = fields[row_index].field;
        int new_value = rows[row_index].chosen;
        if (field == Field::Font) new_value = font_codes[static_cast<size_t>(new_value)];
        if (field == Field::Baseline) new_value = baselines[static_cast<size_t>(new_value)];
        if (field == Field::Size) new_value += 1;
        editor_.format_character(field, new_value);
    }
    message("Character format applied; only changed fields affect the selection");
}

void Screen::apply_line_breaks() {
    const bool wanted = settings_.view.printed_breaks && printer_.measured();
    editor_.break_lines_as(wanted ? std::make_shared<const PrinterDescription>(printer_) : nullptr);
    first_row_ = first_column_ = 0;
    screen_valid_ = false;
}

void Screen::printer_dialog() {
    try {
        std::vector<std::filesystem::path> paths;
        for (const auto& entry : std::filesystem::directory_iterator(printer_folder_))
            if (entry.is_regular_file() && entry.path().extension() == ".epf") paths.push_back(entry.path());
        std::sort(paths.begin(), paths.end());
        std::vector<PrinterDescription> printers;
        ui::ChoiceRow row{"Printer", {}, 0};
        for (const auto& path : paths) {
            printers.push_back(parse_printer(read_file(path.string())));
            row.options.push_back(printers.back().name);
            if (printers.back().name == printer_.name) row.chosen = static_cast<int>(printers.size() - 1);
        }
        if (printers.empty()) throw std::runtime_error("No printer font descriptions found");
        std::vector<ui::ChoiceRow> rows{row};
        if (ui::choice_dialog(redraw(), "Printer Setup", rows)) {
            printer_ = printers[static_cast<size_t>(rows[0].chosen)];
            apply_line_breaks();
            message("Printer fonts: " + printer_.name);
            settings_.printer = printer_.name;
            save_settings();
        }
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Printer Setup", message_lines(error.what()), {"OK"});
    }
}

void Screen::about() {
    screen_valid_ = false; // The picture covers the page.
    ui::splash(settings_.palette, EP_VERSION, false);
}
}  // namespace ep
