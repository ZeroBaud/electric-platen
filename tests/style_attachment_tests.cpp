// Attachment history must preserve raw references and never consult files during undo.
#include "core/editor.hpp"
#include "core/style_sheet.hpp"
#include "core/file_browser.hpp"
#include "core/textio.hpp"
#include <filesystem>
#include <stdexcept>

namespace {
// Keep this independently callable from the style test runner.
void require(bool condition) { if (!condition) throw std::runtime_error("Style attachment regression"); }
}
// No disk fixtures are needed: loading and creating sheet bytes use the tested sheet codec.
void style_attachment_tests() {
    ep::Editor editor;
    editor.type(U"body");
    const auto original = editor.document().paragraph_data(0);
    auto sheet = std::make_shared<ep::StyleSheet>();
    sheet->styles.push_back({30, "N", U"Normal", ep::character_change({}, ep::CharacterField::Bold, 1), {}});
    editor.attach_style_sheet("OURS.STY", sheet);
    require(editor.attached_style_name() == "OURS.STY");
    require(editor.document().paragraph_data(0) == original);
    require(ep::character_value(editor.current_display_format(), ep::CharacterField::Bold) == 1);
    editor.undo();
    require(editor.attached_style_name().empty() && !editor.document().has_display_styles());
    editor.redo();
    require(editor.document().display_sheet() == sheet);
    editor.attach_style_sheet("", {});
    require(!editor.document().has_display_styles());
    editor.undo();
    require(editor.document().display_sheet() == sheet);
    editor.attach_style_sheet("folder/OURS.STY", sheet);
    require(editor.attached_style_name() == "folder\\OURS.STY");
    editor.undo();
    require(editor.attached_style_name() == "OURS.STY");
    editor.redo();
    require(editor.attached_style_name() == "folder\\OURS.STY");
    editor.undo();
    size_t lost = 0;
    ep::WordInfo information;
    // Header name changes are serialized, but paragraph and letter references do not expand.
    information.style_sheet_name = editor.attached_style_name();
    auto loaded = ep::parse_word(ep::format_word(editor.document(), information, lost), information);
    require(loaded.paragraph_data(0) == original && information.style_sheet_name == "OURS.STY");
    bool rejected = false;
    try { editor.attach_style_sheet(std::string(66, 'a'), sheet); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected && editor.attached_style_name() == "OURS.STY");
    // Names count from the document's folder, but not across drives.
    require(ep::name_from_folder("/a/docs/S.STY", "/a/other").generic_string() == "../docs/S.STY");
    require(ep::name_from_folder("/a/docs/S.STY", "/a/docs").string() == "S.STY");
    if (ep::kDriveLettersNeedHelp) {
        require(ep::name_from_folder("c:/docs/S.STY", "C:/other").generic_string() == "../docs/S.STY");
        require(ep::name_from_folder("D:/docs/S.STY", "C:/other").generic_string() == "D:/docs/S.STY");
    }
    // The sheet beside the document wins over one of the same name in the current folder.
    const auto root = std::filesystem::current_path() / "attach-style-fixtures";
    std::filesystem::create_directories(root / "docs"); std::filesystem::create_directories(root / "other");
    ep::StyleSheet right, wrong;
    right.styles.push_back({30, "N", U"Right", {}, {}}); wrong.styles.push_back({30, "N", U"Wrong", {}, {}});
    ep::write_file((root / "docs/SHEET040.STY").string(), ep::format_style_sheet(right));
    ep::write_file("SHEET040.STY", ep::format_style_sheet(wrong));
    const auto remark = [](const ep::Editor& opened) { return opened.document().display_sheet()->find(30)->remark; };
    ep::Editor moving;
    moving.type(U"text");
    moving.save((root / "docs/A.DOC").string(), ep::Editor::FileFormat::Word);
    moving.attach_style_sheet("SHEET040.STY", std::make_shared<ep::StyleSheet>(right), (root / "docs/SHEET040.STY").string());
    moving.save((root / "docs/A.DOC").string(), ep::Editor::FileFormat::Word);
    require(moving.attached_style_name() == "SHEET040.STY");
    ep::Editor opened;
    opened.load((root / "docs/A.DOC").string());
    require(remark(opened) == U"Right");
    // Saving in another folder still finds the same sheet, also after undoing an edit made before it.
    opened.put_style({31, "P1", U"Added", {}, {}});
    opened.save((root / "other/A.DOC").string(), ep::Editor::FileFormat::Word);
    require(opened.attached_style_name() == "..\\docs\\SHEET040.STY");
    opened.undo();
    require(opened.attached_style_name() == "..\\docs\\SHEET040.STY" && !opened.modified());
    opened.load((root / "other/A.DOC").string());
    require(remark(opened) == U"Right");
    std::error_code ignored; // An emulator may still hold a file open.
    std::filesystem::remove("SHEET040.STY", ignored); std::filesystem::remove_all(root, ignored);
    require(ep::matches_file_filter("OURS.StY", ep::FileFilter::Styles));
    require(!ep::matches_file_filter("OURS.DOC", ep::FileFilter::Styles));
    require(ep::parse_style_sheet(ep::format_style_sheet(ep::StyleSheet{})).styles.empty());
}
