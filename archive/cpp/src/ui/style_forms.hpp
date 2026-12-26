#pragma once
// Style-definition forms stage on a Style copy; only the manager commits a sheet history step.
#include "ui/tui.hpp"
#include "core/style_sheet.hpp"
#include "core/printer.hpp"
#include <stdexcept>
namespace ep {
// Refuse unestablished recursive properties instead of inventing their direct base.
inline void direct_style_paragraph(const Style& style) {
    if (style.kind()!=StyleKind::Paragraph || (!style.paragraph.empty() && (static_cast<unsigned char>(style.paragraph.front())&1)))
        throw std::invalid_argument("This style holds something Electric Platen doesn't know yet, so it can't be changed here.");
}
// The documented decoder must understand every section field before it is re-encoded.
inline SectionProperties direct_style_section(const Style& style) {
    WordInfo info; const auto properties=decode_section(style.paragraph,info);
    if (style.kind()!=StyleKind::Section || properties.styled || !info.not_understood.empty())
        throw std::invalid_argument("This style holds something Electric Platen doesn't know yet, so it can't be changed here.");
    return properties;
}
// These forms share the existing control definitions and formatting backends.
bool style_letters_form(const ui::Redraw&, Style&, const PrinterDescription&);
bool style_paragraph_form(const ui::Redraw&, Style&);
bool style_tabs_form(const ui::Redraw&, Style&);
bool style_borders_form(const ui::Redraw&, Style&);
bool style_position_form(const ui::Redraw&, Style&);
bool style_running_form(const ui::Redraw&, Style&);
bool style_section_form(const ui::Redraw&, Style&);
bool style_margins_form(const ui::Redraw&, Style&);
bool style_numbers_form(const ui::Redraw&, Style&);
bool style_running_positions_form(const ui::Redraw&, Style&);
}
