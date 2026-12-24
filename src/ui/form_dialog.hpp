#pragma once
// A common form for typed measurements and fields with drop-down choices.
#include "ui/tui.hpp"

namespace ep::ui {
// Empty mixed fields are left alone unless a value is entered or picked.
struct FormField {
    std::string label; // Plain label; the form assigns distinct Alt shortcuts.
    std::string value; // Empty means mixed, never an implicit zero.
    std::vector<std::string> choices; // Optional presets, also allowing typed values.
    TypedCheck valid; // Validate edited nonempty values before accepting the form.
    bool editable = true; // Choices-only controls consume typing as list navigation.
    std::string heading; // Drawn above this field, to begin a group.
    bool check = false; // A check box: the value is "On", "Off" or empty when mixed.
    bool changed = false; // Only explicitly changed fields reach the editing operation.
};
// Keep a private draft until OK; invalid input focuses its field and explains the range.
bool form_dialog(const Redraw& redraw, const std::string& title, std::vector<FormField>& fields,
                 const std::string& note = "");
} // namespace ep::ui
