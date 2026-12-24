// History, clipboard and searching share the editor's mutation boundary.
#include "core/editor.hpp"
#include <algorithm>

namespace ep {
namespace {
// Temporary note-link identity, used only inside a compound change.
constexpr char kReferenceTag[] = "\x01reference";
// Estimate retained bytes including per-character formatting storage.
size_t paragraph_bytes(const std::vector<ParagraphData>& paragraphs) {
    size_t bytes = 0;
    for (const auto& paragraph : paragraphs) {
        for (const auto& anchor : paragraph.anchors)
            bytes += sizeof(Anchor) + anchor.name.size() + anchor.bookmark_name.size();
        bytes += sizeof(ParagraphData) + paragraph.text.size() * sizeof(char32_t);
        bytes += paragraph.mark_format.size() + paragraph.para_format.size();
        for (const auto& format : paragraph.char_formats) bytes += sizeof(FormatBytes) + format.size();
    }
    return bytes;
}
// CP437 letters with uppercase partners, independent of the host locale.
char32_t folded(char32_t character) {
    const std::u32string upper = U"ABCDEFGHIJKLMNOPQRSTUVWXYZÇÜÉÄÅÆÖÑΣΦΘΩ";
    const std::u32string lower = U"abcdefghijklmnopqrstuvwxyzçüéäåæöñσφθω";
    const size_t found = upper.find(character);
    return found == std::u32string::npos ? character : lower[found];
}
// Accented CP437 letters count as word characters too.
bool word_character(char32_t character) {
    return (character >= U'a' && character <= U'z') || (character >= U'A' && character <= U'Z') ||
           (character >= U'0' && character <= U'9') || character == U'_' ||
           std::u32string(U"ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜáíóúñÑαΓπΣσµτΦΘΩδφεß").find(character) !=
               std::u32string::npos;
}
// Match within a paragraph, checking word edges against the original text.
bool matches(const std::u32string& text, size_t offset, const Editor::Search& search) {
    if (search.text.empty() || offset + search.text.size() > text.size()) return false;
    for (size_t character = 0; character < search.text.size(); ++character) {
        const char32_t actual = text[offset + character], wanted = search.text[character];
        if (search.match_case ? actual != wanted : folded(actual) != folded(wanted)) return false;
    }
    const size_t end = offset + search.text.size();
    return !search.whole_word || ((offset == 0 || !word_character(text[offset - 1])) &&
                                 (end == text.size() || !word_character(text[end])));
}
}

// Capture the affected range, trimming unchanged paragraphs before retaining a step.
void Editor::change(const std::string& kind, const std::function<void()>& operation) {
    Step step;
    const size_t original_size = document_.size();
    size_t first = cursor_.paragraph, last = cursor_.paragraph;
    if (has_selection()) {
        first = std::min(first, selection_start_->paragraph);
        last = std::max(last, selection_start_->paragraph);
    }
    // Joins can consume the adjacent paragraph; include it before mutating.
    if (kind == "backspace" && first > 0) --first;
    if (kind == "delete" && last + 1 < original_size) ++last;
    if (kind == "replace all") { first = 0; last = original_size - 1; }
    // References can remove distant note paragraphs; capture them before trimming the step.
    bool whole = kind == "paste";
    for (size_t paragraph = first; paragraph <= last; ++paragraph)
        for (const auto& anchor : document_.anchors(paragraph))
            whole = whole || anchor.kind == Anchor::NoteReference;
    if (whole) { first = 0; last = original_size - 1; }
    step.first = first;
    for (size_t paragraph = first; paragraph <= last; ++paragraph)
        step.before.push_back(document_.paragraph_data(paragraph));
    step.cursor_before = cursor_;
    step.selection_before = selection_start_;
    step.state_before = state_;
    // Private temporary names identify surviving references even when identical characters are deleted.
    // The names never reach history, the clipboard or a saved document.
    std::vector<std::string> reference_names, note_names;
    if (whole) {
        std::vector<Position> places;
        for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph)
            for (const auto& anchor : document_.anchors(paragraph))
                if (anchor.kind == Anchor::NoteReference) places.push_back({paragraph, anchor.offset});
        std::sort(places.begin(), places.end());
        reference_names.resize(places.size());
        size_t note = 0;
        for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph) {
            auto data = document_.paragraph_data(paragraph);
            for (auto& anchor : data.anchors) {
                if (anchor.kind == Anchor::NoteReference) {
                    const size_t ordinal = static_cast<size_t>(std::lower_bound(places.begin(), places.end(),
                        Position{paragraph, anchor.offset}) - places.begin());
                    reference_names[ordinal] = anchor.name;
                    anchor.name = std::string(kReferenceTag) + std::to_string(ordinal);
                } else if (anchor.kind == Anchor::NoteText) {
                    note_names.push_back(anchor.name);
                    anchor.name = std::string(kReferenceTag) + std::to_string(note++);
                }
            }
            document_.splice(paragraph, 1, {data});
        }
    }
    changing_ = true;
    try { operation(); } catch (...) {
        changing_ = false;
        if (whole) document_.splice(0, document_.size(), step.before);
        throw;
    }
    changing_ = false;
    if (whole) {
        std::vector<std::string> surviving;
        for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph)
            for (const auto& anchor : document_.anchors(paragraph))
                if (anchor.kind == Anchor::NoteReference) surviving.push_back(anchor.name);
        // Remove orphaned notes backwards so earlier paragraph indices remain valid.
        size_t limit = document_.size();
        for (size_t paragraph = document_.size(); paragraph-- > 0;) {
            const auto data = document_.paragraph_data(paragraph);
            for (const auto& anchor : data.anchors) if (anchor.kind == Anchor::NoteText) {
                if (anchor.name.starts_with(kReferenceTag) &&
                    std::find(surviving.begin(), surviving.end(), anchor.name) == surviving.end()) {
                    document_.splice(paragraph, limit - paragraph, {});
                    if (cursor_.paragraph >= limit) cursor_.paragraph -= limit - paragraph;
                    else if (cursor_.paragraph >= paragraph) cursor_ = {paragraph - 1, 0};
                }
                limit = paragraph;
            }
        }
        for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph) {
            auto data = document_.paragraph_data(paragraph);
            for (auto& anchor : data.anchors)
                if ((anchor.kind == Anchor::NoteReference || anchor.kind == Anchor::NoteText) &&
                    anchor.name.starts_with(kReferenceTag)) {
                    const size_t ordinal = std::stoul(anchor.name.substr(sizeof(kReferenceTag) - 1));
                    anchor.name = anchor.kind == Anchor::NoteReference ? reference_names[ordinal] : note_names[ordinal];
                }
            document_.splice(paragraph, 1, {data});
        }
        relayout();
        moved();
    }
    const size_t after_count = last - first + 1 + document_.size() - original_size;
    for (size_t paragraph = first; paragraph < first + after_count; ++paragraph)
        step.after.push_back(document_.paragraph_data(paragraph));
    while (!step.before.empty() && !step.after.empty() && step.before.back() == step.after.back()) {
        step.before.pop_back(); step.after.pop_back();
    }
    while (!step.before.empty() && !step.after.empty() && step.before.front() == step.after.front()) {
        step.before.erase(step.before.begin()); step.after.erase(step.after.begin()); ++step.first;
    }
    if (step.before.empty() && step.after.empty()) { break_group(); modified_ = state_ != saved_state_; return; }
    history_.resize(history_position_);
    step.cursor_after = cursor_; step.selection_after = selection_start_;
    step.state_after = state_ = next_state_++;
    if (!history_.empty() && group_ == kind && step.first == history_.back().first &&
        step.before == history_.back().after && step.cursor_before == history_.back().cursor_after &&
        (kind == "typing" || kind == "backspace" || kind == "delete")) {
        Step& previous = history_.back();
        previous.after = std::move(step.after);
        previous.cursor_after = step.cursor_after; previous.selection_after = step.selection_after;
        previous.state_after = state_;
    } else history_.push_back(std::move(step));
    // Replacement and formatting do not change paragraph counts. Keep disjoint
    // changed paragraphs separately when unchanged paragraphs lie between them.
    Step& retained = history_.back();
    if (retained.before.size() == retained.after.size() && retained.before.size() > 1 &&
        kind != "typing" && kind != "backspace" && kind != "delete") {
        for (size_t paragraph = 0; paragraph < retained.before.size(); ++paragraph)
            if (retained.before[paragraph] != retained.after[paragraph])
                retained.separate.push_back({retained.first + paragraph,
                    std::move(retained.before[paragraph]), std::move(retained.after[paragraph])});
        retained.before.clear(); retained.after.clear();
    }
    group_ = kind;
    history_position_ = history_.size();
    history_limit(history_limit_);
    modified_ = state_ != saved_state_;
}

