// Insert > Index Entry, Index, Heading and Table of Contents.
#include <algorithm>
#include <stdexcept>

#include "core/formatting.hpp"
#include "core/utf8.hpp"
#include "ui/form_dialog.hpp"
#include "ui/screen_parts.hpp"

namespace ep {

void Screen::index_entry_dialog() {
    enum Row { Words, Under };
    std::vector<ui::FormField> fields(2);
    fields[Words].label = "Entry";
    fields[Words].value = to_utf8(editor_.words_at_cursor());
    fields[Under].label = "Below main entry";
    ui::FormExtras extras;
    extras.accept = [&](auto& draft) -> std::string {
        try { editor_.mark_index_entry(from_utf8(draft[Words].value), from_utf8(draft[Under].value)); return {}; }
        catch (const std::invalid_argument& error) { return error.what(); }
    };
    ui::form_dialog(redraw(), "Index Entry", fields, "The mark stays in the text but is not printed.", extras);
}

void Screen::heading_dialog() {
    std::vector<std::string> levels = {"Not in the contents", "Main heading"};
    for (size_t level = 2; level <= kDeepestEntry; ++level) levels.push_back("Level " + std::to_string(level));
    std::vector<ui::FormField> fields(1);
    fields[0].label = "This paragraph is";
    fields[0].choices = levels;
    fields[0].editable = false;
    // Whoever opens this box for ordinary text most likely wants a heading.
    const size_t now = editor_.heading_level();
    fields[0].value = levels[now ? now : 1];
    ui::FormExtras extras;
    extras.accept = [&](auto& draft) -> std::string {
        const auto chosen = std::find(levels.begin(), levels.end(), draft[0].value);
        try { editor_.set_heading_level(static_cast<size_t>(chosen - levels.begin())); return {}; }
        catch (const std::invalid_argument& error) { return error.what(); }
    };
    ui::form_dialog(redraw(), "Heading", fields, "The mark stays in the text but is not printed.", extras);
}

void Screen::list_dialog(ListKind kind) {
    const bool index = kind == ListKind::Index;
    const std::string title = index ? "Index" : "Table of Contents";
    const size_t marked = marked_entries(editor_.document(), kind).size();
    if (!marked) {
        ui::ask(redraw(), title, {index ? "Nothing is marked for the index yet." : "No headings are marked yet.",
                                  index ? "Mark words with Insert > Index Entry first." : "Mark them with Insert > Heading first."}, {"OK"});
        return;
    }
    const std::vector<std::string> numbers = {"None", "Right edge", "Right, dotted", "After a comma"};
    const std::vector<std::string> places = {"At the cursor", "At the end"};
    const bool update = list_place(editor_.document(), kind).has_value();
    std::vector<ui::FormField> fields(2);
    fields[0].label = "Page numbers";
    fields[0].choices = {numbers.begin() + (index ? 1 : 0), numbers.end()}; // An index without pages is no use.
    fields[0].editable = false;
    fields[0].value = numbers[index ? ListLook::Right : ListLook::Dotted];
    fields[1].label = "Indent each level";
    fields[1].value = index ? "0.2\"" : "0.4\"";
    fields[1].valid = [](const std::string& text) {
        constexpr int widest = 2 * 1440;
        const int indent = measurement_twips(text).value_or(-1);
        return indent >= 0 && indent <= widest;
    };
    if (index) {
        fields.emplace_back();
        fields.back().label = "Capitalize main entries";
        fields.back().check = true;
        fields.back().value = "On";
    }
    if (!update) {
        fields.emplace_back();
        fields.back().label = "Place";
        fields.back().choices = places;
        fields.back().editable = false;
        // A table of contents opens a document, and an index closes it.
        fields.back().value = places[index ? 1 : 0];
    }
    const std::string count = std::to_string(marked) + (index ? marked == 1 ? " entry" : " entries" : marked == 1 ? " heading" : " headings");
    if (!ui::form_dialog(redraw(), title, fields, update ? "Replaces the one made earlier, with " + count + "." : "Makes it from " + count + ".")) return;
    ListLook look;
    look.numbers = static_cast<ListLook::Numbers>(std::find(numbers.begin(), numbers.end(), fields[0].value) - numbers.begin());
    look.indent = measurement_twips(fields[1].value).value_or(look.indent);
    if (index) look.capitals = fields[2].value == "On";
    if (!update) look.at_end = fields.back().value == places[1];
    editor_.make_list(kind, look);
}
} // namespace ep
