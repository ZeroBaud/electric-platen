#pragma once
// Paragraph edits and measurements shared by dialogs and non-screen callers.
#include <array>
#include <optional>
#include <string_view>
#include "core/document.hpp"

namespace ep {
// Only properties whose byte meanings are established by MS 1989 Appendix PAP.
enum class ParagraphField { Alignment, Left, Right, First, Spacing, Before, After,
                            KeepTogether, KeepNext, Count };
// Absent entries leave mixed or untouched fields alone in every target paragraph.
using ParagraphPatch = std::array<std::optional<int>, static_cast<size_t>(ParagraphField::Count)>;
// Read a direct paragraph property, including the documented standard prefix base.
int paragraph_value(const FormatBytes& bytes, ParagraphField field);
// Modify just one property, preserving all unrelated bytes and bits.
FormatBytes paragraph_change(const FormatBytes& bytes, ParagraphField field, int value);
// Reject values that cannot be represented, before any document mutation.
bool paragraph_value_valid(ParagraphField field, int value);
// Parse a distance such as 0.5", 2 cm, 12 pt or 1.5 lines, rounded to the nearest twip without
// an FPU. A number alone is in the unit people expect there: "in", "pt" or "li" (lines).
std::optional<int> measurement_twips(std::string_view text, std::string_view usual_unit = "in");
// Display points, as word processors do for spacing. Exact, since a twip is 0.05 pt.
std::string distance_in_points(int twips);
// Display inches with enough decimal places to read back to the same twip.
std::string measurement_label(int twips);
} // namespace ep