// Drop the oldest complete steps until the byte budget is satisfied, but keep the newest.
void Editor::history_limit(size_t bytes) {
    history_limit_ = bytes;
    size_t used = 0;
    // Include disjoint records in the same byte budget as ordinary edits.
    const auto step_bytes = [](const Step& step) {
        size_t bytes = sizeof(Step) + paragraph_bytes(step.before) + paragraph_bytes(step.after);
        for (const auto& paragraph : step.separate)
            bytes += sizeof(ParagraphChange) + paragraph_bytes({paragraph.before, paragraph.after});
        return bytes;
    };
    for (const auto& step : history_) used += step_bytes(step);
    while (used > bytes && history_.size() > 1) {
        used -= step_bytes(history_.front());
        history_.erase(history_.begin());
        if (history_position_) --history_position_;
    }
}

// Restore the selection as well as the document so replacement can be undone naturally.
void Editor::undo() {
    break_group();
    if (!can_undo()) return;
    const Step& step = history_[--history_position_];
    if (step.separate.empty()) document_.splice(step.first, step.after.size(), step.before);
    else for (const auto& paragraph : step.separate)
        document_.splice(paragraph.paragraph, 1, {paragraph.before});
    cursor_ = step.cursor_before; selection_start_ = step.selection_before; state_ = step.state_before;
    pending_format_.reset(); modified_ = state_ != saved_state_; relayout(); moved();
}

