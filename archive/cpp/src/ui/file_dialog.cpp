// The Open and Save As box.
#include "ui/tui_parts.hpp"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "ui/file_places.hpp"
#include "ui/file_mouse.hpp"
#include "core/file_browser.hpp"
#include "core/utf8.hpp"

namespace fs = std::filesystem;

namespace ep::ui {

// Bound displayed names by cells, retaining a visible truncation mark and valid UTF-8.
static std::string clipped_file_label(const std::string& value, int cells, bool keep_end = false) {
    return shortened_name(value, cells, keep_end);
}

// Draw one independently scrolling column, with markers on its border.
static MouseRect file_list_area(int top, int left, int height, int width, const std::string& title,
                           const std::vector<std::string>& entries, int selected, int& scroll, bool focused, const std::map<std::string, FileMetadata>* metadata = nullptr) {
    draw_label(top-1, left + 1, title, attribute(DIALOG));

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
    return {top+1, left+1, height, width-2};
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
static MouseRect file_name_area(int top, int left, int width, const std::u32string& name, const fs::path& folder, size_t cursor) {
    const MouseRect area{top+2,left+15,1,width-19};
    draw_label(top + 2, left + 3, "File &name", attribute(DIALOG));
    well(top + 2, left + 14, 1, width - 17);
    attrset(attribute(FIELD));
    text(area.top, area.left, to_utf8(name.substr(cursor >= static_cast<size_t>(width-19) ? cursor - (width-19) + 1 : 0, static_cast<size_t>(width-19))));
    attrset(attribute(DIALOG));
    std::string steps;
    for (const auto& part : folder) {
        if (!steps.empty()) steps += " " + symbol(Symbol::Step) + " ";
        steps += part.string();
    }
    text(top + 3, left + 3, "Folder");
    attrset(tinted(Tint::PanelAccent, DIALOG) | A_BOLD);
    text(top + 3, left + 14, clipped_file_label(steps, width - 17, true));
    return area;
}

// Keep the options area independent of either list's height or contents.
static std::vector<MouseRect> file_type_area(int row, int left, int type, bool saving,
                                             const std::vector<std::string>& labels, bool focused) {
    draw_label(row, left+3, saving ? "Save as" : "Show", attribute(DIALOG));
    std::vector<MouseRect> areas;
    int column = left+12;
    for (int choice = 0; choice < static_cast<int>(labels.size()); ++choice) {
        areas.push_back({row, column, 1, static_cast<int>(labels[choice].size())+2});
        attrset(attribute(DIALOG) | (focused && choice == type ? A_UNDERLINE : 0));
        text(row, column, symbol(choice == type ? Symbol::RadioOn : Symbol::RadioOff) + " " + labels[choice]);
        column += static_cast<int>(labels[choice].size())+5;
    }
    return areas;
}

// Edit Unicode code points while leaving shared navigation and Ctrl keys to their existing rules.
static void edit_file_name(int status, wint_t key, std::u32string& name, size_t& cursor) {
    cursor = std::min(cursor, name.size());
    if (is_backspace(status, key)) { if (cursor) name.erase(--cursor, 1); }
    else if (status == KEY_CODE_YES) {
        if (key == KEY_LEFT && cursor) --cursor;
        if (key == KEY_RIGHT && cursor < name.size()) ++cursor;
        if (key == KEY_HOME) cursor = 0;
        if (key == KEY_END) cursor = name.size();
        if (key == KEY_DC && cursor < name.size()) name.erase(cursor, 1);
    } else if (key >= 32 && key != 127) name.insert(cursor++, 1, static_cast<char32_t>(key));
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


// Run Open or Save As using the common dialog policy and independent columns.
std::optional<std::string> file_dialog(const Redraw& redraw, const std::string& title,
                                       const std::string& initial, FormatChoice* format,
                                       std::string* last_folder, const std::string& starting_folder) {
    const bool styles = title == "Attach Style Sheet" || title == "Save Styles As";
    const bool pictures = title == "Insert Picture";
    const std::string accept_label = format || title == "Save Styles As" ? "Save" : styles ? "Attach" : pictures || title == "Insert File" ? "Insert" : "Open"; // The button that finishes.
    // Open's filter is session state, while Save As belongs to the current document.
    static int open_filter = 0, picture_filter = 0, style_filter = 0;
    const std::vector<std::string> types = format ? std::vector<std::string>{"Word", "Text"} :
        styles ? std::vector<std::string>{"Style sheets", "All files"} :
        pictures ? std::vector<std::string>{"Pictures", "All files"} :
        std::vector<std::string>{"Documents", "Word", "Text", "All files"};
    int& type = format ? format->chosen : styles ? style_filter : pictures ? picture_filter : open_filter;
    // Resolve just the selected folder; places remain untouched until explicitly opened.
    fs::path dir = last_folder ? fs::path(*last_folder) : fs::current_path();
    if (read_folder(dir, FileFilter::All).error)
        dir = starting_folder.empty() ? fs::current_path() : fs::path(starting_folder);
    std::u32string name = from_utf8(initial);
    if (!initial.empty()) {
        const auto path = full_path(initial);
        if (!read_folder(containing_folder(path), FileFilter::All).error) {
            dir = containing_folder(path);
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
                                   : styles ? (type == 0 ? FileFilter::Styles : FileFilter::All)
                                   : pictures ? (type == 0 ? FileFilter::Pictures : FileFilter::All)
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
        if (!is_top_folder(dir)) {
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
        folder_scroll = folder_selected; // A remembered child stays visible after navigating up.
        error_message.clear();
        return true;
    };
    navigate(dir);
    // Focus order is filename, folders, files, type, OK, Cancel.
    int focus = NameFocus;
    FileMouse pointer; // Pointer policy reads the exact bounds returned by painting.
    size_t name_cursor = name.size(); // A field click chooses its insertion position.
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

        redraw();
        box(top, left, height, width, DIALOG, title);
        const auto name_area = file_name_area(top, left, width, name, dir, std::min(name_cursor, name.size()));
        const auto folder_area = file_list_area(top + 6, left + 2, list_height, folder_width, "Fol&ders",
                       folders, folder_selected, folder_scroll, focus == FolderFocus);
        const auto files_area = file_list_area(top + 6, files_left, list_height, width - folder_width - 6, "&Files",
                       files, file_selected, file_scroll, focus == FilesFocus, &metadata);
        attrset(attribute(DIALOG));
        text(top+5, left+width-26, "Size   Changed");
        const auto type_areas = file_type_area(top + list_height + 8, left, type, format != nullptr, types, focus == TypeFocus);
        attrset(attribute(DIALOG));
        text(top + height - 4, left + 2, clipped_file_label(error_message, width - 4));
        attrset(attribute(EDGE_DARK));
        for (int column = 1; column < width-1; ++column) text(top+height-4, left+column, "─");
        buttons_row(top + height - 3, left, width, {accept_label, "Cancel"}, focus - OkFocus);
        fill(LINES-1, 0, 1, COLS, MESSAGE);
        attrset(attribute(MESSAGE));
        text(LINES-1, 1, error_message.empty() ? "Tab  Next    Enter  " + accept_label + "    Esc  Cancel    Type a letter to jump" : error_message, COLS-2);
        curs_set(focus == NameFocus ? 1 : 0);
        name_cursor = std::min(name_cursor, name.size());
        const size_t name_first = name_cursor >= static_cast<size_t>(width-19) ? name_cursor - (width-19) + 1 : 0;
        if (focus == NameFocus) move(top + 2, left + 15 + static_cast<int>(name_cursor-name_first));
        refresh();
        read_input:
        wint_t key = 0;
        int status = 0;
        auto input = read_dialog_key(status, key);
        if (status == KEY_CODE_YES && key == KEY_MOUSE) {
            const auto event = read_mouse();
            if (!event) goto read_input;
            const FileMouseAreas areas{name_area, {folder_area,files_area},type_areas,
                button_areas(top+height-3,left,width,{accept_label,"Cancel"})};
            const auto picked = pointer.update(*event,areas,{static_cast<int>(folders.size()),static_cast<int>(files.size())},folder_scroll,file_scroll);
            if (picked.control < 0) {
                if (picked.scrolled && !mouse_input_waiting()) continue;
                goto read_input;
            }
            focus = picked.control;
            if (focus == NameFocus) { name_cursor = std::min(name.size(),name_first+static_cast<size_t>(picked.field_column)); continue; }
            if (focus == FolderFocus) folder_selected = picked.item;
            if (focus == FilesFocus) {
                file_selected = picked.item;
                name = from_utf8(files[static_cast<size_t>(file_selected)]); name_cursor = name.size();
            }
            if (focus == TypeFocus) {
                type = picked.item;
                if (format) name = from_utf8(change_file_ending(to_utf8(name),type == 0));
                name_cursor = name.size(); navigate(dir); continue;
            }
            if (!picked.accept) continue;
            status = OK; key = L'\n'; input.key = DialogKey::Enter;
        }
        const auto action = dialog_action(input, focus <= FilesFocus, focus >= OkFocus);
        if (status == ERR) continue;
        if (action == DialogAction::Cancel) { curs_set(1); return std::nullopt; }
        if (action == DialogAction::Shortcut) {
            const auto letter = shortcut_lower(key);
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
            if (styles && path.extension().empty()) path.replace_extension(".STY");
            if (format) path = accepted_file_path(path, type == 0, initial);
            if (last_folder) *last_folder = containing_folder(path).string();
            curs_set(1);
            return path.string();
        }
        if (focus == NameFocus) {
            edit_file_name(status, key, name, name_cursor);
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
            auto& scroll = focus == FolderFocus ? folder_scroll : file_scroll;
            scroll = std::clamp(scroll, std::max(0, selected-list_height+1), selected);
            if (focus == FilesFocus && !files.empty()) {
                const auto& file = files[static_cast<size_t>(selected)];
                // A letter that matches no file must not fill in whichever one is highlighted.
                const bool letter_matches = input.key == DialogKey::Letter &&
                    folded_name(file.substr(0, 1)) == folded_name(std::string(1, static_cast<char>(key)));
                const bool moved = status == KEY_CODE_YES && key != KEY_RESIZE;
                // Picking a file fills in its name for good, so Tab and OK can follow.
                if (letter_matches || moved) { name = from_utf8(file); name_cursor = name.size(); }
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
