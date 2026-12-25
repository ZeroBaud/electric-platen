// The commands of the Insert menu.
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>

#include "core/editor.hpp"
#include "core/formatting.hpp"
#include "core/picture_file.hpp"
#include "core/utf8.hpp"

namespace ep {

bool Editor::in_note(size_t place) const {
    for (size_t paragraph = 0; paragraph <= place; ++paragraph)
        for (const auto& anchor : document_.anchors(paragraph))
            if (anchor.kind == Anchor::NoteText) return true;
    return false;
}

SectionProperties Editor::plain_section() const {
    // Without sections of its own a document has the page we show: 1 inch margins, or Word's for its files.
    if (!page_.columns) return {};
    constexpr int inch = 1440, twips_per_column = 144, twips_per_line = 240;
    SectionProperties properties;
    properties.left_margin = inch;
    properties.column_width = static_cast<uint16_t>(page_.columns * twips_per_column);
    properties.text_height = static_cast<uint16_t>(page_.body_lines() * twips_per_line);
    return properties;
}

void Editor::insert_break(BreakKind kind) {
    if (kind == BreakKind::Page) { page_break(); return; }
    break_group();
    if (kind == BreakKind::Column) {
        change("column break", [&] { type(kColumnBreak); });
        return;
    }
    change("section break", [&] {
        erase_selection();
        divide_section(kind);
    });
}

void Editor::divide_section(BreakKind kind) {
    // The cursor's section ends at the next section break, or with the document.
    const auto ending = document_.section_break_from(cursor_);
    if (!document_.has_section_table && !document_.has_final_section) document_.final_section = plain_section();
    // Both halves keep the section's look. Only the second one starts in the way chosen,
    // and its page numbers go on from the first.
    const SectionProperties first = ending ? document_.section_format(document_[ending->paragraph][ending->offset])
                                           : document_.final_section;
    SectionProperties second = first;
    second.break_kind = static_cast<unsigned>(kind);
    second.first_page_number = SectionProperties().first_page_number;
    if (ending) document_.replace_section_break(*ending, second);
    else {
        document_.final_section = second;
        document_.has_section_table = document_.has_final_section = true;
    }
    type(document_.import_section(first));
    enter();
}

std::string Editor::insert_file(const std::string& path) {
    const Position place = selection() ? selection()->first : cursor_;
    if (in_note(place.paragraph)) throw std::runtime_error("A file can't go inside a footnote. Move the cursor to the text first.");
    Editor source;
    source.load(path);
    if (source.word_save_blocked())
        throw std::runtime_error("This file has parts we can't keep, so it was not inserted:\n" + source.word_info_.not_understood.front());
    source.select_all();
    source.copy();
    if (source.clipboard_.empty()) return "The file is empty.";
    const std::string sheet = source.style_notice().empty() ? "" : source.word_info_.style_sheet_name;
    source.document_ = Document(); // Two long documents at once don't fit in 4 MB.
    source.relayout();
    // Every paragraph of the file stays one, so the text behind it keeps its own look.
    ParagraphData rest;
    rest.para_format = document_.para_format(selection() ? selection()->second.paragraph : cursor_.paragraph);
    if (source.clipboard_.size() > 1 && source.clipboard_.back().text.empty()) source.clipboard_.pop_back();
    source.clipboard_.push_back(rest);
    // Pasting does the rest: notes, bookmarks and sections. The user's own clipboard comes back after.
    const auto exchange = [&] {
        clipboard_.swap(source.clipboard_);
        clipboard_sections_.swap(source.clipboard_sections_);
        clipboard_notes_.swap(source.clipboard_notes_);
    };
    exchange();
    try { paste(); } catch (...) { exchange(); throw; }
    exchange();
    if (!sheet.empty() && sheet != word_info_.style_sheet_name)
        return "The file uses styles from " + sheet + ". Here they follow this document's styles.";
    return {};
}

void Editor::insert_picture(const std::string& name, const std::string& kind, int width, int height) {
    const Position place = selection() ? selection()->first : cursor_;
    if (in_note(place.paragraph)) throw std::invalid_argument("A picture can't go inside a footnote. Move the cursor to the text first.");
    if (name.empty() || name.find(';') != std::string::npos || std::any_of(name.begin(), name.end(), [](unsigned char letter) { return letter < ' '; }))
        throw std::invalid_argument("Word can't link to a file with a ; in its name. Rename the file first.");
    if (std::find(picture_kinds().begin(), picture_kinds().end(), kind) == picture_kinds().end())
        throw std::invalid_argument("Choose what kind of picture this is.");
    if (width <= 0 || height <= 0) throw std::invalid_argument("The picture needs a width and a height.");
    // Word writes inches with up to three decimals, such as 4.188".
    const auto inches = [](int twips) {
        const int thousandths = std::max(1, (twips * 1000 + 720) / 1440);
        std::string text = std::to_string(thousandths / 1000), fraction = std::to_string(1000 + thousandths % 1000).substr(1);
        while (!fraction.empty() && fraction.back() == '0') fraction.pop_back();
        return text + (fraction.empty() ? "" : "." + fraction) + "\"";
    };
    const std::u32string introducer = U".G.";
    ParagraphData picture;
    picture.text = introducer + from_utf8(name + ";" + inches(width) + ";" + inches(height) + ";" + kind);
    picture.char_formats.assign(picture.text.size(), FormatBytes());
    // Word hides only the introducer. That tells a link from text that happens to look like one.
    for (size_t offset = 0; offset < introducer.size(); ++offset)
        picture.char_formats[offset] = character_change(FormatBytes(), CharacterField::Hidden, 1);
    constexpr int centered = 1;
    picture.para_format = paragraph_change(FormatBytes(), ParagraphField::Alignment, centered);
    break_group();
    change("picture", [&] {
        erase_selection();
        // A picture has a paragraph of its own; text around the cursor goes before and after it.
        if (cursor_.offset) enter();
        enter();
        document_.splice(cursor_.paragraph - 1, 1, {picture});
        relayout();
        moved();
    });
}

size_t Editor::notes_before(Position position) const {
    size_t count = 0;
    for (size_t paragraph = 0; paragraph <= position.paragraph; ++paragraph)
        for (const auto& anchor : document_.anchors(paragraph))
            count += anchor.kind == Anchor::NoteReference && Position{paragraph, anchor.offset} < position;
    return count;
}

Position Editor::note_place(Anchor::Kind kind, size_t number) const {
    for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph) {
        // Several numbers can stand in one paragraph, and are not kept in order.
        std::vector<size_t> offsets;
        for (const auto& anchor : document_.anchors(paragraph))
            if (anchor.kind == kind) offsets.push_back(anchor.offset);
        if (number >= offsets.size()) { number -= offsets.size(); continue; }
        std::sort(offsets.begin(), offsets.end());
        return {paragraph, offsets[number]};
    }
    return document_.end();
}

