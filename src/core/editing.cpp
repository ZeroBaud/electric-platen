// History, clipboard and searching share the editor's mutation boundary.
#include "core/editor.hpp"
#include <algorithm>
#include <string_view>

namespace ep {
namespace {
// Temporary note-link identity, used only inside a compound change.
constexpr char kReferenceTag[] = "\x01reference";
// Count sheet snapshots conservatively, only when a sheet command retains one.
size_t sheet_history_bytes(const StyleSheet& sheet) {
    size_t bytes=sizeof(StyleSheet);
    for (const auto& style : sheet.styles)
        bytes+=sizeof(Style)+style.key.size()+style.remark.size()*sizeof(char32_t)+style.characters.size()+style.paragraph.size();
    return bytes;
}
// Estimate the memory one paragraph of history holds.
size_t paragraph_bytes(const StoredParagraph& paragraph) {
    size_t bytes = sizeof(StoredParagraph) + paragraph.text.size() * (sizeof(char32_t) + sizeof(uint32_t));
    for (const auto& anchor : paragraph.anchors)
        bytes += sizeof(Anchor) + anchor.name.size() + anchor.bookmark_name.size();
    return bytes;
}
// CP437 letters with uppercase partners, independent of the host locale.
constexpr std::u32string_view kAccentedUpper = U"ÇÜÉÄÅÆÖÑΣΦΘΩ";
constexpr std::u32string_view kAccentedLower = U"çüéäåæöñσφθω";
constexpr char32_t kFirstAccented = 128, kCaseDistance = U'a' - U'A';
char32_t folded(char32_t character) {
    if (character < kFirstAccented)
        return character >= U'A' && character <= U'Z' ? character + kCaseDistance : character;
    const size_t found = kAccentedUpper.find(character);
    return found == std::u32string_view::npos ? character : kAccentedLower[found];
}
// The other direction: the capital of a small letter, or the character itself.
char32_t raised(char32_t character) {
    if (character < kFirstAccented)
        return character >= U'a' && character <= U'z' ? character - kCaseDistance : character;
    const size_t found = kAccentedLower.find(character);
    return found == std::u32string_view::npos ? character : kAccentedUpper[found];
}
// Accented CP437 letters count as word characters too.
bool word_character(char32_t character) {
    return (character >= U'a' && character <= U'z') || (character >= U'A' && character <= U'Z') ||
           (character >= U'0' && character <= U'9') || character == U'_' ||
           std::u32string_view(U"ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜáíóúñÑαΓπΣσµτΦΘΩδφεß").find(character) !=
               std::u32string_view::npos;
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
constexpr size_t kNoMatch = static_cast<size_t>(-1);
// The first match at or after a place in one paragraph. Nearly every character fails on its first
// letter, so that is all this looks at until one fits: a long document must search fast on a 386.
size_t first_match(const std::u32string& text, size_t from, const Editor::Search& search) {
    if (search.text.empty() || text.size() < search.text.size()) return kNoMatch;
    const char32_t first = search.match_case ? search.text[0] : folded(search.text[0]);
    const char32_t other = search.match_case ? first : raised(first);
    const char32_t* const begin = text.data();
    const char32_t* const end = begin + (text.size() - search.text.size() + 1);
    for (const char32_t* place = begin + std::min(from, text.size()); place < end; ++place) {
        if (*place != first && *place != other) continue;
        const size_t offset = static_cast<size_t>(place - begin);
        if (matches(text, offset, search)) return offset;
    }
    return kNoMatch;
}
// The last match that starts before a place in one paragraph.
size_t last_match(const std::u32string& text, size_t before, const Editor::Search& search) {
    if (search.text.empty() || text.size() < search.text.size()) return kNoMatch;
    const char32_t first = search.match_case ? search.text[0] : folded(search.text[0]);
    const char32_t other = search.match_case ? first : raised(first);
    for (size_t offset = std::min(before, text.size() - search.text.size() + 1); offset-- > 0;)
        if ((text[offset] == first || text[offset] == other) && matches(text, offset, search)) return offset;
    return kNoMatch;
}
}

// Capture the affected range, trimming unchanged paragraphs before retaining a step.
bool Editor::extends_last_typing() const {
    if (group_ != "typing" || has_selection() || history_.empty() || history_position_ != history_.size()) return false;
    const Step& last = history_.back();
    return last.separate.empty() && last.after.size() == 1 && last.first == cursor_.paragraph &&
        last.cursor_after == cursor_ && last.state_after == state_;
}
void Editor::extend_typing(const std::function<void()>& operation) {
    const uint32_t version_before = document_.version();
    changing_ = true;
    try { operation(); } catch (...) { changing_ = false; throw; }
    changing_ = false;
    if (document_.version() == version_before) { break_group(); modified_ = state_ != saved_state_; return; }
    Step& last = history_.back();
    history_bytes_ -= last.bytes;
    last.bytes -= paragraph_bytes(last.after.front());
    document_.store_paragraph(last.first, last.after.front());
    last.bytes += paragraph_bytes(last.after.front());
    history_bytes_ += last.bytes;
    last.cursor_after = cursor_; last.selection_after = selection_start_;
    last.state_after = state_ = next_state_++;
    history_limit(history_limit_);
    modified_ = state_ != saved_state_;
}
void Editor::change(const std::string& kind, const std::function<void()>& operation, std::pair<size_t, size_t> others) {
    if (kind == "typing" && extends_last_typing()) { extend_typing(operation); return; }
    Step step;
    if (kind == "apply character style" && !has_selection())
        step.pending_style = std::make_shared<Step::PendingStyle>(Step::PendingStyle{pending_format_, {}});
    if (kind == "attach style sheet" || kind == "style sheet edit")
        step.attachment_before = std::make_shared<Attachment>(Attachment{word_info_.style_sheet_name, style_warning_, document_.display_sheet(), style_session_});
    const size_t original_size = document_.size();
    size_t first = cursor_.paragraph, last = cursor_.paragraph;
    if (has_selection()) {
        first = std::min(first, selection_start_->paragraph);
        last = std::max(last, selection_start_->paragraph);
    }
    first = std::min(first, others.first);
    last = std::max(last, others.second);
    // Joins can consume the adjacent paragraph; include it before mutating.
    if (kind == "backspace" && first > 0 && (has_selection() || cursor_.offset == 0)) --first;
    // Deleting a page or section break takes its paragraph's end with it.
    const auto& cursor_text = document_[cursor_.paragraph];
    const bool deletes_end = cursor_.offset >= cursor_text.size() ||
        (cursor_.offset + 1 == cursor_text.size() && is_break(cursor_text[cursor_.offset]));
    if (kind == "delete" && last + 1 < original_size && (has_selection() || deletes_end)) ++last;
    if (kind == "replace all") { first = 0; last = original_size - 1; }
    // Dividing a section also changes the break that ends it, however far on that is.
    const bool divides = kind == "apply section style" || kind == "section break" || kind == "margins" || kind == "section format" || kind == "page numbers" || kind == "list" ||
        kind == "header footer";
    // Pasted breaks can give the document its first sections.
    const bool sections = divides || kind == "paste";
    if (divides)
        if (const auto ending = document_.section_break_from(has_selection() ? std::max(*selection_start_, cursor_) : cursor_))
            last = std::max(last, ending->paragraph);
    // A footnote's text goes after everything else in the document.
    if (kind == "footnote" || kind == "annotation") last = original_size - 1;
    // References can remove distant note paragraphs; capture them before trimming the step.
    bool whole = kind == "paste";
    // Typing at the cursor removes nothing, and one deleted character removes at
    // most its own reference; copying a long document for those would be felt.
    const bool inserts = kind == "bookmark" ||
        (!has_selection() && (kind == "typing" || kind == "enter" || kind == "footnote" || kind == "annotation"));
    const bool deletes_one = !has_selection() && (kind == "backspace" || kind == "delete");
    const Position deleted = kind == "backspace" && cursor_.offset ? Position{cursor_.paragraph, cursor_.offset - 1} : cursor_;
    for (size_t paragraph = first; !inserts && paragraph <= last; ++paragraph)
        for (const auto& anchor : document_.anchors(paragraph))
            whole = whole || (anchor.kind == Anchor::NoteReference &&
                              (!deletes_one || Position{paragraph, anchor.offset} == deleted));
    if (whole) { first = 0; last = original_size - 1; }
    step.first = first;
    for (size_t paragraph = first; paragraph <= last; ++paragraph)
        step.before.push_back(document_.stored_paragraph(paragraph));
    step.cursor_before = cursor_;
    step.selection_before = selection_start_;
    step.state_before = state_;
    const auto section_before = sections ? last_section() : Step::LastSection{};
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
            if (document_.anchors(paragraph).empty()) continue; // Rebuilding the rest would be felt in a long text.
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
        if (whole) document_.restore(0, document_.size(), step.before);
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
            const auto anchors = document_.anchors(paragraph);
            for (const auto& anchor : anchors) if (anchor.kind == Anchor::NoteText) {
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
            if (document_.anchors(paragraph).empty()) continue;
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
        step.after.push_back(document_.stored_paragraph(paragraph));
    while (!step.before.empty() && !step.after.empty() && step.before.back() == step.after.back()) {
        step.before.pop_back(); step.after.pop_back();
    }
    while (!step.before.empty() && !step.after.empty() && step.before.front() == step.after.front()) {
        step.before.erase(step.before.begin()); step.after.erase(step.after.begin()); ++step.first;
    }
    if (sections && last_section() != section_before) {
        step.section_before = section_before;
        step.section_after = last_section();
    }
    if (step.pending_style) step.pending_style->after = pending_format_;
    if (step.attachment_before)
        step.attachment_after = std::make_shared<Attachment>(Attachment{word_info_.style_sheet_name, style_warning_, document_.display_sheet(), style_session_});
    if (step.before.empty() && step.after.empty() && !step.section_after && !step.attachment_after && !step.pending_style) { break_group(); modified_ = state_ != saved_state_; return; }
    while (history_.size() > history_position_) {
        history_bytes_ -= history_.back().bytes;
        history_.pop_back();
    }
    step.cursor_after = cursor_; step.selection_after = selection_start_;
    // A sheet-only or insertion-only change has history but does not dirty document bytes.
    const bool sheet_only = step.attachment_before && step.attachment_after &&
        step.attachment_before->name==step.attachment_after->name && step.before.empty() && step.after.empty();
    step.state_after = sheet_only || step.pending_style ? state_ : (state_ = next_state_++);
    if (!history_.empty() && group_ == kind && step.first == history_.back().first &&
        // The same state and range mean the same text, without comparing every character.
        step.state_before == history_.back().state_after && step.before.size() == history_.back().after.size() &&
        step.cursor_before == history_.back().cursor_after &&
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
    history_bytes_ -= retained.bytes; // Nothing yet for a new step.
    retained.bytes = sizeof(Step);
    if (retained.attachment_before && retained.attachment_before->sheet)
        retained.bytes+=sheet_history_bytes(*retained.attachment_before->sheet)+retained.attachment_before->name.size();
    if (retained.attachment_after && retained.attachment_after->sheet)
        retained.bytes+=sheet_history_bytes(*retained.attachment_after->sheet)+retained.attachment_after->name.size();
    for (const auto& paragraph : retained.before) retained.bytes += paragraph_bytes(paragraph);
    for (const auto& paragraph : retained.after) retained.bytes += paragraph_bytes(paragraph);
    for (const auto& paragraph : retained.separate)
        retained.bytes += sizeof(ParagraphChange) + paragraph_bytes(paragraph.before) + paragraph_bytes(paragraph.after);
    history_bytes_ += retained.bytes;
    group_ = kind;
    history_position_ = history_.size();
    history_limit(history_limit_);
    modified_ = state_ != saved_state_;
}

// Drop the oldest complete steps until the byte budget is satisfied, but keep the newest.
void Editor::history_limit(size_t bytes) {
    history_limit_ = bytes;
    if (history_bytes_ <= bytes) return;
    // Forget an eighth more than needed: moving all later steps up is slow, so it mustn't happen on every key.
    const size_t wanted = bytes - bytes / 8;
    size_t forgotten = 0;
    while (history_bytes_ > wanted && forgotten + 1 < history_.size()) history_bytes_ -= history_[forgotten++].bytes;
    history_.erase(history_.begin(), history_.begin() + static_cast<std::ptrdiff_t>(forgotten));
    history_position_ -= std::min(history_position_, forgotten);
}

// Restore the selection as well as the document so replacement can be undone naturally.
void Editor::undo() {
    break_group();
    if (!can_undo()) return;
    const Step& step = history_[--history_position_];
    if (step.separate.empty()) document_.restore(step.first, step.after.size(), step.before);
    else for (const auto& paragraph : step.separate)
        document_.restore(paragraph.paragraph, 1, {paragraph.before});
    if (step.attachment_before) restore_attachment(*step.attachment_before);
    if (step.section_before) { set_last_section(*step.section_before); layout_.invalidate(); }
    cursor_ = step.cursor_before; selection_start_ = step.selection_before; state_ = step.state_before;
    pending_format_.reset();
    if (step.pending_style) { pending_format_ = step.pending_style->before; refresh_pending_style(); }
    modified_ = state_ != saved_state_; relayout(); moved();
}

// Replay retained bytes without running the original command again.
void Editor::redo() {
    break_group();
    if (!can_redo()) return;
    const Step& step = history_[history_position_++];
    if (step.separate.empty()) document_.restore(step.first, step.before.size(), step.after);
    else for (const auto& paragraph : step.separate)
        document_.restore(paragraph.paragraph, 1, {paragraph.after});
    if (step.attachment_after) restore_attachment(*step.attachment_after);
    if (step.section_after) { set_last_section(*step.section_after); layout_.invalidate(); }
    cursor_ = step.cursor_after; selection_start_ = step.selection_after; state_ = step.state_after;
    pending_format_.reset();
    if (step.pending_style) { pending_format_ = step.pending_style->after; refresh_pending_style(); }
    modified_ = state_ != saved_state_; relayout(); moved();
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
        if (end - start < data.text.size()) {
            data.text = data.text.substr(start, end - start);
            data.char_formats = {data.char_formats.begin() + static_cast<std::ptrdiff_t>(start),
                                 data.char_formats.begin() + static_cast<std::ptrdiff_t>(end)};
        }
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
        // Plain text needs no formatting stored with it, which saves most of the memory it would take.
        if (std::all_of(data.char_formats.begin(), data.char_formats.end(), [](const FormatBytes& format) { return format.empty(); }))
            data.char_formats = {};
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
        // Bookmarks come along if both their ends do and the name is still free.
        std::vector<std::string> starts, ends;
        const auto collect = [&](const std::vector<ParagraphData>& paragraphs) {
            for (const auto& data : paragraphs)
                for (const auto& anchor : data.anchors) {
                    if (anchor.kind == Anchor::BookmarkStart) starts.push_back(anchor.name);
                    if (anchor.kind == Anchor::BookmarkEnd) ends.push_back(anchor.name);
                }
        };
        collect(clipboard_);
        for (const auto& note : clipboard_notes_) collect(note);
        for (const auto& name : starts)
            if (std::find(ends.begin(), ends.end(), name) != ends.end() &&
                std::find(existing.begin(), existing.end(), name) == existing.end()) complete.push_back(name);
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
        // With the first section break the text behind it becomes a section too, looking as it did.
        if (!clipboard_sections_.empty() && !document_.has_section_table && !document_.has_final_section) {
            document_.final_section = plain_section();
            document_.has_section_table = document_.has_final_section = true;
        }
        const auto stays_behind = [&](const Anchor& anchor) {
            if (anchor.kind == Anchor::NoteReference) return !body;
            return (anchor.kind == Anchor::BookmarkStart || anchor.kind == Anchor::BookmarkEnd) &&
                std::find(complete.begin(), complete.end(), anchor.name) == complete.end();
        };
        for (size_t part = 0; part < clipboard_.size(); ++part) {
            // The text behind the cursor becomes a paragraph of its own, which the last part joins.
            if (part == 1) cursor_ = document_.split(cursor_);
            auto data = clipboard_[part];
            const bool plain = data.char_formats.empty();
            std::erase_if(data.anchors, stays_behind);
            for (auto& character : data.text) if (is_section_break(character))
                character = document_.import_section(clipboard_sections_[character - kFirstSectionBreak]);
            if (part && part + 1 < clipboard_.size()) {
                // A whole paragraph between those two goes in as it is.
                document_.splice(cursor_.paragraph, 0, {data});
                ++cursor_.paragraph;
                continue;
            }
            const Position begin = cursor_;
            // Runs of equal formatting go in at once; one character at a time is slow in a long text.
            for (size_t start = 0, end = 0; start < data.text.size(); start = end) {
                while (end < data.text.size() && (plain || data.char_formats[end] == data.char_formats[start])) ++end;
                cursor_ = document_.insert_formatted(cursor_, std::u32string_view(data.text).substr(start, end - start),
                                                     plain ? FormatBytes{} : data.char_formats[start]);
            }
            auto destination = document_.paragraph_data(begin.paragraph);
            for (auto anchor : data.anchors) {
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
    Position start = cursor_;
    if (search.up && has_selection()) start = std::min(cursor_, *selection_start_);
    // Go from the cursor to the end of the document, then on from the other end, back to where it
    // began. That paragraph comes round twice: first from the cursor on, last as a whole.
    const size_t paragraphs = document_.size();
    size_t paragraph = start.paragraph, offset = kNoMatch;
    for (size_t visited = 0; visited <= paragraphs; ++visited) {
        const auto& text = document_[paragraph];
        offset = search.up ? last_match(text, visited ? text.size() : start.offset, search)
                           : first_match(text, visited ? 0 : start.offset, search);
        if (offset != kNoMatch) break;
        const size_t edge = search.up ? 0 : paragraphs - 1;
        if (paragraph == edge) {
            wrapped = true;
            paragraph = paragraphs - 1 - edge;
        } else paragraph = search.up ? paragraph - 1 : paragraph + 1;
    }
    if (offset == kNoMatch) { wrapped = false; return false; }
    selection_start_ = {paragraph, offset}; cursor_ = {paragraph, offset + search.text.size()};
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
        for (size_t offset = 0; (offset = first_match(document_[paragraph], offset, search)) != kNoMatch;
             offset += search.text.size())
            found.push_back({paragraph, offset});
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
