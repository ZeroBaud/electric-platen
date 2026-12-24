// The commands of the Insert menu.
#include <algorithm>
#include <stdexcept>
#include <vector>

#include "core/editor.hpp"

namespace ep {

bool Editor::in_note(size_t place) const {
    for (size_t paragraph = 0; paragraph <= place; ++paragraph)
        for (const auto& anchor : document_.anchors(paragraph))
            if (anchor.kind == Anchor::NoteText) return true;
    return false;
}

SectionProperties Editor::plain_section() const {
    // Without sections of its own a document has the page we show: 1 inch margins.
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
    });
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

void Editor::insert_note() {
    // A selection stays: the number belongs behind the words it explains.
    const Position place = selection() ? selection()->second : cursor_;
    if (in_note(place.paragraph)) return;
    break_group();
    cursor_ = place;
    selection_start_.reset();
    change("footnote", [&] {
        const FormatBytes around = without_field_mark(current_format());
        const FormatBytes number_format = with_field_mark(character_change(around, CharacterField::Baseline, 6));
        const size_t number = notes_before(cursor_);
        const size_t note_count = notes_before({document_.size() - 1, document_.end().offset + 1});
        const Position new_note = note_place(Anchor::NoteText, number);

        const Position reference = cursor_;
        document_.insert_formatted(reference, std::u32string(1, kNoteNumber), number_format);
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
        note.text = {kNoteNumber, U' '};
        note.char_formats = {with_field_mark(character_change(plain, CharacterField::Baseline, 6)), plain};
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
        ++reference.offset;
        place_cursor(reference);
        return true;
    }
    for (const auto& anchor : document_.anchors(cursor_.paragraph)) {
        if (anchor.kind != Anchor::NoteReference) continue;
        // The number counts as reached from both of its sides.
        if (cursor_.offset != anchor.offset && cursor_.offset != anchor.offset + 1) continue;
        Position text = note_place(Anchor::NoteText, notes_before({cursor_.paragraph, anchor.offset}));
        const auto& note = document_[text.paragraph];
        text.offset = std::min<size_t>(note.size(), note.size() > 1 && note[0] == kNoteNumber && note[1] == U' ' ? 2 : 1);
        place_cursor(text);
        return true;
    }
    return false;
}

}  // namespace ep
