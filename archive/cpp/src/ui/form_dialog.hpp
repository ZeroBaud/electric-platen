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
    std::string heading = ""; // Drawn above this field, to begin a group.
    bool check = false; // A check box: the value is "On", "Off" or empty when mixed.
    bool changed = false; // Only explicitly changed fields reach the editing operation.
    size_t max_length = 24; // Maximum text characters; remarks may allow 28.
};
// Extra buttons stage edits inside a form without accepting the document change.
struct FormButton {
    std::string label; // An ampersand marks its distinct Alt shortcut.
    std::function<std::string(std::vector<FormField>&)> run; // Empty result means success; text explains an error.
};
// Optional hooks keep multi-action dialogs on the same keyboard and mouse policy.
struct FormExtras {
    std::vector<FormButton> buttons; // Staging actions preceding OK and Cancel.
    std::function<void(std::vector<FormField>&,size_t)> changed; // Refresh dependent fields after a choice changes.
    std::function<std::string(std::vector<FormField>&)> accept; // Stage any pending fields before OK.
};
// Keep a private draft until OK; invalid input focuses its field and explains the range.
bool form_dialog(const Redraw& redraw, const std::string& title, std::vector<FormField>& fields,
                 const std::string& note = "", const FormExtras& extras = {});
} // namespace ep::ui
