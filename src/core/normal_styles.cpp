// The Normal style sheet: styles every document can use without attaching a sheet first.
// It is built in, so it can't get lost. A NORMAL.STY beside the settings file, which exists only
// if someone deliberately saved one, replaces it.
#include "core/editor.hpp"
#include "core/file_browser.hpp"
#include "core/style_sheet.hpp"
#include "core/textio.hpp"

#include <algorithm>
#include <filesystem>
#include <stdexcept>

namespace ep {
Style plain_style(int code, const std::string& key, const std::u32string& remark) {
    Style style{code, key, remark, FormatBytes(1, '\0'), {}};
    if (style.kind() == StyleKind::Paragraph) {
        style.paragraph = paragraph_prefix({}, 108);
        style.paragraph[0] = static_cast<char>(code * 2);
        style.paragraph[2] = static_cast<char>(code);
    } else if (style.kind() == StyleKind::Section) {
        SectionProperties properties;
        properties.style = static_cast<unsigned>(code);
        style.paragraph = encode_section(properties);
    }
    return style;
}

StyleSheet normal_style_sheet() {
    using Letters = std::vector<std::pair<CharacterField, int>>;
    using Paragraph = std::vector<std::pair<ParagraphField, int>>;
    constexpr int line = 240, half_inch = 720, points = 2; // Twips, and the half points of a size.
    StyleSheet sheet;
    sheet.info.author = "Electric Platen";
    const auto add = [&](int code, const char* key, const char32_t* remark, const Letters& letters, const Paragraph& paragraph) {
        Style style = plain_style(code, key, remark);
        for (const auto& [field, value] : letters) style.characters = character_change(style.characters, field, value);
        for (const auto& [field, value] : paragraph) style.paragraph = paragraph_change(style.paragraph, field, value);
        sheet.styles.push_back(std::move(style));
    };
    // Normal changes nothing, so using the sheet leaves ordinary text as it was.
    add(kNormalParagraphStyle, "N", U"Ordinary text", {}, {});
    add(88, "H1", U"Main heading", {{CharacterField::Bold, 1}, {CharacterField::Size, 14 * points}},
        {{ParagraphField::Before, line}, {ParagraphField::After, line}, {ParagraphField::KeepNext, 1}});
    add(89, "H2", U"Smaller heading", {{CharacterField::Bold, 1}},
        {{ParagraphField::Before, line}, {ParagraphField::KeepNext, 1}});
    add(90, "H3", U"Smallest heading", {{CharacterField::Italic, 1}},
        {{ParagraphField::Before, line}, {ParagraphField::KeepNext, 1}});
    // Word has no names of its own for these three; the remark says what they are.
    add(31, "T", U"Title", {{CharacterField::Bold, 1}, {CharacterField::Size, 18 * points}},
        {{ParagraphField::Alignment, 1}, {ParagraphField::After, line}});
    add(32, "Q", U"Quote", {}, {{ParagraphField::Left, half_inch}, {ParagraphField::Right, half_inch}, {ParagraphField::After, line}});
    add(33, "L", U"List", {}, {{ParagraphField::Left, half_inch / 2}, {ParagraphField::First, -half_inch / 2}});
    add(1, "E", U"Emphasis", {{CharacterField::Italic, 1}}, {});
    return sheet;
}

bool is_normal_sheet_name(const std::string& path) {
    const auto name = path.substr(path.find_last_of("/\\:") + 1);
    return folded_name(name) == "normal.sty";
}

void Editor::set_normal_sheet_path(const std::string& path) {
    normal_sheet_path_ = path.empty() ? "" : full_path(path).lexically_normal().string();
}

std::shared_ptr<const StyleSheet> Editor::read_normal_sheet() const {
    if (!std::filesystem::exists(normal_sheet_path_)) return std::make_shared<StyleSheet>(normal_style_sheet());
    auto sheet = std::make_shared<StyleSheet>(parse_style_sheet(read_file(normal_sheet_path_)));
    if (!sheet->info.not_understood.empty())
        throw std::runtime_error("Style sheet NORMAL.STY: " + sheet->info.not_understood.front());
    return sheet;
}

void Editor::attach_normal_sheet() {
    if (normal_sheet_path_.empty()) throw std::runtime_error("There is no folder for the Normal style sheet.");
    attach_style_sheet("NORMAL.STY", read_normal_sheet(), normal_sheet_path_);
}

void Editor::drop_unused_attachment() {
    if (history_position_ == 0 || history_position_ != history_.size()) return;
    const auto& step = history_.back();
    if (!step.attachment_before || step.attachment_before->sheet || !step.attachment_after ||
        step.attachment_after->sheet != document_.display_sheet() || step.attachment_after->session->dirty()) return;
    undo();
    history_bytes_ -= history_.back().bytes;
    history_.pop_back();
}
}  // namespace ep