void Editor::insert_note() { insert_numbered_note(kNoteNumber, U"", U" "); }

void Editor::insert_annotation(std::u32string_view mark, bool with_date, bool with_time) {
    if (mark.size() > kLongestAnnotationMark) throw std::invalid_argument("The mark is too long.");
    const auto now = std::time(nullptr);
    const std::tm clock = *std::localtime(&now);
    // Word 5.5 writes the same, but shows the year 2026 as 126.
    std::string stamp;
    if (with_date) stamp = std::to_string(clock.tm_mon + 1) + "/" + std::to_string(clock.tm_mday) + "/" + std::to_string(clock.tm_year + 1900);
    if (with_time) {
        const int hour = clock.tm_hour % 12 ? clock.tm_hour % 12 : 12;
        stamp += (with_date ? ", " : "") + std::to_string(hour) + (clock.tm_min < 10 ? ":0" : ":") +
                 std::to_string(clock.tm_min) + (clock.tm_hour < 12 ? " AM" : " PM");
    }
    if (!stamp.empty()) stamp = (mark.empty() ? " " : ", ") + stamp;
    insert_numbered_note(kAnnotationNumber, mark, from_utf8(stamp + " "));
}

size_t Editor::behind_mark(size_t paragraph, size_t number_offset) const {
    const auto& text = document_[paragraph];
    size_t end = number_offset + 1;
    if (number_offset >= text.size() || text[number_offset] != kAnnotationNumber) return end;
    // Word gives number and mark one named style, "annotation reference"; we raise them both.
    constexpr int word_style = 0x35;
    const auto belongs = [&](size_t offset) {
        const auto& format = document_.char_format(paragraph, offset);
        return format_byte(format, 0) == word_style || character_value(format, CharacterField::Baseline) > 0;
    };
    while (end < text.size() && end <= number_offset + kLongestAnnotationMark && !is_note_number(text[end]) && belongs(end)) ++end;
    return end;
}