// Replay retained bytes without running the original command again.
void Editor::redo() {
    break_group();
    if (!can_redo()) return;
    const Step& step = history_[history_position_++];
    if (step.separate.empty()) document_.splice(step.first, step.before.size(), step.after);
    else for (const auto& paragraph : step.separate)
        document_.splice(paragraph.paragraph, 1, {paragraph.after});
    cursor_ = step.cursor_after; selection_start_ = step.selection_after; state_ = step.state_after;
    pending_format_.reset(); modified_ = state_ != saved_state_; relayout(); moved();
}

// Select all paragraphs including their intervening marks.
void Editor::select_all() { break_group(); selection_start_ = Position{}; cursor_ = document_.end(); }

// Return a single-paragraph selection for search prefill.
std::u32string Editor::selected_text() const {
    if (!has_selection() || selection_start_->paragraph != cursor_.paragraph) return {};
    const size_t first = std::min(selection_start_->offset, cursor_.offset);
    return document_[cursor_.paragraph].substr(first, std::max(selection_start_->offset, cursor_.offset) - first);
}

// Copy opaque properties along with the selected characters.
void Editor::copy() {
    break_group();
    if (!has_selection()) return;
    clipboard_.clear(); clipboard_sections_.clear(); clipboard_notes_.clear();
    const Position first = std::min(cursor_, *selection_start_);
    Position last = std::max(cursor_, *selection_start_);
    std::vector<size_t> notes;
    for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph)
        for (const auto& anchor : document_.anchors(paragraph))
            if (anchor.kind == Anchor::NoteText) notes.push_back(paragraph);
    if (!notes.empty() && first.paragraph < notes.front() && last.paragraph >= notes.front())
        last = {notes.front() - 1, document_[notes.front() - 1].size()};
    size_t reference = 0;
    for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph) {
        auto anchors = document_.anchors(paragraph);
        std::stable_sort(anchors.begin(), anchors.end(), [](const Anchor& left, const Anchor& right) {
            return left.offset < right.offset;
        });
        for (const auto& anchor : anchors) if (anchor.kind == Anchor::NoteReference) {
            const Position place{paragraph, anchor.offset};
            if (place >= first && place < last && reference < notes.size()) {
                std::vector<ParagraphData> text;
                const size_t end = reference + 1 < notes.size() ? notes[reference + 1] : document_.size();
                for (size_t part = notes[reference]; part < end; ++part) {
                    auto data = document_.paragraph_data(part);
                    for (auto& character : data.text) if (is_section_break(character)) {
                        clipboard_sections_.push_back(document_.section_format(character));
                        character = kFirstSectionBreak + clipboard_sections_.size() - 1;
                    }
                    text.push_back(std::move(data));
                }
                clipboard_notes_.push_back(std::move(text));
            }
            ++reference;
        }
    }
    for (size_t paragraph = first.paragraph; paragraph <= last.paragraph; ++paragraph) {
        ParagraphData data = document_.paragraph_data(paragraph);
        const size_t start = paragraph == first.paragraph ? first.offset : 0;
        const size_t end = paragraph == last.paragraph ? last.offset : data.text.size();
        data.text = data.text.substr(start, end - start);
        data.char_formats = {data.char_formats.begin() + static_cast<std::ptrdiff_t>(start),
                             data.char_formats.begin() + static_cast<std::ptrdiff_t>(end)};
        std::erase_if(data.anchors, [&](const Anchor& anchor) {
            if (anchor.kind == Anchor::NoteText) return true;
            const bool endpoint = anchor.kind == Anchor::BookmarkStart || anchor.kind == Anchor::BookmarkEnd;
            return anchor.offset < start || (endpoint ? anchor.offset > end : anchor.offset >= end);
        });
        for (auto& anchor : data.anchors) anchor.offset -= start;
        // Remap source section indices into the clipboard's private property list.
        for (auto& character : data.text) if (is_section_break(character)) {
            clipboard_sections_.push_back(document_.section_format(character));
            character = kFirstSectionBreak + clipboard_sections_.size() - 1;
        }
        clipboard_.push_back(std::move(data));
    }
}

