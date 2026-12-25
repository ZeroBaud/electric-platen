// MS 1989 Appendix PAP: position flags at 19; signed words at 20 and 102..107.
// Checked in Word 5.5, which also settled Inside (-83) and Outside (-84): the document gives -83 for both.
#include "core/editor.hpp"
#include <algorithm>
#include <stdexcept>

namespace ep {
namespace {
constexpr size_t kPositionSize = 108; // The whole PAP.
constexpr int kInLine = -70;
}
int position_value(const FormatBytes& bytes, PositionField field) {
    // What a paragraph without its own position has; a short record leaves the rest out.
    static const FormatBytes standard = paragraph_prefix({}, kPositionSize);
    const auto byte = [&](size_t offset) { return static_cast<unsigned>(static_cast<unsigned char>((offset < bytes.size() ? bytes : standard)[offset])); };
    if (field == PositionField::HorizontalFrom) return (byte(19) >> 2) & 3;
    if (field == PositionField::VerticalFrom) return byte(19) & 3;
    const size_t offset = field == PositionField::Horizontal ? 102 : field == PositionField::Vertical ? 104 :
        field == PositionField::Width ? 106 : 20;
    const unsigned value = byte(offset) | byte(offset + 1) << 8;
    return value >= 32768 ? static_cast<int>(value) - 65536 : static_cast<int>(value);
}
bool position_value_valid(PositionField field, int value) {
    switch (field) {
        case PositionField::HorizontalFrom: return value >= 0 && value <= 2;
        case PositionField::VerticalFrom: return value >= 0 && value <= 1;
        case PositionField::Horizontal: return (value >= 0 && value <= 32767) || (value >= -84 && value <= -80);
        case PositionField::Vertical: return (value >= 0 && value <= 32767) || (value >= -73 && value <= -70);
        case PositionField::Width: return (value >= 0 && value <= 32767) || (value >= -93 && value <= -90);
        case PositionField::Distance: return value >= 0 && value <= 32767;
        default: return false;
    }
}
// A paragraph in line with the text, or whose record ends before the position, has no frame.
bool positioned_paragraph(const FormatBytes& bytes) {
    if (bytes.size() < kPositionSize) return false; // The common typing/Enter path.
    if ((!bytes.empty() && (static_cast<unsigned char>(bytes[0]) & 1)) ||
        header_value(bytes, HeaderField::Kind)) return false;
    return position_value(bytes, PositionField::Vertical) != kInLine;
}
FormatBytes position_change(const FormatBytes& bytes, const PositionPatch& patch) {
    auto result = bytes;
    for (size_t index = 0; index < patch.size(); ++index) {
        if (!patch[index]) continue;
        const auto field = static_cast<PositionField>(index);
        const int value = *patch[index];
        if (!position_value_valid(field, value)) throw std::invalid_argument("Position is outside its documented range.");
        if (position_value(bytes, field) == value) continue;
        const bool flag = field == PositionField::HorizontalFrom || field == PositionField::VerticalFrom;
        const size_t offset = flag ? 19 : field == PositionField::Horizontal ? 102 : field == PositionField::Vertical ? 104 :
            field == PositionField::Width ? 106 : 20;
        result = paragraph_prefix(result, kPositionSize); // Word stores a position whole.
        if (flag) {
            const unsigned shift = field == PositionField::HorizontalFrom ? 2 : 0, mask = 3u << shift;
            result[offset] = static_cast<char>((static_cast<unsigned char>(result[offset]) & ~mask) | (static_cast<unsigned>(value) << shift));
        } else {
            const auto word = static_cast<uint16_t>(value);
            result[offset] = static_cast<char>(word & 255);
            result[offset + 1] = static_cast<char>(word >> 8);
        }
    }
    return result;
}
PositionPatch Editor::position_values() const {
    PositionPatch common;
    const auto [first, last] = paragraph_targets();
    for (size_t index = 0; index < common.size(); ++index) {
        const auto field = static_cast<PositionField>(index);
        common[index] = position_value(document_.shown_para_format(first), field);
        for (size_t paragraph = first + 1; paragraph <= last && common[index]; ++paragraph)
            if (*common[index] != position_value(document_.shown_para_format(paragraph), field)) common[index].reset();
    }
    return common;
}
void Editor::format_position(const PositionPatch& patch) {
    if (std::none_of(patch.begin(), patch.end(), [](const auto& value) { return value.has_value(); })) return;
    const auto [first, last] = paragraph_targets();
    std::vector<FormatBytes> staged;
    bool different = false;
    for (size_t paragraph = first; paragraph <= last; ++paragraph) {
        const auto before = document_.direct_para_format(paragraph);
        if (!before.empty() && (static_cast<unsigned char>(before[0]) & 1))
            throw std::invalid_argument("This paragraph uses a style sheet; its position can't be changed yet.");
        if (header_value(before, HeaderField::Kind))
            throw std::invalid_argument("Change the paragraph to Body text before positioning it.");
        staged.push_back(position_change(before, patch));
        different = different || staged.back() != before;
    }
    if (!different) return;
    change("position", [&] {
        for (size_t paragraph = first; paragraph <= last; ++paragraph) document_.set_para_format(paragraph, staged[paragraph - first]);
        relayout(); moved();
    });
}
} // namespace ep
