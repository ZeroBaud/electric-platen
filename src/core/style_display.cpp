// Style resolution is separate from the stored format tables used by saving and history.
#include "core/style_sheet.hpp"
#include "core/character.hpp"
#include "core/formatting.hpp"

namespace ep {
namespace {
// A reference takes the named style wholesale. Unknown styles retain today's fallback.
const Style* referenced_style(const StyleSheet& sheet, const FormatBytes& format, StyleKind kind) {
    const int code = format.empty() ? kNormalParagraphStyle : static_cast<unsigned char>(format.front()) >> 1;
    if (!format.empty() && !(static_cast<unsigned char>(format.front()) & 1)) return nullptr;
    const auto* style = sheet.find(code);
    return style && style->kind() == kind ? style : nullptr;
}
// Keep the reference's identity in resolved properties so direct changes can retain it later.
FormatBytes paragraph_properties(const Style& style, const FormatBytes& stored) {
    auto bytes = paragraph_prefix(style.paragraph, 3);
    bytes[0] = static_cast<char>(style.code * 2);
    bytes[2] = static_cast<char>(style.code);
    // Word's Heading 1/2 references carry their own outline level in byte 3 (FACTS.md).
    if (stored.size() > 3) {
        bytes = paragraph_prefix(bytes, 4);
        bytes[3] = stored[3];
    }
    return bytes;
}
} // namespace

// New properties are resolved when interned, rather than on the next character drawn.
void Document::extend_style_formats() {
    while (shown_characters_.size() < char_formats_.size()) {
        const auto& stored = char_formats_[shown_characters_.size()];
        // Only the one-byte character reference was observed. Longer flagged records can
        // carry field semantics; retain their existing interpretation instead of guessing.
        const auto* style = stored.size() == 1 ? referenced_style(*style_sheet_, stored, StyleKind::Character) : nullptr;
        auto resolved = style ? style->characters : stored;
        if (style && !resolved.empty()) resolved[0] = static_cast<char>(style->code * 2);
        shown_characters_.push_back(std::move(resolved));
    }
    while (shown_paragraphs_.size() < para_formats_.size()) {
        const auto& stored = para_formats_[shown_paragraphs_.size()];
        const auto* style = referenced_style(*style_sheet_, stored, StyleKind::Paragraph);
        shown_paragraphs_.push_back(style ? paragraph_properties(*style, stored) : stored);
        // Direct paragraph changes still name their original style in byte 0.
        if (!style && !stored.empty()) {
            const auto* candidate = style_sheet_->find(static_cast<unsigned char>(stored.front()) >> 1);
            if (candidate && candidate->kind() == StyleKind::Paragraph) style = candidate;
        }
        paragraph_letters_.push_back(style ? style->characters : FormatBytes{});
    }
}

// A direct paragraph edit freezes all effective properties, as seen in Word's centered heading.
FormatBytes Document::direct_para_format(size_t paragraph) const {
    const auto& stored = para_format(paragraph);
    const auto& shown = shown_para_format(paragraph);
    return stored == shown ? stored : paragraph_prefix(shown, 108);
}

// Full letter properties keep the character-style identity with fStyled cleared.
FormatBytes Document::direct_char_format(size_t paragraph, size_t offset) const {
    const auto& stored = offset < paragraphs_[paragraph].size() ? char_format(paragraph, offset) : mark_format(paragraph);
    if (!style_sheet_) return stored;
    const auto& shown = offset < paragraphs_[paragraph].size() ? shown_char_format(paragraph, offset) : shown_mark_format(paragraph);
    if (stored == shown) return stored;
    auto result = shown;
    while (result.size() < 6) result.push_back(static_cast<char>(format_byte(result, result.size())));
    if (!stored.empty() && (static_cast<unsigned char>(stored.front()) & 1))
        result[0] = static_cast<char>(static_cast<unsigned char>(stored.front()) & ~1u);
    return result;
}

// Sheet replacement is rare and may affect the whole document; ordinary edits stay incremental.
void Document::display_styles(std::shared_ptr<const StyleSheet> sheet) {
    style_sheet_ = std::move(sheet);
    shown_characters_.clear();
    shown_paragraphs_.clear();
    paragraph_letters_.clear();
    shown_sections_.clear();
    if (style_sheet_) {
        shown_sections_.resize(128);
        extend_style_formats();
        for (const auto& style : style_sheet_->styles) {
            if (style.kind() != StyleKind::Section || style.code < 105 || style.code > 127) continue;
            WordInfo information;
            auto properties = decode_section(style.paragraph, information);
            // Unexplained section records are retained on disk but never used to invent geometry.
            if (!information.not_understood.empty()) continue;
            properties.styled = false;
            properties.style = static_cast<unsigned>(style.code);
            shown_sections_[style.code] = properties;
        }
    }
    renew_records();
}

// Only the documented fStyled reference selects a section style; no implicit Normal section.
const SectionProperties& Document::shown_section(const SectionProperties& stored) const {
    if (style_sheet_ && stored.styled && stored.style < shown_sections_.size() && shown_sections_[stored.style])
        return *shown_sections_[stored.style];
    return stored;
}

// Explicit section markers and the final section share the same resolution rule.
const SectionProperties& Document::shown_section_format(char32_t marker) const {
    return shown_section(section_format(marker));
}

// No cache depends on the address of the editable public final-section properties.
const SectionProperties& Document::shown_final_section() const {
    return shown_section(final_section);
}
} // namespace ep
