// Style application changes references, never materializes the sheet into text.
#include "core/editor.hpp"
#include "core/style_sheet.hpp"
#include <stdexcept>

namespace ep {
// Reading the identity is constant-time even in a long styled document.
int Editor::paragraph_style_code() const {
    const auto& bytes = document_.para_format(cursor_.paragraph);
    return bytes.empty() ? kNormalParagraphStyle : static_cast<unsigned char>(bytes.front()) / 2;
}

// The cache is rebuilt only by a style choice or history restoration.
void Editor::refresh_pending_style() {
    pending_style_reference_.clear(); pending_style_display_.clear();
    if (!pending_format_ || pending_format_->size()!=1 || !(static_cast<unsigned char>(pending_format_->front())&1)) return;
    const auto sheet=document_.display_sheet();
    const auto* style=sheet ? sheet->find(static_cast<unsigned char>(pending_format_->front())/2) : nullptr;
    if (style && style->kind()==StyleKind::Character) {
        pending_style_reference_=*pending_format_; pending_style_display_=style->characters;
    }
}

// Direct changes freeze the chosen insertion style while keeping its identity.
FormatBytes Editor::direct_current_format() const {
    if (pending_format_ && !pending_style_reference_.empty() && *pending_format_==pending_style_reference_) {
        auto format=pending_style_display_;
        while (format.size()<6) format.push_back(static_cast<char>(format_byte(format,format.size())));
        format[0]=static_cast<char>(static_cast<unsigned char>(pending_style_reference_.front())&~1u);
        return format;
    }
    const auto source=format_source();
    return pending_format_ && !pending_format_->empty() && !(static_cast<unsigned char>(pending_format_->front())&1) ?
        *pending_format_ : document_.direct_char_format(source.paragraph,source.offset);
}

// Explicit character properties survive paragraph application; empty runs inherit its letters.
void Editor::apply_style(int code) {
    const auto sheet = document_.display_sheet();
    const auto* style = sheet ? sheet->find(code) : nullptr;
    if (!style) throw std::invalid_argument("Choose a style from the attached sheet.");
    const FormatBytes reference(1, static_cast<char>(code * 2 + 1));
    if (style->kind() == StyleKind::Character) {
        if (const auto range = selection()) {
            for (size_t paragraph = range->first.paragraph; paragraph <= range->second.paragraph; ++paragraph) {
                const size_t first = paragraph == range->first.paragraph ? range->first.offset : 0;
                const size_t last = paragraph == range->second.paragraph ? range->second.offset : document_[paragraph].size();
                for (size_t offset = first; offset < last; ++offset)
                    if (is_field(document_.char_format(paragraph, offset)))
                        throw std::invalid_argument("Apply character styles to ordinary letters, not fields.");
            }
        }
        change("apply character style", [&] {
            if (has_selection()) document_.format_range(selection()->first, selection()->second,
                [&](const FormatBytes&) { return reference; });
            else { pending_format_ = reference; refresh_pending_style(); }
            relayout(); moved();
        });
    } else if (style->kind() == StyleKind::Paragraph) {
        auto paragraph_reference = reference;
        // Heading references carry their outline level, as the observed Heading 1 and 2 do.
        if (code >= 88 && code <= 94) {
            paragraph_reference += '\0'; paragraph_reference += static_cast<char>(30);
            paragraph_reference += static_cast<char>(code - 87);
        }
        const auto [first, last] = paragraph_targets();
        change("apply paragraph style", [&] {
            for (size_t paragraph = first; paragraph <= last; ++paragraph)
                document_.set_para_format(paragraph, paragraph_reference);
            pending_format_.reset(); relayout(); moved();
        });
    } else {
        const auto targets = section_targets();
        change("apply section style", [&] {
            for (const auto& ending : targets) {
                SectionProperties properties; // Keep standard defaults, not expanded sheet geometry, behind the reference.
                properties.styled = true; properties.style = static_cast<unsigned>(code);
                if (ending) document_.replace_section_break(*ending, properties);
                else { document_.final_section = properties; document_.has_final_section = document_.has_section_table = true; }
            }
            layout_.invalidate(); relayout(); moved();
        }, {targets.front() ? targets.front()->paragraph : cursor_.paragraph,
            targets.back() ? targets.back()->paragraph : document_.size()-1});
    }
}
} // namespace ep