bool Editor::in_annotation() const {
    if (!in_note()) return false;
    // A note can have several paragraphs; its number begins the first.
    for (size_t paragraph = cursor_.paragraph;; --paragraph) {
        for (const auto& anchor : document_.anchors(paragraph))
            if (anchor.kind == Anchor::NoteText)
                return anchor.offset < document_[paragraph].size() && document_[paragraph][anchor.offset] == kAnnotationNumber;
        if (!paragraph) return false;
    }
}

void Editor::insert_numbered_note(char32_t number_character, std::u32string_view mark, std::u32string_view opening) {
    // A selection stays: the number belongs behind the words it explains.
    const Position place = selection() ? selection()->second : cursor_;
    if (in_note(place.paragraph)) return;
    break_group();
    cursor_ = place;
    selection_start_.reset();
    change(number_character == kNoteNumber ? "footnote" : "annotation", [&] {
        const FormatBytes around = without_field_mark(current_format());
        const FormatBytes number_format = with_field_mark(character_change(around, CharacterField::Baseline, 6));
        const size_t number = notes_before(cursor_);
        const size_t note_count = notes_before({document_.size() - 1, document_.end().offset + 1});
        const Position new_note = note_place(Anchor::NoteText, number);

        const Position reference = cursor_;
        const FormatBytes mark_format = without_field_mark(number_format);
        if (!mark.empty()) document_.insert_formatted(reference, std::u32string(mark), mark_format);
        document_.insert_formatted(reference, std::u32string(1, number_character), number_format);
        auto body = document_.paragraph_data(reference.paragraph);
        Anchor anchor;
        anchor.kind = Anchor::NoteReference;
        anchor.offset = reference.offset;
        body.anchors.push_back(anchor);
        document_.splice(reference.paragraph, 1, {body});

        // The note has the text's font and size, but not its bold or underline.
        FormatBytes plain;
        for (const auto field : {CharacterField::Font, CharacterField::Size})
            plain = character_change(plain, field, character_value(around, field));
        ParagraphData note;
        const FormatBytes raised = character_change(plain, CharacterField::Baseline, 6);
        note.text = number_character + std::u32string(mark) + std::u32string(opening);
        note.char_formats.assign(note.text.size(), plain);
        std::fill_n(note.char_formats.begin(), mark.size() + 1, raised);
        note.char_formats.front() = with_field_mark(raised);
        note.mark_format = plain;
        anchor.kind = Anchor::NoteText;
        anchor.offset = 0;
        note.anchors = {anchor};
        // Before the next note, or after everything if this is the last.
        const size_t note_paragraph = number < note_count ? new_note.paragraph : document_.size();
        document_.splice(note_paragraph, 0, {note});
        cursor_ = {note_paragraph, note.text.size()};
        pending_format_ = plain;
        relayout();
        moved();
    });
}

bool Editor::other_end_of_note() {
    if (in_note()) {
        // Notes before the cursor, less one: the note the cursor is in.
        size_t number = 0;
        for (size_t paragraph = 0; paragraph <= cursor_.paragraph; ++paragraph)
            for (const auto& anchor : document_.anchors(paragraph)) number += anchor.kind == Anchor::NoteText;
        Position reference = note_place(Anchor::NoteReference, number - 1);
        reference.offset = behind_mark(reference.paragraph, reference.offset);
        place_cursor(reference);
        return true;
    }
    for (const auto& anchor : document_.anchors(cursor_.paragraph)) {
        if (anchor.kind != Anchor::NoteReference) continue;
        // The number counts as reached from both of its sides.
        if (cursor_.offset != anchor.offset && cursor_.offset != anchor.offset + 1 &&
            cursor_.offset != behind_mark(cursor_.paragraph, anchor.offset)) continue;
        Position text = note_place(Anchor::NoteText, notes_before({cursor_.paragraph, anchor.offset}));
        const auto& note = document_[text.paragraph];
        text.offset = std::min(note.size(), behind_mark(text.paragraph, text.offset));
        if (text.offset < note.size() && note[text.offset] == U' ') ++text.offset;
        place_cursor(text);
        return true;
    }
    return false;
}

