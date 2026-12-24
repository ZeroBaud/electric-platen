// The commands of the Insert menu.
#include <algorithm>

#include "core/editor.hpp"

namespace ep {

bool Editor::in_note() const {
    for (size_t paragraph = 0; paragraph <= cursor_.paragraph; ++paragraph)
        for (const auto& anchor : document_.anchors(paragraph))
            if (anchor.kind == Anchor::NoteText) return true;
    return false;
}

SectionProperties Editor::plain_section() const {
    // Without sections of its own a document has the page we show: 1 inch margins.
    constexpr int inch = 1440, twips_per_column = 144, twips_per_line = 240;
    SectionProperties properties;
    properties.left_margin = inch;
    properties.column_width = static_cast<uint16_t>(page_.columns * twips_per_column);
    properties.text_height = static_cast<uint16_t>(page_.body_lines() * twips_per_line);
    return properties;
}

void Editor::insert_break(BreakKind kind) {
    if (kind == BreakKind::Page) { page_break(); return; }
    break_group();
    if (kind == BreakKind::Column) {
        change("column break", [&] { type(kColumnBreak); });
        return;
    }
    change("section break", [&] {
        erase_selection();
        // The cursor's section ends at the next section break, or with the document.
        const auto ending = document_.section_break_from(cursor_);
        if (!document_.has_section_table && !document_.has_final_section) document_.final_section = plain_section();
        // Both halves keep the section's look. Only the second one starts in the way chosen,
        // and its page numbers go on from the first.
        const SectionProperties first = ending ? document_.section_format(document_[ending->paragraph][ending->offset])
                                               : document_.final_section;
        SectionProperties second = first;
        second.break_kind = static_cast<unsigned>(kind);
        second.first_page_number = SectionProperties().first_page_number;
        if (ending) document_.replace_section_break(*ending, second);
        else {
            document_.final_section = second;
            document_.has_section_table = document_.has_final_section = true;
        }
        type(document_.import_section(first));
        enter();
    });
}

}  // namespace ep
