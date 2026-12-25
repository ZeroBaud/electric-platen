// Reuse the two-column file browser; sheets are parsed before changing the document.
#include "ui/screen_parts.hpp"
#include "core/style_sheet.hpp"
#include "core/textio.hpp"
#include "core/file_browser.hpp"
#include <filesystem>

namespace ep {
// Creating an empty sheet writes it immediately, so no unsaved sheet can be discarded here.
void Screen::attach_styles_dialog() {
    const int action = ui::ask(redraw(), "Style Sheet", {"Current: " + editor_.attached_style_name()}, {"Attach", "Detach", "Cancel"});
    if (action == 1) { if (!confirm_sheet_discard()) return; editor_.attach_style_sheet("", {}); screen_valid_ = false; return; }
    if (action != 0) return;
    const auto chosen = ui::file_dialog(redraw(), "Attach Style Sheet", "", nullptr, &last_folder_, starting_folder_);
    if (!chosen) return;
    try {
        std::filesystem::path path(*chosen);
        // Use a relative name when possible; the Word header has only 65 name bytes.
        std::error_code error;
        auto folder = editor_.filename().empty() ? std::filesystem::current_path() : containing_folder(full_path(editor_.filename()));
        auto relative = std::filesystem::relative(path, folder, error);
        const std::string name = !error && !relative.empty() ? relative.string() : path.string();
        if (name.size() >= 66) throw std::runtime_error("The sheet name must fit in 65 bytes; choose a closer folder.");
        if (!confirm_sheet_discard()) return;
        std::shared_ptr<StyleSheet> sheet;
        if (!std::filesystem::exists(path)) {
            if (ui::ask(redraw(), "Create Style Sheet", {"The file does not exist. Create it now?"}, {"OK", "Cancel"}) != 0) return;
            sheet = std::make_shared<StyleSheet>();
            write_file(path.string(), format_style_sheet(*sheet));
        } else sheet = std::make_shared<StyleSheet>(parse_style_sheet(read_file(path.string())));
        editor_.attach_style_sheet(name, sheet, path.string());
        screen_valid_ = false;
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Style Sheet", message_lines(error.what()), {"OK"});
    }
}
} // namespace ep
