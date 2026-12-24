// Marking words for the index and table of contents, and putting the finished lists in the document.
#include <algorithm>
#include <stdexcept>

#include "core/editor.hpp"
#include "core/formatting.hpp"
#include "core/utf8.hpp"

namespace ep {
namespace {
FormatBytes hidden(const Document& document, Position place) {
    const auto& around = place.offset < document[place.paragraph].size() ? document.char_format(place.paragraph, place.offset)
                                                                          : document.mark_format(place.paragraph);
    return character_change(without_field_mark(around), CharacterField::Hidden, 1);
}

// The first mark for the table of contents in a paragraph.
std::optional<MarkedEntry> heading_in(const Document& document, size_t paragraph) {
    const auto& text = document[paragraph];
    for (size_t offset = text.find(U'.'); offset != text.npos; offset = text.find(U'.', offset + 1))
        if (const auto entry = entry_at(document, {paragraph, offset}, ListKind::Contents)) return entry;
    return {};
}

bool is_hidden(const Document& document, size_t paragraph, size_t offset) {
    return character_value(document.char_format(paragraph, offset), CharacterField::Hidden) != 0;
}
} // namespace

std::u32string Editor::words_at_cursor() const {
    const auto range = selection();
    const Position place = range ? range->first : cursor_;
    const auto& text = document_[place.paragraph];
    size_t first = place.offset, last = range && range->second.paragraph == place.paragraph ? range->second.offset : text.size();
    if (!range) {
        const auto in_word = [&](size_t offset) {
            const char32_t letter = text[offset];
            return letter >= 0xC0 || (letter >= U'0' && letter <= U'9') || (letter >= U'a' && letter <= U'z') ||
                   (letter >= U'A' && letter <= U'Z') || letter == U'-' || letter == U'\'';
        };
        while (first && in_word(first - 1)) --first;
        last = place.offset;
        while (last < text.size() && in_word(last)) ++last;
    }
    std::u32string words;
    constexpr size_t longest = 60; // More than fits on a line of an index is a mistake in selecting.
    for (size_t offset = first; offset < last && words.size() < longest; ++offset)
        if (text[offset] >= U' ' && !is_break(text[offset]) && !is_hidden(document_, place.paragraph, offset)) words += text[offset];
    const size_t begin = words.find_first_not_of(U' ');
    return begin == words.npos ? U"" : words.substr(begin, words.find_last_not_of(U' ') - begin + 1);
}

void Editor::mark_index_entry(const std::u32string& words, const std::u32string& under) {
    Position place = selection() ? selection()->first : cursor_;
    if (in_note(place.paragraph)) throw std::invalid_argument("Mark the words in the text, not in a footnote.");
    const std::u32string mark = U".i." + (under.empty() ? U"" : words_in_mark(under) + U":") + words_in_mark(words) + U";";
    // Inside a heading's own mark Word would take the ; for the end of the heading.
    if (const auto heading = heading_in(document_, place.paragraph); heading && heading->place < place && place < heading->end)
        place = heading->place;
    break_group();
    change("index entry", [&] {
        document_.insert_formatted(place, mark, hidden(document_, place));
        // The cursor and selection stay with their words.
        const auto shift = [&](Position& position) {
            if (position.paragraph == place.paragraph && position.offset >= place.offset) position.offset += mark.size();
        };
        shift(cursor_);
        if (selection_start_) shift(*selection_start_);
        relayout();
        moved();
    });
}

size_t Editor::heading_level() const {
    const auto entry = heading_in(document_, selection() ? selection()->first.paragraph : cursor_.paragraph);
    return entry ? entry->level + 1 : 0;
}

void Editor::set_heading_level(size_t level) {
    if (level > kDeepestEntry) throw std::invalid_argument("A heading can be at most nine levels deep.");
    const auto range = selection().value_or(std::pair{cursor_, cursor_});
    if (in_note(range.second.paragraph)) throw std::invalid_argument("A footnote can't be a heading.");
    size_t last = range.second.paragraph;
    if (last > range.first.paragraph && !range.second.offset) --last; // Only its beginning was reached.
    // The whole result is worked out first, so that a heading that can't be marked changes nothing.
    std::vector<ParagraphData> results;
    for (size_t paragraph = range.first.paragraph; paragraph <= last; ++paragraph) {
        Document one(std::vector<ParagraphData>{document_.paragraph_data(paragraph)});
        const auto keep = [&](size_t offset) { return hidden(one, {0, offset}); };
        while (const auto old = heading_in(one, 0)) {
            // Words that people see stay, and so do index entries among them.
            std::vector<size_t> marks;
            for (size_t offset = old->place.offset; offset < old->end.offset; ++offset) {
                if (offset > old->place.offset)
                    if (const auto inside = entry_at(one, {0, offset}, ListKind::Index)) { offset = inside->end.offset - 1; continue; }
                if (is_hidden(one, 0, offset)) marks.push_back(offset);
            }
            for (size_t mark = marks.size(); mark-- > 0;) one.erase_at({0, marks[mark]});
        }
        size_t begin = 0;
        while (const auto entry = begin < one[0].size() ? entry_at(one, {0, begin}, ListKind::Index) : std::nullopt) begin = entry->end.offset;
        std::u32string shown;
        for (size_t offset = begin; offset < one[0].size() && !is_break(one[0][offset]); ++offset)
            if (!is_hidden(one, 0, offset) && one[0][offset] >= U' ') shown += one[0][offset];
        if (level && shown.find_first_not_of(U' ') != shown.npos) {
            const bool quoted = words_in_mark(shown) != shown;
            if (quoted) {
                size_t end = begin;
                while (end < one[0].size() && !is_break(one[0][end])) ++end;
                one.insert_formatted({0, end}, U"\"", keep(end));
            }
            one.insert_formatted({0, begin}, U".c." + std::u32string(level - 1, U':') + (quoted ? U"\"" : U""), keep(begin));
        }
        results.push_back(one.paragraph_data(0));
    }
    break_group();
    change("heading", [&] {
        const size_t old_size = document_[cursor_.paragraph].size();
        const bool whole_words = !has_selection();
        document_.splice(range.first.paragraph, results.size(), results);
        // Without a selection the cursor stays at its letter; a selection would mean nothing sensible any more.
        if (whole_words && document_[cursor_.paragraph].size() > old_size) cursor_.offset += document_[cursor_.paragraph].size() - old_size;
        selection_start_.reset();
        cursor_ = document_.clamp(cursor_);
        relayout();
        moved();
    }, {range.first.paragraph, last});
}

bool Editor::make_list(ListKind kind, const ListLook& look) {
    if (marked_entries(document_, kind).empty()) return false;
    const auto old = list_place(document_, kind);
    break_group();
    selection_start_.reset();
    size_t notes = 0; // The first paragraph of the footnotes, which stay behind everything.
    while (notes < document_.size() && std::none_of(document_.anchors(notes).begin(), document_.anchors(notes).end(),
               [](const Anchor& anchor) { return anchor.kind == Anchor::NoteText; })) ++notes;
    const bool at_end = !old && (look.at_end || cursor_.paragraph >= notes);
    if (old) cursor_ = {old->first, 0};
    else if (at_end) cursor_ = {notes - 1, document_[notes - 1].size()};
    else {
        // Behind nothing but marks people see the cursor as standing before the paragraph.
        size_t offset = cursor_.offset;
        while (offset && is_hidden(document_, cursor_.paragraph, offset - 1)) --offset;
        if (!offset) cursor_.offset = 0;
    }
    change("list", [&] {
        size_t first = cursor_.paragraph, count = old ? old->last - old->first + 1 : 0;
        if (at_end) {
            divide_section(BreakKind::NextPage);
            first = cursor_.paragraph;
        } else if (!old && cursor_.offset) {
            enter();
            first = cursor_.paragraph;
        }
        const auto ending = document_.section_break_from({first, 0});
        const SectionProperties section = section_at(ending);
        // The list itself can move the pages it names, so it is made again until nothing changes.
        // Printed pages are only known to the page layout, whatever view is on the screen.
        const int view = page_.layout_width;
        if (!page_.layout_width) page_.layout_width = static_cast<int>(page_.columns);
        std::vector<ParagraphData> lines;
        constexpr int most_rounds = 5;
        for (int round = 0; round < most_rounds; ++round) {
            relayout();
            auto next = list_paragraphs(marked_entries(document_, kind), kind, look, section.column_width, [&](const MarkedEntry& entry) {
                const auto line = page_view_.locate(layout_.line_of(entry.place), document_, layout_);
                const auto& page = page_view_.at_row(line.row, document_, layout_);
                return from_utf8(page_number_text(page.number, page.numbering.style));
            });
            if (round && next == lines) break;
            document_.splice(first, count, next);
            count = next.size();
            lines = std::move(next);
        }
        page_.layout_width = view;
        cursor_ = {first + 1, 0};
        relayout();
        moved();
    }, old ? std::pair{old->first, old->last} : std::pair{cursor_.paragraph, cursor_.paragraph});
    return true;
}
} // namespace ep
