// Tabs edits a small property-only draft; no document text is copied by this box.
#include "ui/screen_parts.hpp"
#include "ui/style_forms.hpp"
#include "ui/form_dialog.hpp"
#include <algorithm>
#include <stdexcept>

namespace ep {
namespace {
const std::vector<std::string> kinds = {"Left", "Center", "Right", "Decimal point"}; // In the order of Word's codes.
const std::vector<std::string> leaders = {"Nothing", "Dots ...", "Dashes ---", "Line ___"}; // In the order of Word's codes.
const std::string new_stop = "New";

// Keep staged edits separate so Set and Clear never create their own Undo steps.
class TabsDraft {
public:
    std::vector<FormatBytes> paragraphs; // Selected property records, without text or character runs.
    std::vector<TabEdit> edits; // Replay these independently on every selected paragraph at OK.
    std::vector<TabState> stops; // Union of positions, including mixed and missing stops.
    std::string summary; // Lists the stops under the fields.
    std::optional<int> selected; // Original position when changing a stop's position.

    // Rebuild the compact position list after an edit and show the selected stop's mixed fields.
    void show(std::vector<ui::FormField>& fields) {
        stops = tab_states(paragraphs);
        fields[0].choices = {new_stop};
        fields[0].value = new_stop;
        summary = stops.empty() ? "No tab stops set yet." : "Set now:";
        fields[1].value.clear();
        fields[2].value = kinds[0];
        fields[3].value = leaders[0];
        for (const auto& stop : stops) {
            const auto label = measurement_label(stop.position) + (!stop.kind || !stop.leader ? " (mixed)" : "");
            fields[0].choices.push_back(label);
            summary += " " + measurement_label(stop.position);
            if (selected != stop.position) continue;
            fields[0].value = label;
            fields[1].value = measurement_label(stop.position);
            fields[2].value = stop.kind && *stop.kind < kinds.size() ? kinds[*stop.kind] : "";
            fields[3].value = stop.leader ? leaders[*stop.leader] : "";
        }
        for (auto& field : fields) field.changed = false;
    }

    // A chosen list entry loads common values; choosing it alone makes no edit.
    void select(std::vector<ui::FormField>& fields) {
        const auto found = std::find(fields[0].choices.begin(),fields[0].choices.end(),fields[0].value);
        const size_t entry = static_cast<size_t>(found-fields[0].choices.begin());
        selected = entry && entry <= stops.size() ? std::optional<int>(stops[entry-1].position) : std::nullopt;
        show(fields);
    }

    // Validate every selected ruler first; failed staging leaves all draft records intact.
    std::string stage(std::vector<ui::FormField>& fields, const TabEdit& edit) {
        try {
            auto changed = paragraphs;
            for (auto& bytes : changed) bytes = tabs_change(bytes,{edit});
            paragraphs = std::move(changed);
            edits.push_back(edit);
            selected = edit.action == TabEdit::Set ? std::optional<int>(edit.position) : std::nullopt;
            show(fields);
            return "";
        } catch (const std::invalid_argument& error) { return error.what(); }
    }

    // Set changes only touched kind/leader fields, retaining differing untouched properties.
    std::string set(std::vector<ui::FormField>& fields) {
        const auto position = measurement_twips(fields[1].value);
        if (!position || *position <= 0) return "Type a position first, such as 1.5 or 4 cm.";
        TabEdit edit{TabEdit::Set,*position,selected,{},{}};
        if (fields[2].changed && !fields[2].value.empty())
            edit.kind = static_cast<unsigned>(std::find(kinds.begin(),kinds.end(),fields[2].value)-kinds.begin());
        if (fields[3].changed && !fields[3].value.empty())
            edit.leader = static_cast<unsigned>(std::find(leaders.begin(),leaders.end(),fields[3].value)-leaders.begin());
        return stage(fields,edit);
    }

    // Clear uses the chosen stop, or a typed position when New is selected.
    std::string clear(std::vector<ui::FormField>& fields) {
        const auto position = selected ? selected : measurement_twips(fields[1].value);
        if (!position || *position <= 0) return "Choose the tab stop to clear first.";
        return stage(fields,{TabEdit::Clear,*position,{},{},{}});
    }

    // OK also stages a pending field edit, so Set is convenient rather than mandatory.
    std::string accept(std::vector<ui::FormField>& fields) {
        return fields[1].changed || fields[2].changed || fields[3].changed ? set(fields) : "";
    }
};
} // namespace

// The existing form supplies all keyboard, validation, dropdown and mouse behavior.
// Stage tab edits on a definition, not on document text.
bool style_tabs_form(const ui::Redraw& redraw, Style& style) {
    direct_style_paragraph(style);
    try {
        TabsDraft draft;
        draft.paragraphs.push_back(style.paragraph);
        std::vector<ui::FormField> fields = {
            {"Tab stop","",{}, {},false},
            {"Position","",{"0.5\"","1\"","1.5\"","2\""},[](const std::string& typed) {
                const auto value = measurement_twips(typed); return value && *value > 0;
            }},
            {"Line up text","",kinds,{},false}, {"Fill the gap with","",leaders,{},false}
        };
        draft.show(fields);
        ui::FormExtras extras;
        extras.buttons = {
            {"&Set",[&](auto& rows) { return draft.set(rows); }},
            {"C&lear",[&](auto& rows) { return draft.clear(rows); }},
            {"Clear &all",[&](auto& rows) { return draft.stage(rows,{TabEdit::ClearAll,0,{},{},{}}); }}
        };
        extras.changed = [&](auto& rows,size_t field) { if (!field) draft.select(rows); };
        extras.accept = [&](auto& rows) { return draft.accept(rows); };
        if (!ui::form_dialog(redraw,"Style Tabs",fields,draft.summary,extras)) return false;
        style.paragraph=tabs_change(style.paragraph,draft.edits);
        return true;
    } catch (const std::invalid_argument& error) {
        ui::ask(redraw,"Format Tabs",message_lines(error.what()),{"OK"});
        return false;
    }
}
} // namespace ep
