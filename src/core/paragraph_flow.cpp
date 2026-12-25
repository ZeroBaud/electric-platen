// Keep flags affect lazy pagination, never the stored text or its line wrapping.
#include "core/layout.hpp"

namespace ep {

// Add just two boundary markers after the existing paragraph builder has finished.
void Layout::append_paragraph(const Document& document, size_t paragraph, std::vector<Line>& lines) const {
    const size_t first = lines.size();
    append_paragraph_body(document, paragraph, lines);
    if ((document.has_section_table || document.has_final_section) && document.section_breaks(paragraph) &&
        !lines.empty() && lines.back().break_rule)
        lines.back().following_start = paragraph + 1 < document.size() ? section_starts_[paragraph + 1] :
            static_cast<unsigned char>(document.shown_final_section().break_kind);
    const auto& format = document.shown_para_format(paragraph);
    const unsigned running = format.size() > 16 ? static_cast<unsigned char>(format[16]) & 15 : 0;
    if (running)
        for (size_t line = first; line < lines.size(); ++line) lines[line].running = static_cast<unsigned char>(running);
    // MS 1989 Appendix PAP byte 1: fKeep=4 and fKeepFollow=8.
    if (running || format.size() < 2 || (static_cast<unsigned char>(format[0]) & 1)) return;
    const unsigned flags = static_cast<unsigned char>(format[1]);
    if (!(flags & 12) || lines.size() == first) return;
    size_t start = first;
    if (lines[start].footnotes && start + 1 < lines.size()) ++start;
    lines[start].keep |= Line::KeepParagraph;
    if ((flags & 8) && !lines.back().break_rule) lines.back().keep |= Line::KeepFollowing;
}

// Oversized groups are allowed to split; explicit breaks always win over keeps.
size_t Layout::keep_requirement(size_t index, size_t height) const {
    if (index >= lines_.size() || !lines_[index].keep || !height) return 1;
    const size_t beginning = index;
    bool whole = (lines_[index].keep & Line::KeepParagraph) != 0;
    while (index < lines_.size()) {
        const size_t paragraph = paragraph_of(index);
        if (whole) {
            while (index < lines_.size() && paragraph_of(index) == paragraph) {
                if (lines_[index].break_rule || lines_[index].footnotes) return 1;
                if (index - beginning >= height) return 1;
                ++index;
            }
        } else ++index;
        if (index - beginning > height) return 1;
        if (index == lines_.size() || !(lines_[index - 1].keep & Line::KeepFollowing)) break;
        if (lines_[index].break_rule || lines_[index].footnotes) break;
        whole = (lines_[index].keep & Line::KeepParagraph) != 0;
    }
    return index - beginning;
}

// An edit only changes earlier page decisions when a preceding paragraph follows it.
size_t Layout::keep_restart(size_t line) const {
    if (!line || !(lines_[line - 1].keep & Line::KeepFollowing)) return line;
    const size_t limit = line > 600 ? line - 600 : 0; // Section heights are capped at 600 rows.
    size_t start = line;
    while (start > limit && (lines_[start - 1].keep & Line::KeepFollowing)) {
        const size_t paragraph = paragraph_of(start - 1);
        do --start; while (start > limit && paragraph_of(start - 1) == paragraph);
    }
    return start;
}
} // namespace ep