// Cut is one history step, leaving the program clipboard intact on undo.
void Editor::cut() { if (has_selection()) { copy(); change("cut", [&] { erase_selection(); }); } }

// Paste through the document's insertion rules so destination places move with their text.
void Editor::paste() {
    if (!can_paste()) return;
    break_group();
    change("paste", [&] {
        erase_selection();
        std::vector<std::string> existing, complete;
        for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph)
            for (const auto& anchor : document_.anchors(paragraph))
                if (anchor.kind == Anchor::BookmarkStart || anchor.kind == Anchor::BookmarkEnd)
                    existing.push_back(anchor.name);
        std::vector<ParagraphData> pasted = clipboard_;
        for (const auto& note : clipboard_notes_) pasted.insert(pasted.end(), note.begin(), note.end());
        for (const auto& data : pasted)
            for (const auto& start : data.anchors) if (start.kind == Anchor::BookmarkStart)
                for (const auto& ending : pasted)
                    for (const auto& end : ending.anchors)
                        if (end.kind == Anchor::BookmarkEnd && end.name == start.name &&
                            std::find(existing.begin(), existing.end(), start.name) == existing.end())
                            complete.push_back(start.name);
        // Count references preceding the insertion to find the new notes' ordinal position.
        std::vector<std::string> live_references;
        for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph)
            for (const auto& anchor : document_.anchors(paragraph))
                if (anchor.kind == Anchor::NoteReference) live_references.push_back(anchor.name);
        size_t preceding = 0;
        for (size_t paragraph = 0; paragraph <= cursor_.paragraph; ++paragraph)
            for (const auto& anchor : document_.anchors(paragraph))
                if (anchor.kind == Anchor::NoteReference && Position{paragraph, anchor.offset} < cursor_) ++preceding;
        bool body = true;
        for (size_t paragraph = 0; paragraph <= cursor_.paragraph; ++paragraph)
            for (const auto& anchor : document_.anchors(paragraph))
                if (anchor.kind == Anchor::NoteText) body = false;
        const FormatBytes final_mark = document_.mark_format(cursor_.paragraph);
        for (size_t part = 0; part < clipboard_.size(); ++part) {
            if (part) cursor_ = document_.split(cursor_);
            auto data = clipboard_[part];
            const Position begin = cursor_;
            for (size_t character = 0; character < data.text.size(); ++character) {
                char32_t text = data.text[character];
                if (is_section_break(text))
                    text = document_.import_section(clipboard_sections_[text - kFirstSectionBreak]);
                cursor_ = document_.insert_formatted(cursor_, std::u32string(1, text), data.char_formats[character]);
            }
            auto destination = document_.paragraph_data(begin.paragraph);
            for (auto anchor : data.anchors) {
                if (anchor.kind == Anchor::NoteReference && !body) continue;
                if ((anchor.kind == Anchor::BookmarkStart || anchor.kind == Anchor::BookmarkEnd) &&
                    std::find(complete.begin(), complete.end(), anchor.name) == complete.end()) continue;
                anchor.offset += begin.offset;
                destination.anchors.push_back(std::move(anchor));
            }
            destination.mark_format = part + 1 < clipboard_.size() ? data.mark_format : final_mark;
            if (clipboard_.size() > 1) destination.para_format = data.para_format;
            document_.splice(begin.paragraph, 1, {destination});
        }
        if (body && !clipboard_notes_.empty()) {
            size_t insert_at = document_.size(), ordinal = 0;
            for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph)
                for (const auto& anchor : document_.anchors(paragraph))
                    if (anchor.kind == Anchor::NoteText &&
                        std::find(live_references.begin(), live_references.end(), anchor.name) != live_references.end() &&
                        ordinal++ == preceding) insert_at = paragraph;
            std::vector<ParagraphData> notes;
            for (auto note : clipboard_notes_) {
                for (auto& data : note) {
                    for (auto& character : data.text) if (is_section_break(character))
                        character = document_.import_section(clipboard_sections_[character - kFirstSectionBreak]);
                    std::erase_if(data.anchors, [&](const Anchor& anchor) {
                        return (anchor.kind == Anchor::BookmarkStart || anchor.kind == Anchor::BookmarkEnd) &&
                            std::find(complete.begin(), complete.end(), anchor.name) == complete.end();
                    });
                }
                notes.insert(notes.end(), note.begin(), note.end());
            }
            document_.splice(insert_at, 0, notes);
        }
        pending_format_.reset();
        relayout();
        moved();
    });
}

