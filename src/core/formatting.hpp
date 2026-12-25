#pragma once
// Paragraph edits and measurements shared by dialogs and non-screen callers.
#include <array>
#include <optional>
#include <string_view>
#include "core/document.hpp"

namespace ep {
// Distances in the Margins box; right and bottom are derived from SEP text dimensions.
enum class MarginField { Top, Bottom, Left, Right, Gutter, Mirror, Width, Height, Count };
// Empty entries leave each section's own measurement unchanged.
using MarginPatch = std::array<std::optional<int>, static_cast<size_t>(MarginField::Count)>;
// Decode user-facing margins without changing section properties.
int margin_value(const SectionProperties& properties, MarginField field);
// Validate geometry and update only requested margins, retaining other section values.
SectionProperties margins_change(const SectionProperties& properties, const MarginPatch& patch);

// Documented SEP settings, separate from page size and margins.
enum class SectionField { Start, Columns, Gap, PageStart, PageFormat, LineNumbers,
                          LineRestart, LineInterval, LineDistance, EndFootnotes, Count };
// Omitted entries preserve each selected section's own value.
using SectionPatch = std::array<std::optional<int>, static_cast<size_t>(SectionField::Count)>;
// Decode a section setting for mixed-field comparison.
int section_value(const SectionProperties& properties, SectionField field);
// Validate and change named settings while retaining unrelated section properties.
SectionProperties section_change(const SectionProperties& properties, const SectionPatch& patch);
// Parse bounded whole numbers for page and line numbering; blank means no request.
std::optional<int> section_number(std::string_view text, int maximum);

// Insert > Page Numbers. Place is 0 none, 1 top, 2 bottom; Distance is from that edge of the page.
// Alignment is stored as 0 from the left edge, 1 right margin, 2 center, 3 left margin.
enum class PageNumberField { Place, Distance, Alignment, Left, Style, Start, Count };
using PageNumberPatch = std::array<std::optional<int>, static_cast<size_t>(PageNumberField::Count)>;
int page_number_value(const SectionProperties& properties, PageNumberField field);
// Changes only what is asked for. Throws when a value doesn't fit the page.
SectionProperties page_numbers_change(const SectionProperties& properties, const PageNumberPatch& patch);
// A number in a section's style: 0 is 1, 2, 3; 1 is I, II, III; 2 is i, ii, iii; 3 is A, B, C; 4 is a, b, c.
std::string page_number_text(size_t number, unsigned style);

// Running paragraphs and their section-level distance from the corresponding page edge.
enum class HeaderField { Kind, First, Odd, Even, Distance, FromEdge, Count };
// Empty fields preserve the selected paragraphs' individual values.
using HeaderPatch = std::array<std::optional<int>, static_cast<size_t>(HeaderField::Count)>;
// Read the PAP running-head kind or page flag without expanding its prefix.
int header_value(const FormatBytes& bytes, HeaderField field);
// Change only running-head flags, retaining borders and every unrelated byte.
FormatBytes header_change(const FormatBytes& bytes, const HeaderPatch& patch);
// Extend a direct paragraph prefix through a documented field with the existing Standard defaults.
FormatBytes paragraph_prefix(const FormatBytes& bytes, size_t length);

// MS 1989 Appendix PAP. Unspecified entries preserve mixed values and unrelated bytes.
enum class PositionField { Horizontal, HorizontalFrom, Vertical, VerticalFrom, Width, Distance, Count };
using PositionPatch = std::array<std::optional<int>, static_cast<size_t>(PositionField::Count)>;
int position_value(const FormatBytes& bytes, PositionField field);
bool position_value_valid(PositionField field, int value);
FormatBytes position_change(const FormatBytes& bytes, const PositionPatch& patch);
bool positioned_paragraph(const FormatBytes& bytes);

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
// A dialog reports missing stops and differing properties as mixed values.
struct TabState {
    int position = 0; // Twips from the section's column edge; zero terminates the table.
    std::optional<unsigned> kind; // Empty if any selected paragraph differs or lacks this stop.
    std::optional<unsigned> leader; // The four documented leader choices, or mixed.
};
// One staged edit leaves every unspecified property alone in each target paragraph.
struct TabEdit {
    enum Action { Set, Clear, ClearAll } action = Set; // The operation on the explicit table.
    int position = 0; // Destination for Set, or the stop to clear.
    std::optional<int> previous_position; // Moving a chosen stop retains its descriptor bytes.
    std::optional<unsigned> kind; // Left, centre, right or decimal; omitted retains the old kind.
    std::optional<unsigned> leader; // None, dots, hyphens or underline; omitted retains the old leader.
};
// Summarize only property records, allowing dialogs to preview staged edits without text copies.
std::vector<TabState> tab_states(const std::vector<FormatBytes>& paragraphs);
// Apply edits to one table, retaining unrelated paragraph and descriptor bytes.
FormatBytes tabs_change(const FormatBytes& bytes, const std::vector<TabEdit>& edits);
// Border properties use the MS 1989 PAP masks; absent patch fields stay untouched.
enum class BorderField { Type, Style, Left, Right, Above, Below, Shading, BorderColor, ShadingColor, Count };
using BorderPatch = std::array<std::optional<int>,static_cast<size_t>(BorderField::Count)>;
// Read effective sides (a box has all four), or another stored border property.
int border_value(const FormatBytes& bytes, BorderField field);
// Validate property widths before any selected paragraph changes.
bool border_value_valid(BorderField field,int value);
// Change only requested masks, converting a box to chosen sides when a side is edited.
FormatBytes borders_change(const FormatBytes& bytes,const BorderPatch& patch);
} // namespace ep