std::string bookmark_name_problem(const std::string& name) {
    const auto letter = [](char character) { return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z'); };
    if (name.empty()) return "Type a name for the bookmark.";
    if (!letter(name.front())) return "A name starts with a letter.";
    for (const char character : name)
        if (!letter(character) && !(character >= '0' && character <= '9') && character != '_')
            return "Use only letters, digits and _ in a name.";
    if (name.size() > kLongestBookmarkName) return "The name is too long.";
    return {};
}

bool same_bookmark_name(const std::string& left, const std::string& right) {
    const auto lower = [](char character) { return character >= 'A' && character <= 'Z' ? static_cast<char>(character + 32) : character; };
    return std::equal(left.begin(), left.end(), right.begin(), right.end(),
                      [&](char one, char other) { return lower(one) == lower(other); });
}

std::vector<Bookmark> Editor::bookmarks() const {
    std::vector<Bookmark> found;
    std::map<std::string, Position> ends;
    for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph)
        for (const auto& anchor : document_.anchors(paragraph)) {
            const Position place{paragraph, anchor.offset};
            if (anchor.kind == Anchor::BookmarkStart) found.push_back({anchor.name, place, place});
            if (anchor.kind == Anchor::BookmarkEnd) ends[anchor.name] = place;
        }
    for (auto& bookmark : found) {
        if (const auto end = ends.find(bookmark.name); end != ends.end()) bookmark.end = end->second;
        // Word itself wrote a document with the end first.
        if (bookmark.end < bookmark.start) std::swap(bookmark.start, bookmark.end);
    }
    std::stable_sort(found.begin(), found.end(), [](const Bookmark& left, const Bookmark& right) { return left.start < right.start; });
    return found;
}

void Editor::replace_bookmark(const std::string& name, const std::optional<Bookmark>& replacement) {
    const auto belongs = [&](const Anchor& anchor) {
        return (anchor.kind == Anchor::BookmarkStart || anchor.kind == Anchor::BookmarkEnd) && same_bookmark_name(anchor.name, name);
    };
    // Only the paragraphs that lose or gain an end change.
    std::set<size_t> paragraphs;
    for (size_t paragraph = 0; paragraph < document_.size(); ++paragraph)
        if (std::any_of(document_.anchors(paragraph).begin(), document_.anchors(paragraph).end(), belongs)) paragraphs.insert(paragraph);
    if (replacement) { paragraphs.insert(replacement->start.paragraph); paragraphs.insert(replacement->end.paragraph); }
    if (paragraphs.empty()) return;
    break_group();
    change("bookmark", [&] {
        for (const size_t paragraph : paragraphs) {
            auto anchors = document_.anchors(paragraph);
            std::erase_if(anchors, belongs);
            const auto add = [&](Anchor::Kind kind, Position place) {
                if (place.paragraph != paragraph) return;
                Anchor anchor;
                anchor.kind = kind;
                anchor.offset = place.offset;
                anchor.name = replacement->name;
                anchors.push_back(anchor);
            };
            if (replacement) {
                add(Anchor::BookmarkStart, replacement->start);
                add(Anchor::BookmarkEnd, replacement->end);
            }
            document_.set_anchors(paragraph, std::move(anchors));
        }
    }, {*paragraphs.begin(), *paragraphs.rbegin()});
    break_group();
}

bool Editor::set_bookmark(const std::string& name) {
    if (const auto problem = bookmark_name_problem(name); !problem.empty()) throw std::invalid_argument(problem);
    const auto existing = bookmarks();
    const bool moves = std::any_of(existing.begin(), existing.end(),
                                   [&](const Bookmark& bookmark) { return same_bookmark_name(bookmark.name, name); });
    const auto range = selection().value_or(std::pair{cursor_, cursor_});
    replace_bookmark(name, Bookmark{name, range.first, range.second});
    return moves;
}

void Editor::delete_bookmark(const std::string& name) { replace_bookmark(name, std::nullopt); }

bool Editor::go_to_bookmark(const std::string& name) {
    for (const auto& bookmark : bookmarks()) {
        if (!same_bookmark_name(bookmark.name, name)) continue;
        place_cursor(bookmark.start);
        if (bookmark.start < bookmark.end) place_cursor(bookmark.end, true);
        return true;
    }
    return false;
}

}  // namespace ep