// Enumerating matches avoids searching newly inserted replacement text.
bool Editor::find_next(bool& wrapped) {
    break_group(); wrapped = false;
    if (search.text.empty()) return false;
    std::vector<Position> found;
    for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph)
        for (size_t offset = 0; offset < document_[paragraph].size(); ++offset)
            if (matches(document_[paragraph], offset, search)) found.push_back({paragraph, offset});
    if (found.empty()) return false;
    Position start = cursor_;
    if (search.up && has_selection()) start = std::min(cursor_, *selection_start_);
    auto chosen = found.end();
    if (search.up) {
        for (auto candidate = found.begin(); candidate != found.end(); ++candidate)
            if (*candidate < start) chosen = candidate;
        if (chosen == found.end()) { chosen = found.end() - 1; wrapped = true; }
    } else {
        chosen = std::lower_bound(found.begin(), found.end(), start);
        if (chosen == found.end()) { chosen = found.begin(); wrapped = true; }
    }
    selection_start_ = *chosen; cursor_ = {chosen->paragraph, chosen->offset + search.text.size()};
    pending_format_.reset(); moved(); return true;
}

// Replace only a matching selection, using its first character's appearance.
bool Editor::replace() {
    if (!has_selection() || selection_start_->paragraph != cursor_.paragraph) return false;
    const Position first = std::min(cursor_, *selection_start_);
    if (selected_text().size() != search.text.size() || !matches(document_[first.paragraph], first.offset, search))
        return false;
    change("replace", [&] { type(search.replacement); if (search.replacement.empty()) erase_selection(); });
    return true;
}

// Work backwards over original matches so replacement text is never searched.
size_t Editor::replace_all() {
    if (search.text.empty()) return 0;
    std::vector<Position> found;
    for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph)
        for (size_t offset = 0; offset < document_[paragraph].size();) {
            if (matches(document_[paragraph], offset, search)) {
                found.push_back({paragraph, offset}); offset += search.text.size();
            } else ++offset;
        }
    change("replace all", [&] {
        for (auto match = found.rbegin(); match != found.rend(); ++match) {
            // Each match takes its own first character, not the previous replacement's format.
            pending_format_.reset();
            selection_start_ = *match; cursor_ = {match->paragraph, match->offset + search.text.size()};
            type(search.replacement); if (search.replacement.empty()) erase_selection();
        }
    });
    return found.size();
}
} // namespace ep
