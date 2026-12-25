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
// Normal is there without a file, survives reopening, and changes only when someone saves over it.
static void normal_sheet_tests() {
    namespace fs = std::filesystem;
    const auto folder = fs::temp_directory_path() / "epnormal";
    fs::remove_all(folder);
    fs::create_directories(folder / "docs"); fs::create_directories(folder / "other");
    const auto normal = folder / "NORMAL.STY", document = folder / "docs" / "A.DOC";
    require(!ep::format_style_sheet(ep::normal_style_sheet()).empty());
    require(ep::is_normal_sheet_name("C:\\WORD\\normal.sty") && !ep::is_normal_sheet_name("ABNORMAL.STY"));
    ep::Editor editor;
    editor.set_normal_sheet_path(normal.string());
    editor.type(U"body");
    // Looking at the styles leaves no trace.
    editor.attach_normal_sheet();
    require(!ep::character_value(editor.current_display_format(), ep::CharacterField::Bold));
    editor.drop_unused_attachment();
    require(editor.attached_style_name().empty() && !editor.document().has_display_styles() && !editor.can_redo());
    editor.attach_normal_sheet(); editor.apply_style(88); editor.drop_unused_attachment();
    require(editor.attached_style_name() == "NORMAL.STY");
    require(ep::character_value(editor.current_display_format(), ep::CharacterField::Bold));
    editor.save(document.string(), ep::Editor::FileFormat::Word);
    editor.save((folder / "other" / "A.DOC").string(), ep::Editor::FileFormat::Word);
    require(editor.attached_style_name() == "NORMAL.STY"); // Its place doesn't depend on the document's.
    editor.load(document.string());
    require(editor.document().has_display_styles() && !editor.modified() && !fs::exists(normal));
    // Changes go to a new sheet; Normal stays, and only this document uses them.
    editor.put_style(ep::plain_style(34, "X", U"Extra"));
    require(editor.dirty_style_sheets().size() == 1);
    editor.save_style_sheet_as({}, "OWN.STY", (folder / "docs" / "OWN.STY").string());
    require(editor.attached_style_name() == "OWN.STY" && editor.modified() && editor.dirty_style_sheets().empty());
    require(!fs::exists(normal) && ep::parse_style_sheet(ep::read_file((folder / "docs" / "OWN.STY").string())).find(34));
    // Saving over Normal on purpose changes it for every document.
    editor.save_style_sheet_as({}, "NORMAL.STY", normal.string());
    ep::Editor next;
    next.set_normal_sheet_path(normal.string());
    next.attach_normal_sheet();
    require(next.document().display_sheet()->find(34));
    fs::remove_all(folder);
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
    normal_sheet_tests();
}
