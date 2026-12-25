// Record and Define share validation and immutable sheet edits.
#include "core/editor.hpp"
#include "core/file_browser.hpp"
#include <stdexcept>

namespace ep {
// Offer a free ordinary style first; reserved/unknown Word names are not invented.
int Editor::next_free_style(StyleKind kind) const {
    const auto sheet=document_.display_sheet();
    if (!sheet) throw std::runtime_error("Attach a style sheet first.");
    const int first=kind==StyleKind::Character ? 1 : kind==StyleKind::Paragraph ? 31 : 106;
    const int last=kind==StyleKind::Character ? 29 : kind==StyleKind::Paragraph ? 104 : 127;
    for (int code=first; code<=last; ++code)
        if (!style_name(code).empty() && !sheet->find(code)) return code;
    throw std::runtime_error("No free known style names remain for this kind.");
}

// Snapshot the cursor's effective formatting, without applying it or changing any text bytes.
Style Editor::style_at_cursor(int code, const std::string& key, const std::u32string& remark) const {
    if (code<0 || code>127 || style_name(code).empty()) throw std::invalid_argument("Choose a known Word style name.");
    Style style{code,key,remark,{},{}};
    if (style.kind()==StyleKind::Section) {
        const auto ending=document_.section_break_from(cursor_);
        auto properties=ending ? document_.shown_section_format(document_[ending->paragraph][ending->offset]) :
            document_.has_section_table || document_.has_final_section ? document_.shown_final_section() : plain_section();
        if (properties.styled) throw std::invalid_argument("The cursor's section style cannot be resolved.");
        properties.styled=false; properties.style=static_cast<unsigned>(code);
        style.paragraph=encode_section(properties);
        return style;
    }
    const size_t offset=cursor_.offset ? cursor_.offset-1 : 0;
    const auto letters=pending_format_ ? current_display_format() :
        offset<document_[cursor_.paragraph].size() ? document_.shown_char_format(cursor_.paragraph,offset) : document_.shown_mark_format(cursor_.paragraph);
    if (letters.size()==1 && (static_cast<unsigned char>(letters.front())&1))
        throw std::invalid_argument("The cursor's character style cannot be resolved.");
    style.characters=without_field_mark(letters);
    if (style.characters.empty()) style.characters.assign(1,'\0');
    style.characters[0]=0; // Word records direct letters, not a nested reference.
    if (style.kind()==StyleKind::Paragraph) {
        const auto& paragraph=document_.shown_para_format(cursor_.paragraph);
        if (!paragraph.empty() && (static_cast<unsigned char>(paragraph.front())&1))
            throw std::invalid_argument("The cursor's paragraph style cannot be resolved.");
        style.paragraph=paragraph_prefix(paragraph,108);
        style.paragraph[0]=static_cast<char>(code*2); style.paragraph[2]=static_cast<char>(code);
    }
    return style;
}

// Validate everything before changing either sheet or history; the writer checks code-page safety.
void Editor::put_style(const Style& style) {
    const auto sheet=document_.display_sheet();
    if (!sheet || !style_session_) throw std::runtime_error("Attach a style sheet first.");
    const auto* existing=sheet->find(style.code);
    if (style.code<0 || style.code>127 || (!existing && style_name(style.code).empty()))
        throw std::invalid_argument("Choose a known Word style name.");
    if (style.key.size()>2 || style.remark.size()>28) throw std::invalid_argument("Keys have at most two characters; remarks have at most 28.");
    for (unsigned char letter : style.key)
        if (letter<33 || letter>126) throw std::invalid_argument("Use printable keys without spaces.");
    if (!style.key.empty() && (!existing || folded_name(existing->key)!=folded_name(style.key)))
        for (const auto& other : sheet->styles)
            if (other.code!=style.code && folded_name(other.key)==folded_name(style.key))
                throw std::invalid_argument("Another style already uses this key.");
    if (existing && *existing==style) return;
    auto draft=std::make_shared<StyleSheet>(*sheet);
    if (existing) draft->styles[static_cast<size_t>(existing-sheet->styles.data())]=style;
    else draft->styles.push_back(style);
    (void)format_style_sheet(*draft);
    replace_style_sheet(std::move(draft));
}

// Recording is one sheet edit, even when replacing a definition already in use.
void Editor::record_style(int code, const std::string& key, const std::u32string& remark) {
    put_style(style_at_cursor(code,key,remark));
}
} // namespace ep
