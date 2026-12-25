// Sheet versions and disk writes are independent of ordinary text editing.
#include "core/editor.hpp"
#include "core/textio.hpp"
#include "core/file_browser.hpp"
#include <algorithm>
#include <filesystem>
#include <stdexcept>

namespace ep {
// Retain a baseline even when undo moves to another attached sheet.
std::shared_ptr<StyleSession> Editor::track_style_sheet(const std::string& path, std::shared_ptr<const StyleSheet> sheet) {
    // Clean sessions with no active/history owner need not live until document close.
    std::erase_if(style_sessions_,[](const auto& old) { return old.use_count()==1 && !old->dirty(); });
    auto session=std::make_shared<StyleSession>();
    session->path=full_path(path).lexically_normal().string();
    session->saved=sheet; session->working=std::move(sheet);
    style_sessions_.push_back(session);
    return session;
}

// Called only by close/open/attach/save dialogs, never by typing or scrolling.
std::vector<std::shared_ptr<StyleSession>> Editor::dirty_style_sheets() const {
    std::vector<std::shared_ptr<StyleSession>> result;
    for (const auto& session : style_sessions_) if (session->dirty()) result.push_back(session);
    return result;
}

// Explicit No acknowledges only this version; editing or restoring another version asks again.
void Editor::decline_style_save(const std::shared_ptr<StyleSession>& session) {
    if (session) session->discarded=session->working;
}

// Format first, back up the old file and write atomically.
static void write_style_sheet(const StyleSheet& sheet, const std::filesystem::path& path) {
    const auto bytes=format_style_sheet(sheet);
    if (path.has_parent_path() && !std::filesystem::exists(path.parent_path())) std::filesystem::create_directories(path.parent_path());
    if (std::filesystem::exists(path)) {
        auto backup=path; backup.replace_extension(".BAK");
        if (folded_name(backup.string())==folded_name(path.string())) backup.replace_extension(".BK1");
        write_file(backup.string(),read_file(path.string()));
    }
    write_file(path.string(),bytes);
}

// Mark saved only on success.
void Editor::save_style_sheet(std::shared_ptr<StyleSession> session) {
    if (!session) session=style_session_;
    if (!session || !session->working || session->path.empty()) throw std::runtime_error("Attach a sheet before saving styles.");
    write_style_sheet(*session->working,session->path);
    session->saved=session->working; session->discarded.reset();
}

void Editor::save_style_sheet_as(std::shared_ptr<StyleSession> session, const std::string& name, const std::string& path) {
    if (!session) session=style_session_;
    if (!session || !session->working) throw std::runtime_error("Attach a sheet before saving styles.");
    if (full_path(path).lexically_normal().string()==session->path) { save_style_sheet(session); return; }
    const auto styles=session->working;
    if (session!=style_session_) { // Kept only for Undo; the document uses another sheet by now.
        write_style_sheet(*styles,path);
        session->discarded=styles;
        return;
    }
    if (name.empty() || name.size()>=66) throw std::invalid_argument("The style sheet name must fit in 65 bytes.");
    write_style_sheet(*styles,path);
    attach_style_sheet(name,styles,path);
    if (style_session_==session) style_session_=track_style_sheet(path,styles); // The same name in another folder.
    session->working=session->saved; session->discarded.reset();
}

// A relative name counts from the document's folder, so saving in another folder needs a new one.
std::string Editor::moved_sheet_name(const std::string& name, const std::shared_ptr<StyleSession>& session, const std::string& path) const {
    if (name.empty() || !session || session->path==normal_sheet_path_) return name;
    std::string portable=name;
    std::replace(portable.begin(),portable.end(),'\\','/');
    if (std::filesystem::path(portable).is_absolute() || starts_at_drive(portable)) return name;
    const auto old_folder=filename_.empty() ? std::filesystem::current_path() : containing_folder(full_path(filename_));
    const auto folder=containing_folder(full_path(path));
    if (folder.lexically_normal()==old_folder.lexically_normal()) return name;
    std::string moved=name_from_folder(session->path,folder).string();
    std::replace(moved.begin(),moved.end(),'/','\\');
    return moved.size()<66 ? moved : name; // Word's header has room for 65 bytes.
}

// Replacing definitions is a rare full display invalidation, recorded with the attachment history.
void Editor::replace_style_sheet(std::shared_ptr<const StyleSheet> sheet) {
    change("style sheet edit",[&] {
        const auto pending=pending_format_;
        restore_attachment({word_info_.style_sheet_name,{},sheet,style_session_});
        pending_format_=pending; refresh_pending_style();
        relayout(); moved();
    });
}
} // namespace ep
