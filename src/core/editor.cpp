#include "core/editor.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>

#include "core/textio.hpp"

namespace ep {

void Editor::relayout() {
    layout_.build(doc_, page_);
    cursor_ = doc_.clamp(cursor_);
}

void Editor::moved() {
    goal_column_ = layout_.column_of(cursor_);
}

void Editor::type(char32_t c) {
    char32_t one[1] = {c};
    type(std::u32string_view(one, 1));
}

void Editor::type(std::u32string_view text) {
    if (text.empty()) return;
    cursor_ = doc_.insert(cursor_, text);
    modified_ = true;
    relayout();
    moved();
}

void Editor::enter() {
    cursor_ = doc_.split(cursor_);
    modified_ = true;
    relayout();
    moved();
}

void Editor::backspace() {
    Position before = cursor_;
    cursor_ = doc_.erase_before(cursor_);
    if (!(cursor_ == before)) modified_ = true;
    relayout();
    moved();
}

void Editor::del() {
    size_t paras = doc_.size();
    size_t len = doc_[cursor_.para].size();
    cursor_ = doc_.erase_at(cursor_);
    if (doc_.size() != paras || doc_[cursor_.para].size() != len) modified_ = true;
    relayout();
    moved();
}

void Editor::left() {
    if (cursor_.offset > 0) --cursor_.offset;
    else if (cursor_.para > 0) cursor_ = {cursor_.para - 1, doc_[cursor_.para - 1].size()};
    moved();
}

void Editor::right() {
    if (cursor_.offset < doc_[cursor_.para].size()) ++cursor_.offset;
    else if (cursor_.para + 1 < doc_.size()) cursor_ = {cursor_.para + 1, 0};
    moved();
}

void Editor::vertical(long delta) {
    long target = static_cast<long>(line()) + delta;
    long last = static_cast<long>(layout_.lines().size()) - 1;
    target = std::clamp(target, 0L, last);
    cursor_ = layout_.at(static_cast<size_t>(target), goal_column_);
}

void Editor::up() { vertical(-1); }
void Editor::down() { vertical(1); }
void Editor::page_up(size_t rows) { vertical(-static_cast<long>(std::max<size_t>(rows, 1))); }
void Editor::page_down(size_t rows) { vertical(static_cast<long>(std::max<size_t>(rows, 1))); }

void Editor::line_start() {
    cursor_ = layout_.at(line(), 0);
    moved();
}

void Editor::line_end() {
    const Line& l = layout_.lines()[line()];
    cursor_ = layout_.at(line(), l.length);
    moved();
}

void Editor::doc_start() {
    cursor_ = {0, 0};
    moved();
}

void Editor::doc_end() {
    cursor_ = doc_.end();
    moved();
}

void Editor::clear() {
    doc_ = Document();
    cursor_ = {};
    goal_column_ = 0;
    modified_ = false;
    filename_.clear();
    format_ = Format::Word;
    word_ = WordInfo();
    relayout();
}

Editor::Format Editor::format_for(const std::string& path) {
    std::string ext = std::filesystem::path(path).extension().string();
    for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".doc" ? Format::Word : Format::Text;
}

std::string Editor::load(const std::string& path) {
    const std::string bytes = read_file(path);
    WordInfo info;
    Format format = is_word_file(bytes) ? Format::Word : Format::Text;
    Document loaded = format == Format::Word ? parse_word(bytes, info) : parse_text(bytes);
    doc_ = std::move(loaded);
    format_ = format;
    word_ = std::move(info);
    cursor_ = {};
    goal_column_ = 0;
    modified_ = false;
    filename_ = path;
    relayout();
    return word_.has_extras ? "Page setup, summary and footnotes in this file are not kept when saving yet" : "";
}

std::string Editor::save(const std::string& path, Format format) {
    std::string note;
    if (format == Format::Word) {
        size_t lost = 0;
        write_file(path, format_word(doc_, word_, lost));
        if (lost) note = std::to_string(lost) + " characters not in code page " + std::to_string(word_.code_page) +
                         " were saved as ?";
    } else {
        write_text_file(path, doc_);
    }
    format_ = format;
    modified_ = false;
    filename_ = path;
    return note;
}

}  // namespace ep
