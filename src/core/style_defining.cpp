// Definition edits preserve document references; deletion never guesses a replacement style.
#include "core/editor.hpp"
#include <stdexcept>

namespace ep {
namespace {
// Both direct and reference properties retain the style identity in their first byte.
bool identifies(const FormatBytes& properties, int code) {
    return !properties.empty() && static_cast<unsigned char>(properties.front())/2==code;
}
// A nested reference is protected even though recursive style resolution is not established.
bool references(const FormatBytes& properties, int code) {
    return identifies(properties,code) && (static_cast<unsigned char>(properties.front())&1);
}
}

// Scans happen only for a requested deletion, never while editing ordinary text.
bool Editor::style_in_use(int code) const {
    const auto sheet=document_.display_sheet();
    const auto* style=sheet ? sheet->find(code) : nullptr;
    if (!style) return false;
    const auto kind=style->kind();
    if (kind==StyleKind::Character && pending_format_ && identifies(*pending_format_,code)) return true;
    for (const auto& other : sheet->styles) if (other.code!=code) {
        if (kind==StyleKind::Character && references(other.characters,code)) return true;
        if (other.kind()==kind && kind!=StyleKind::Character && references(other.paragraph,code)) return true;
    }
    if (kind==StyleKind::Section && (document_.has_section_table || document_.has_final_section) && document_.final_section.style==static_cast<unsigned>(code)) return true;
    if (document_.has_final_section) {
        if (kind==StyleKind::Character && identifies(document_.closing_mark_format,code)) return true;
        if (kind==StyleKind::Paragraph && ((document_.closing_para_format.empty() && code==kNormalParagraphStyle) || identifies(document_.closing_para_format,code))) return true;
    }
    for (size_t paragraph=0;paragraph<document_.size();++paragraph) {
        if (kind==StyleKind::Paragraph) {
            const auto& properties=document_.para_format(paragraph);
            if ((properties.empty() && code==kNormalParagraphStyle) || identifies(properties,code)) return true;
        } else if (kind==StyleKind::Character) {
            if (identifies(document_.mark_format(paragraph),code)) return true;
            const auto& ids=document_.char_format_ids(paragraph);
            uint32_t previous=static_cast<uint32_t>(-1);
            for (size_t offset=0;offset<ids.size();++offset) {
                if (ids[offset]!=previous && identifies(document_.char_format(paragraph,offset),code)) return true;
                previous=ids[offset];
            }
        } else if (document_.section_breaks(paragraph)) {
            for (const auto letter : document_[paragraph])
                if (is_section_break(letter) && document_.section_format(letter).style==static_cast<unsigned>(code)) return true;
        }
    }
    return false;
}

// Refusing in-use deletion avoids undocumented retargeting or expanding referenced text.
void Editor::delete_style(int code) {
    const auto sheet=document_.display_sheet();
    const auto* existing=sheet ? sheet->find(code) : nullptr;
    if (!existing) throw std::invalid_argument("Choose a style to delete.");
    if (style_in_use(code)) throw std::invalid_argument("This style is in use. Give that text another style before deleting it.");
    auto draft=std::make_shared<StyleSheet>(*sheet);
    draft->styles.erase(draft->styles.begin()+(existing-sheet->styles.data()));
    (void)format_style_sheet(*draft);
    replace_style_sheet(std::move(draft));
}
} // namespace ep
