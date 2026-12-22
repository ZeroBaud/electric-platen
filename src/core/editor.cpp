#include "core/editor.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>

#include "core/textio.hpp"

namespace ep {

void Editor::select(bool extend) {
    if (!extend) selection_start_.reset();
    else if (!selection_start_) selection_start_ = cursor_;
    pending_format_.reset();
}

bool Editor::selected(Position position) const {
    return has_selection() && position >= std::min(*selection_start_, cursor_) &&
           position < std::max(*selection_start_, cursor_);
}

FormatBytes Editor::current_format() const {
    if (pending_format_) return without_field_mark(*pending_format_);
    Position source = cursor_;
    if (has_selection()) source = std::min(*selection_start_, cursor_);
    else if (source.offset > 0) --source.offset;
    // A field's appearance can be copied, but new text must stay ordinary text.
    const FormatBytes& format = source.offset < document_[source.paragraph].size()
                                    ? document_.char_format(source.paragraph, source.offset)
                                    : document_.mark_format(source.paragraph);
    return without_field_mark(format);
}

void Editor::format_character(CharacterField field, int value) {
    if (has_selection()) {
        document_.format_range(*selection_start_, cursor_, [&](const FormatBytes& format) {
            return character_change(format, field, value);
        });
        modified_ = true;
    } else {
        pending_format_ = character_change(current_format(), field, value);
    }
}

void Editor::toggle_character(CharacterField field) {
    bool all_on = character_value(current_format(), field) != 0;
    if (has_selection()) {
        all_on = true;
        const Position first = std::min(*selection_start_, cursor_);
        const Position last = std::max(*selection_start_, cursor_);
        for (size_t paragraph = first.paragraph; paragraph <= last.paragraph; ++paragraph) {
            const size_t start = paragraph == first.paragraph ? first.offset : 0;
            const size_t end = paragraph == last.paragraph ? last.offset : document_[paragraph].size();
            for (size_t offset = start; offset < end; ++offset)
                all_on = all_on && character_value(document_.char_format(paragraph, offset), field);
            // The paragraph mark is selected too when the selection runs past it.
            if (paragraph < last.paragraph)
                all_on = all_on && character_value(document_.mark_format(paragraph), field);
        }
    }
    format_character(field, !all_on);
}

bool Editor::erase_selection() {
    if (!has_selection()) {
        selection_start_.reset();
        return false;
    }
    cursor_ = document_.erase_range(*selection_start_, cursor_);
    selection_start_.reset();
    modified_ = true;
    relayout();
    moved();
    return true;
}

void Editor::relayout() {
    layout_.build(document_, page_);
    cursor_ = document_.clamp(cursor_);
}

void Editor::moved() {
    goal_column_ = layout_.column_of(cursor_);
}

void Editor::type(char32_t character) {
    char32_t one[1] = {character};
    type(std::u32string_view(one, 1));
}

void Editor::type(std::u32string_view text) {
    if (text.empty()) return;
    const FormatBytes format = current_format();
    erase_selection();
    cursor_ = document_.insert_formatted(cursor_, text, format);
    pending_format_ = format;   // the next letter typed continues the same
    modified_ = true;
    relayout();
    moved();
}

void Editor::enter() {
    const FormatBytes format = current_format();
    erase_selection();
    cursor_ = document_.split(cursor_);
    // Carry the formatting over to the new paragraph, even while it is empty.
    document_.set_mark_format(cursor_, format);
    pending_format_ = format;
    modified_ = true;
    relayout();
    moved();
}

// Word stores a page break as the end of its paragraph.
void Editor::page_break() {
    type(U'\f');
    enter();
}

void Editor::backspace() {
    if (erase_selection()) return;
    pending_format_.reset();
    // The paragraph boundary created by a break is part of that single edit unit.
    if (cursor_.offset == 0 && cursor_.paragraph > 0) {
        const auto& previous = document_[cursor_.paragraph - 1];
        if (!previous.empty() && is_break(previous.back()))
            cursor_ = document_.erase_before(cursor_);
    }
    Position before = cursor_;
    cursor_ = document_.erase_before(cursor_);
    if (!(cursor_ == before)) modified_ = true;
    relayout();
    moved();
}

void Editor::delete_char() {
    if (erase_selection()) return;
    pending_format_.reset();
    size_t paragraphs_before = document_.size();
    size_t length_before = document_[cursor_.paragraph].size();
    const auto& text = document_[cursor_.paragraph];
    // Deleting the rule also removes its paragraph boundary, restoring the text flow.
    const bool joins_break = cursor_.offset < text.size() && is_break(text[cursor_.offset]) &&
                             cursor_.offset + 1 == text.size() && cursor_.paragraph + 1 < document_.size();
    cursor_ = document_.erase_at(cursor_);
    if (joins_break) cursor_ = document_.erase_at(cursor_);
    if (document_.size() != paragraphs_before || document_[cursor_.paragraph].size() != length_before) modified_ = true;
    relayout();
    moved();
}

void Editor::left() {
    pending_format_.reset();
    if (cursor_.offset > 0) --cursor_.offset;
    else if (cursor_.paragraph > 0) cursor_ = {cursor_.paragraph - 1, document_[cursor_.paragraph - 1].size()};
    moved();
}

void Editor::right() {
    pending_format_.reset();
    if (cursor_.offset < document_[cursor_.paragraph].size()) ++cursor_.offset;
    else if (cursor_.paragraph + 1 < document_.size()) cursor_ = {cursor_.paragraph + 1, 0};
    moved();
}

void Editor::vertical(long delta) {
    pending_format_.reset();
    long target_line = static_cast<long>(line()) + delta;
    long last_line = static_cast<long>(layout_.lines().size()) - 1;
    target_line = std::clamp(target_line, 0L, last_line);
    cursor_ = layout_.position_at(static_cast<size_t>(target_line), goal_column_);
}

void Editor::up() { vertical(-1); }
void Editor::down() { vertical(1); }
void Editor::page_up(size_t rows) { vertical(-static_cast<long>(std::max<size_t>(rows, 1))); }
void Editor::page_down(size_t rows) { vertical(static_cast<long>(std::max<size_t>(rows, 1))); }

void Editor::line_start() {
    pending_format_.reset();
    cursor_ = layout_.position_at(line(), 0);
    moved();
}

void Editor::line_end() {
    pending_format_.reset();
    const Line& current_line = layout_.lines()[line()];
    const size_t text_end = current_line.start + current_line.length;
    const auto& paragraph = document_[current_line.paragraph];
    // Before a rule, End reaches the insertion point after all the text. That
    // position belongs to the rule's line; ordinary wrap boundaries still stop
    // one character short so End stays on the wrapped line.
    if (text_end < paragraph.size() && is_break(paragraph[text_end]))
        cursor_ = {current_line.paragraph, text_end};
    else
        cursor_ = layout_.position_at(line(), current_line.length);
    moved();
}

void Editor::doc_start() {
    pending_format_.reset();
    cursor_ = {0, 0};
    moved();
}

void Editor::doc_end() {
    pending_format_.reset();
    cursor_ = document_.end();
    moved();
}

void Editor::clear() {
    selection_start_.reset();
    pending_format_.reset();
    document_ = Document();
    cursor_ = {};
    goal_column_ = 0;
    modified_ = false;
    filename_.clear();
    file_format_ = FileFormat::Word;
    word_info_ = WordInfo();
    relayout();
}

Editor::FileFormat Editor::file_format_for(const std::string& path) {
    std::string extension = std::filesystem::path(path).extension().string();
    for (auto& character : extension) character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    return extension == ".doc" ? FileFormat::Word : FileFormat::Text;
}

std::string Editor::load(const std::string& path) {
    const std::string bytes = read_file(path);
    WordInfo word_info;
    FileFormat file_format = is_word_file(bytes) ? FileFormat::Word : FileFormat::Text;
    Document loaded = file_format == FileFormat::Word ? parse_word(bytes, word_info) : parse_text(bytes);
    selection_start_.reset();
    pending_format_.reset();
    document_ = std::move(loaded);
    file_format_ = file_format;
    word_info_ = std::move(word_info);
    cursor_ = {};
    goal_column_ = 0;
    modified_ = false;
    filename_ = path;
    relayout();
    return word_info_.has_extras ? "Page setup, summary and footnotes in this file are not kept when saving yet" : "";
}

std::string Editor::save(const std::string& path, FileFormat file_format) {
    std::string note;
    if (file_format == FileFormat::Word) {
        size_t lost_count = 0;
        write_file(path, format_word(document_, word_info_, lost_count));
        if (lost_count) note = std::to_string(lost_count) + " characters not in code page " +
                                 std::to_string(word_info_.code_page) +
                         " were saved as ?";
    } else {
        write_text_file(path, document_);
    }
    file_format_ = file_format;
    modified_ = false;
    filename_ = path;
    return note;
}

}  // namespace ep
