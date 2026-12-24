#pragma once
// Screen-independent keyboard decisions shared by every modal dialog.
#include <cctype>
#include <string>
#include <vector>

namespace ep::ui {
// Logical keys keep terminal encodings out of the dialog policy.
enum class DialogKey { Control, Next, Previous, Enter, Escape, Space, Letter };
// Actions leave control-specific editing to the caller.
enum class DialogAction { Control, Next, Previous, Accept, Cancel, Shortcut };
// A decoded key records Alt separately so unused Alt letters cannot become text.
struct DialogInput {
    DialogKey key = DialogKey::Control;
    wchar_t letter = 0;
    bool alt = false;
};
// Resolve common keys before individual controls interpret their own input.
inline DialogAction dialog_action(DialogInput input, bool text_or_list, bool button, bool colors = false) {
    switch (input.key) {
        case DialogKey::Next: return DialogAction::Next;
        case DialogKey::Previous: return DialogAction::Previous;
        case DialogKey::Enter: return DialogAction::Accept;
        case DialogKey::Escape: return DialogAction::Cancel;
        case DialogKey::Space: return button ? DialogAction::Accept : DialogAction::Control;
        case DialogKey::Letter:
            if (colors && !input.alt && ((input.letter >= L'a' && input.letter <= L'p') ||
                (input.letter >= L'A' && input.letter <= L'P') || input.letter == L's' || input.letter == L'S'))
                return DialogAction::Control;
            return input.alt || !text_or_list ? DialogAction::Shortcut : DialogAction::Control;
        default: return DialogAction::Control;
    }
}
// Give generated choice rows distinct letters, choosing the first unused letter.
inline std::vector<std::string> choice_labels(const std::vector<std::string>& plain_labels) {
    std::vector<std::string> labels;
    std::string used;
    for (auto label : plain_labels) {
        for (size_t position = 0; position < label.size(); ++position) {
            const char letter = static_cast<char>(std::tolower(static_cast<unsigned char>(label[position])));
            if (!std::isalpha(static_cast<unsigned char>(letter)) || used.find(letter) != std::string::npos) continue;
            used += letter;
            label.insert(position, "&");
            break;
        }
        labels.push_back(label);
    }
    return labels;
}

// Search after the current selection and wrap once, like a desktop file list.
inline int next_initial(const std::vector<std::string>& entries, int selected, char letter) {
    const int count = static_cast<int>(entries.size());
    for (int distance = 1; distance <= count; ++distance) {
        const int candidate = (selected + distance) % count;
        if (!entries[candidate].empty() &&
            std::tolower(static_cast<unsigned char>(entries[candidate][0])) ==
            std::tolower(static_cast<unsigned char>(letter))) return candidate;
    }
    return selected;
}
} // namespace ep::ui
