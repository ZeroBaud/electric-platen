// Insert > Picture: choose a file, then its size on the page.
#include "ui/screen_parts.hpp"
#include "ui/form_dialog.hpp"
#include "core/file_browser.hpp"
#include "core/formatting.hpp"
#include "core/picture_file.hpp"

#include <algorithm>
#include <stdexcept>

namespace ep {
namespace {
enum PictureRow { KindRow, WidthRow, HeightRow, ShapeRow };

// The other side of a picture that keeps its shape; at least one twip, so it never disappears.
int matching_side(int side, int64_t shape_of_side, int64_t shape_of_other) {
    return static_cast<int>(std::clamp<int64_t>((side * shape_of_other + shape_of_side / 2) / shape_of_side, 1, 65535));
}
} // namespace

void Screen::picture_dialog() {
    const auto path = ui::file_dialog(redraw(), "Insert Picture", "", nullptr, &last_folder_, starting_folder_);
    if (!path) return;
    try {
        const PictureFile file = read_picture_file(*path);
        const std::string name = picture_link_name(*path, editor_.filename());
        // As wide as the text, unless that makes it taller than most of a page.
        constexpr int twips_per_column = 144, tallest = 8 * 1440;
        const int64_t across = file.across ? file.across : 1, down = file.across ? file.down : 1;
        int width = std::max(1, editor_.layout().columns_for(editor_.cursor().paragraph)) * twips_per_column;
        int height = matching_side(width, across, down);
        if (height > tallest) { height = tallest; width = matching_side(height, down, across); }

        std::vector<ui::FormField> fields(4);
        fields[KindRow].label = "Kind of picture";
        fields[KindRow].value = file.kind;
        fields[KindRow].choices = picture_kinds();
        fields[KindRow].editable = false;
        fields[WidthRow].label = "Width";
        fields[WidthRow].value = measurement_label(width);
        fields[HeightRow].label = "Height";
        fields[HeightRow].value = measurement_label(height);
        for (const auto row : {WidthRow, HeightRow})
            fields[row].valid = [](const std::string& text) { return measurement_twips(text).value_or(0) > 0; };
        fields[ShapeRow].label = "Keep proportions";
        fields[ShapeRow].choices = {"Off", "On"};
        fields[ShapeRow].check = true;
        fields[ShapeRow].editable = false;
        // Without a known shape there is nothing to keep.
        fields[ShapeRow].value = file.across ? "On" : "Off";

        ui::FormExtras extras;
        extras.changed = [&](auto& draft, size_t changed) {
            if (!file.across || draft[ShapeRow].value != "On" || changed == KindRow) return;
            const bool from_height = changed == HeightRow;
            const auto side = measurement_twips(draft[from_height ? HeightRow : WidthRow].value);
            if (!side || *side <= 0) return;
            if (from_height) draft[WidthRow].value = measurement_label(matching_side(*side, down, across));
            else draft[HeightRow].value = measurement_label(matching_side(*side, across, down));
        };
        extras.accept = [&](auto& draft) -> std::string {
            if (draft[KindRow].value.empty()) return "Choose what kind of picture this is.";
            try {
                editor_.insert_picture(name, draft[KindRow].value, measurement_twips(draft[WidthRow].value).value_or(0),
                                       measurement_twips(draft[HeightRow].value).value_or(0));
                return {};
            } catch (const std::invalid_argument& error) { return error.what(); }
        };
        if (!ui::form_dialog(redraw(), "Insert Picture", fields, base_name(*path), extras)) return;
        picture_looked_up_.clear();
        message("Inserted a link to " + base_name(*path));
    } catch (const std::exception& error) {
        ui::ask(redraw(), "Insert Picture", {error.what()}, {"OK"});
    }
}
} // namespace ep
