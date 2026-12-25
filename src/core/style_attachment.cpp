// Attachment commands never replace stored paragraph or character formatting.
#include "core/editor.hpp"
#include "core/style_sheet.hpp"
#include <stdexcept>
#include <filesystem>
#include "core/file_browser.hpp"

namespace ep {
// History keeps the parsed sheet, so undo does not depend on files still being present.
void Editor::restore_attachment(const Attachment& attachment) {
    word_info_.style_sheet_name = attachment.name;
    style_warning_ = attachment.warning;
    style_session_ = attachment.session;
    if (style_session_) style_session_->working = attachment.sheet;
    document_.display_styles(attachment.sheet);
    pending_format_.reset();
}

// Prevalidate before recording a single document history step.
void Editor::attach_style_sheet(const std::string& chosen_name, std::shared_ptr<const StyleSheet> sheet, const std::string& native_path) {
    std::string name = chosen_name;
    std::replace(name.begin(), name.end(), '/', '\\');
    if (name.size() >= 66 || name.find('\0') != std::string::npos)
        throw std::invalid_argument("The style sheet name must fit in 65 bytes.");
    if (name.empty() != !sheet) throw std::invalid_argument("Choose a sheet or detach it.");
    if (sheet && !sheet->info.not_understood.empty())
        throw std::invalid_argument("This style sheet contains unsupported properties.");
    if (name == word_info_.style_sheet_name && sheet == document_.display_sheet()) return;
    if (name.empty() && word_info_.style_sheet_name.empty()) return;
    std::shared_ptr<StyleSession> session;
    if (sheet) {
        std::string path = native_path.empty() ? chosen_name : native_path;
        std::replace(path.begin(), path.end(), '\\', '/');
        auto file = std::filesystem::path(path);
        if (file.is_relative() && native_path.empty() && !filename_.empty()) file = containing_folder(full_path(filename_))/file;
        session = track_style_sheet(full_path(file).lexically_normal().string(),sheet);
    }
    change("attach style sheet", [&] {
        restore_attachment({name, {}, sheet, session});
        relayout(); moved();
    });
}
} // namespace ep
