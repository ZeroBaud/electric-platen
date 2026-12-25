#include "core/document.hpp"

#include <algorithm>

#include "core/character.hpp"

namespace ep {

// Stamps come from one counter for the whole program, so two documents never share one by chance.
static uint32_t next_stamp() {
    static uint32_t last_stamp = 0;
    return ++last_stamp;
}
static uint32_t count_section_breaks(std::u32string_view text) {
    uint32_t count = 0; // A plain loop: passing the function by name would call it for every letter.
    for (const char32_t character : text) if (is_section_break(character)) ++count;
    return count;
}
void Document::touch(size_t paragraph) {
    stamps_[paragraph] = next_stamp();
    note_edit(paragraph, stamps_.size() - 1 - paragraph);
}
void Document::note_edit(size_t before, size_t after) {
    recent_edits_[next_edit_] = {version_, {before, after}};
    next_edit_ = (next_edit_ + 1) % kEditsRemembered;
    version_ = next_stamp();
}
std::optional<Document::Untouched> Document::untouched_since(uint32_t version) const {
    Untouched untouched{size(), size()};
    if (version == version_) return untouched;
    // Backwards from the last edit to the one that started from that version.
    for (size_t age = 1; age <= kEditsRemembered; ++age) {
        const Edit& edit = recent_edits_[(next_edit_ + kEditsRemembered - age) % kEditsRemembered];
        untouched.before = std::min(untouched.before, edit.untouched.before);
        untouched.after = std::min(untouched.after, edit.untouched.after);
        if (edit.from_version == version) return untouched;
    }
    return {};
}
void Document::renew_records() {
    stamps_.assign({});
    section_counts_.assign({});
    replace_records(0, 0, paragraphs_.size());
}
void Document::replace_records(size_t first, size_t removed, size_t added) {
    stamps_.replace(first, removed, added, 0);
    section_counts_.replace(first, removed, added, 0);
    for (size_t paragraph = first; paragraph < first + added; ++paragraph) {
        stamps_[paragraph] = next_stamp();
        section_counts_[paragraph] = count_section_breaks(paragraphs_[paragraph]);
    }
    note_edit(first, stamps_.size() - first - added);
}

Document::Document() : anchors_(1), paragraphs_(1), char_format_ids_(1), mark_format_ids_(1), para_format_ids_(1) {
    renew_records();
}

Document::Document(std::vector<std::u32string> paragraphs) : paragraphs_(std::move(paragraphs)) {
    if (paragraphs_.empty()) paragraphs_.push_back({});
    for (const auto& paragraph : paragraphs_) char_format_ids_.push_back(std::vector<uint32_t>(paragraph.size(), 0));
    anchors_ = GapList<std::vector<Anchor>>(paragraphs_.size());
    mark_format_ids_.assign(paragraphs_.size(), 0);
    para_format_ids_.assign(paragraphs_.size(), 0);
    renew_records();
}

Document::Document(std::vector<ParagraphData> paragraphs) {
    if (paragraphs.empty()) paragraphs.emplace_back();
    for (auto& paragraph : paragraphs) {
        std::vector<uint32_t> format_ids(paragraph.text.size(), 0);
        const size_t formatted_count = std::min(paragraph.char_formats.size(), format_ids.size());
        for (size_t char_index = 0; char_index < formatted_count; ++char_index)
            format_ids[char_index] = find_or_add(char_formats_, paragraph.char_formats[char_index]);
        char_format_ids_.push_back(std::move(format_ids));
        mark_format_ids_.push_back(find_or_add(char_formats_, paragraph.mark_format));
        para_format_ids_.push_back(find_or_add(para_formats_, paragraph.para_format));
        anchors_.push_back(std::move(paragraph.anchors));
        paragraphs_.push_back(std::move(paragraph.text));
    }
    renew_records();
}

Document::Document(std::vector<StoredParagraph> paragraphs, std::vector<FormatBytes> char_formats, std::vector<FormatBytes> para_formats)
    : char_formats_(std::move(char_formats)), para_formats_(std::move(para_formats)) {
    if (paragraphs.empty()) paragraphs.emplace_back();
    for (auto& paragraph : paragraphs) {
        char_format_ids_.push_back(std::move(paragraph.char_format_ids));
        mark_format_ids_.push_back(paragraph.mark_format_id);
        para_format_ids_.push_back(paragraph.para_format_id);
        anchors_.push_back(std::move(paragraph.anchors));
        paragraphs_.push_back(std::move(paragraph.text));
    }
    renew_records();
}

// New properties can change every section's width, so nothing laid out before still counts.
void Document::set_section_formats(std::vector<SectionProperties> formats) {
    section_formats_ = std::move(formats);
    renew_records();
}

uint32_t Document::find_or_add(std::vector<FormatBytes>& formats, const FormatBytes& format) {
    auto found = std::find(formats.begin(), formats.end(), format);
    if (found != formats.end()) return static_cast<uint32_t>(found - formats.begin());
    formats.push_back(format);
    if (style_sheet_) extend_style_formats();
    return static_cast<uint32_t>(formats.size() - 1);
}

// Resolve a marker to its imported section properties, even after editing moves it.
const SectionProperties& Document::section_format(char32_t section_break) const {
    static const SectionProperties default_format;
    const size_t index = section_break - kFirstSectionBreak;
    return index < section_formats_.size() ? section_formats_[index] : default_format;
}

// Derive the following section from the surviving breaks rather than stale file positions.
SectionStart Document::section_after(Position position) const {
    // Its number: one more than the breaks up to and including this one.
    size_t number = 1;
    for (size_t paragraph = 0; paragraph < position.paragraph; ++paragraph) number += section_counts_[paragraph];
    number += count_section_breaks(std::u32string_view(paragraphs_[position.paragraph]).substr(0, position.offset + 1));
    // Its formatting is held by the next section break. Without one it has
    // Word's default, a single column.
    bool is_empty = position.paragraph + 1 >= paragraphs_.size() ||
                    (position.paragraph + 2 == paragraphs_.size() && paragraphs_.back().empty());
    for (size_t paragraph = position.paragraph; paragraph < paragraphs_.size(); ++paragraph) {
        const auto& text = paragraphs_[paragraph];
        const size_t start = paragraph == position.paragraph ? position.offset + 1 : 0;
        if (start < text.size()) is_empty = false;
        if (!section_counts_[paragraph]) continue;
        for (size_t offset = start; offset < text.size(); ++offset) {
            if (!is_section_break(text[offset])) continue;
            const int columns = static_cast<int>(shown_section_format(text[offset]).columns);
            return {number, std::max(columns, 1), is_empty};
        }
    }
    return {number, std::max(static_cast<int>(shown_final_section().columns), 1), is_empty};
}

Position Document::clamp(Position position) const {
    position.paragraph = std::min(position.paragraph, paragraphs_.size() - 1);
    position.offset = std::min(position.offset, paragraphs_[position.paragraph].size());
    return position;
}

// Reuse section properties when pasting a break from another document.
std::optional<Position> Document::section_break_from(Position position) const {
    for (size_t paragraph = position.paragraph; paragraph < size(); ++paragraph) {
        if (!section_breaks(paragraph)) continue;
        const auto& text = paragraphs_[paragraph];
        for (size_t offset = paragraph == position.paragraph ? position.offset : 0; offset < text.size(); ++offset)
            if (is_section_break(text[offset])) return Position{paragraph, offset};
    }
    return std::nullopt;
}

void Document::replace_section_break(Position position, const SectionProperties& properties) {
    paragraphs_[position.paragraph][position.offset] = import_section(properties);
    touch(position.paragraph);
}

char32_t Document::import_section(const SectionProperties& properties) {
    const auto found = std::find(section_formats_.begin(), section_formats_.end(), properties);
    if (found != section_formats_.end()) return kFirstSectionBreak + (found - section_formats_.begin());
    section_formats_.push_back(properties);
    return kFirstSectionBreak + section_formats_.size() - 1;
}

// Export opaque properties for undo and clipboard records.
ParagraphData Document::paragraph_data(size_t paragraph) const {
    ParagraphData result;
    result.anchors = anchors_[paragraph];
    result.text = paragraphs_[paragraph];
    result.char_formats.reserve(result.text.size());
    for (size_t offset = 0; offset < result.text.size(); ++offset)
        result.char_formats.push_back(char_format(paragraph, offset));
    result.mark_format = mark_format(paragraph);
    result.para_format = para_format(paragraph);
    return result;
}

// Reuse the format pools so restoring paragraphs leaves section identities intact.
void Document::splice(size_t first, size_t count, const std::vector<ParagraphData>& replacement) {
    std::vector<StoredParagraph> stored;
    stored.reserve(replacement.size());
    for (const auto& paragraph : replacement) {
        StoredParagraph entry;
        entry.text = paragraph.text;
        entry.char_format_ids.reserve(paragraph.text.size());
        if (paragraph.char_formats.empty()) entry.char_format_ids.assign(paragraph.text.size(), 0); // All default.
        else for (size_t offset = 0; offset < paragraph.text.size(); ++offset) {
            // Neighbours nearly always share their formatting, which saves looking it up.
            const bool same = offset && paragraph.char_formats[offset] == paragraph.char_formats[offset - 1];
            entry.char_format_ids.push_back(same ? entry.char_format_ids.back() : find_or_add(char_formats_, paragraph.char_formats[offset]));
        }
        entry.mark_format_id = find_or_add(char_formats_, paragraph.mark_format);
        entry.para_format_id = find_or_add(para_formats_, paragraph.para_format);
        entry.anchors = paragraph.anchors;
        stored.push_back(std::move(entry));
    }
    restore(first, count, stored);
}

void Document::store_paragraph(size_t paragraph, StoredParagraph& copy) const {
    copy.text = paragraphs_[paragraph];
    copy.char_format_ids = char_format_ids_[paragraph];
    copy.mark_format_id = mark_format_ids_[paragraph];
    copy.para_format_id = para_format_ids_[paragraph];
    copy.anchors = anchors_[paragraph];
}

// A format-only edit invalidates just this paragraph's existing layout stamp.
void Document::set_para_format(size_t paragraph, const FormatBytes& format) {
    if (para_format(paragraph) == format) return;
    para_format_ids_[paragraph] = find_or_add(para_formats_, format);
    touch(paragraph);
}
StoredParagraph Document::stored_paragraph(size_t paragraph) const {
    return {paragraphs_[paragraph], char_format_ids_[paragraph], mark_format_ids_[paragraph],
            para_format_ids_[paragraph], anchors_[paragraph]};
}

// Undo and splice share this one replacement, so every list stays in step.
void Document::restore(size_t first, size_t count, const std::vector<StoredParagraph>& replacement) {
    anchors_.erase(first, count);
    paragraphs_.erase(first, count);
    char_format_ids_.erase(first, count);
    mark_format_ids_.erase(first, count);
    para_format_ids_.erase(first, count);
    size_t destination = first;
    for (const auto& paragraph : replacement) {
        anchors_.insert(destination, paragraph.anchors);
        paragraphs_.insert(destination, paragraph.text);
        char_format_ids_.insert(destination, paragraph.char_format_ids);
        mark_format_ids_.insert(destination, paragraph.mark_format_id);
        para_format_ids_.insert(destination, paragraph.para_format_id);
        ++destination;
    }
    replace_records(first, count, replacement.size());
}

// All places follow inserted text; a note's first paragraph alone stays fixed.
// Enter uses this same rule as a paragraph-mark insertion (assumed, not tested in Word).
static bool moves_after(const Anchor& anchor, size_t offset) {
    return anchor.kind != Anchor::NoteText && anchor.offset >= offset;
}

// Record forward ranges before deletion so empty and backwards ranges survive.
std::vector<std::string> Document::forward_bookmarks() const {
    std::vector<std::string> names;
    for (size_t paragraph = 0; paragraph < size(); ++paragraph)
        for (const auto& start : anchors_[paragraph]) {
            if (start.kind != Anchor::BookmarkStart) continue;
            for (size_t ending = paragraph; ending < size(); ++ending)
                for (const auto& end : anchors_[ending])
                    if (end.kind == Anchor::BookmarkEnd && end.name == start.name &&
                        Position{paragraph, start.offset} < Position{ending, end.offset}) names.push_back(start.name);
        }
    return names;
}

// Discard only ranges which this deletion has newly reduced to a single place.
void Document::remove_collapsed(const std::vector<std::string>& names) {
    if (names.empty()) return;
    for (auto& anchors : anchors_) {
        std::vector<std::string> collapsed;
        for (const auto& start : anchors)
            if (start.kind == Anchor::BookmarkStart && std::find(names.begin(), names.end(), start.name) != names.end())
                for (const auto& end : anchors)
                    if (end.kind == Anchor::BookmarkEnd && end.name == start.name && end.offset == start.offset)
                        collapsed.push_back(start.name);
        std::erase_if(anchors, [&](const Anchor& anchor) {
            return (anchor.kind == Anchor::BookmarkStart || anchor.kind == Anchor::BookmarkEnd) &&
                std::find(collapsed.begin(), collapsed.end(), anchor.name) != collapsed.end();
        });
    }
}

// Character references disappear with their character; other places slide back.
void Document::erase_anchors(Position position) {
    auto& anchors = anchors_[position.paragraph];
    std::erase_if(anchors, [&](const Anchor& anchor) {
        return anchor.offset == position.offset && (anchor.kind == Anchor::NoteReference ||
            anchor.kind == Anchor::SequenceMark || anchor.kind == Anchor::SequenceReference);
    });
    for (auto& anchor : anchors)
        if (anchor.kind != Anchor::NoteText && anchor.offset > position.offset) --anchor.offset;
}

Position Document::insert(Position position, std::u32string_view text) {
    position = clamp(position);
    // Take the formatting of the character before; at the start of a paragraph,
    // of the character after; in an empty paragraph, of the paragraph mark.
    auto& format_ids = char_format_ids_[position.paragraph];
    const uint32_t neighbour_id = position.offset > 0    ? format_ids[position.offset - 1]
                                : !format_ids.empty() ? format_ids[0]
                                                      : mark_format_ids_[position.paragraph];
    // Text next to a field, such as the date, is still ordinary text.
    const uint32_t format_id = find_or_add(char_formats_, without_field_mark(char_formats_[neighbour_id]));
    for (auto& anchor : anchors_[position.paragraph])
        if (moves_after(anchor, position.offset)) anchor.offset += text.size();
    paragraphs_[position.paragraph].insert(position.offset, text);
    section_counts_[position.paragraph] += count_section_breaks(text);
    touch(position.paragraph);
    format_ids.insert(format_ids.begin() + static_cast<std::ptrdiff_t>(position.offset), text.size(), format_id);
    return {position.paragraph, position.offset + text.size()};
}

void Document::set_mark_format(Position position, const FormatBytes& format) {
    mark_format_ids_[clamp(position).paragraph] = find_or_add(char_formats_, format);
    touch(clamp(position).paragraph);
}

Position Document::insert_formatted(Position position, std::u32string_view text, const FormatBytes& format) {
    position = clamp(position);
    const Position end = insert(position, text);
    // insert() copied a neighbour's formatting: replace it with the one given.
    const uint32_t format_id = find_or_add(char_formats_, format);
    const auto paragraph_ids = char_format_ids_[position.paragraph].begin();
    std::fill(paragraph_ids + static_cast<std::ptrdiff_t>(position.offset),
              paragraph_ids + static_cast<std::ptrdiff_t>(end.offset), format_id);
    touch(position.paragraph);
    return end;
}

void Document::format_range(Position first, Position last,
                            const std::function<FormatBytes(const FormatBytes&)>& change, bool resolve_styles) {
    first = clamp(first);
    last = clamp(last);
    if (last < first) std::swap(first, last);
    for (size_t paragraph = first.paragraph; paragraph <= last.paragraph; ++paragraph) {
        // Only the first and last paragraphs can be partly in the range.
        const size_t range_start = paragraph == first.paragraph ? first.offset : 0;
        const size_t range_end = paragraph == last.paragraph ? last.offset : paragraphs_[paragraph].size();
        for (size_t char_index = range_start; char_index < range_end; ++char_index) {
            uint32_t& format_id = char_format_ids_[paragraph][char_index];
            const FormatBytes changed = change(resolve_styles ? direct_char_format(paragraph, char_index) : char_formats_[format_id]);
            format_id = find_or_add(char_formats_, changed);
        }
        // The mark is in the range if the range goes on into the next paragraph.
        if (paragraph < last.paragraph) {
            const FormatBytes changed = change(resolve_styles ? direct_char_format(paragraph, paragraphs_[paragraph].size()) : char_formats_[mark_format_ids_[paragraph]]);
            mark_format_ids_[paragraph] = find_or_add(char_formats_, changed);
        }
        touch(paragraph);
    }
}

Position Document::erase_range(Position first, Position last) {
    first = clamp(first);
    last = clamp(last);
    if (last < first) std::swap(first, last);
    // DEL2 removes a spot only when text on both sides is selected. Backwards
    // bookmarks disappear only when the selection spans both ends.
    std::vector<std::string> removed_names;
    for (size_t paragraph = 0; paragraph < anchors_.size(); ++paragraph) {
        for (const auto& start : anchors_[paragraph]) {
            if (start.kind != Anchor::BookmarkStart) continue;
            const Position start_position{paragraph, start.offset};
            for (size_t end_paragraph = 0; end_paragraph < anchors_.size(); ++end_paragraph) {
                for (const auto& end : anchors_[end_paragraph]) {
                    if (end.kind != Anchor::BookmarkEnd || end.name != start.name) continue;
                    const Position end_position{end_paragraph, end.offset};
                    if ((start_position == end_position && first < start_position && start_position < last) ||
                        (end_position < start_position && first <= end_position && start_position <= last))
                        removed_names.push_back(start.name);
                }
            }
        }
    }
    for (auto& anchors : anchors_)
        std::erase_if(anchors, [&](const Anchor& anchor) {
            return (anchor.kind == Anchor::BookmarkStart || anchor.kind == Anchor::BookmarkEnd) &&
                std::find(removed_names.begin(), removed_names.end(), anchor.name) != removed_names.end();
        });
    // Backspace from the end, so paragraphs join by the same rules as typing.
    while (last != first) {
        const auto previous = erase_before(last);
        if (previous == last) {
            if (last.paragraph == 0) break;
            last = {last.paragraph - 1, paragraphs_[last.paragraph - 1].size()};
        } else last = previous;
    }
    return first;
}

Position Document::split(Position position) {
    // Both halves keep the paragraph's properties and mark, as in Word.
    position = clamp(position);
    const auto split_at = static_cast<std::ptrdiff_t>(position.offset);
    std::vector<Anchor> tail_anchors;
    std::erase_if(anchors_[position.paragraph], [&](const Anchor& anchor) {
        if (!moves_after(anchor, position.offset)) return false;
        tail_anchors.push_back(anchor);
        tail_anchors.back().offset -= position.offset;
        return true;
    });
    anchors_.insert(position.paragraph + 1, std::move(tail_anchors));
    std::u32string tail = paragraphs_[position.paragraph].substr(position.offset);
    paragraphs_[position.paragraph].erase(position.offset);
    auto& format_ids = char_format_ids_[position.paragraph];
    std::vector<uint32_t> tail_format_ids(format_ids.begin() + split_at, format_ids.end());
    format_ids.erase(format_ids.begin() + split_at, format_ids.end());
    paragraphs_.insert(position.paragraph + 1, std::move(tail));
    char_format_ids_.insert(position.paragraph + 1, std::move(tail_format_ids));
    mark_format_ids_.insert(position.paragraph + 1, mark_format_ids_[position.paragraph]);
    para_format_ids_.insert(position.paragraph + 1, para_format_ids_[position.paragraph]);
    replace_records(position.paragraph, 1, 2);
    return {position.paragraph + 1, 0};
}

void Document::join(size_t paragraph) {
    // Deleting a paragraph mark: the joined paragraph takes the formatting of
    // the mark that remains, the second one, as Word does.
    for (const auto& anchor : anchors_[paragraph + 1])
        if (anchor.kind == Anchor::NoteText) return;
    const auto forward = forward_bookmarks();
    for (auto anchor : anchors_[paragraph + 1]) {
        anchor.offset += paragraphs_[paragraph].size();
        anchors_[paragraph].push_back(std::move(anchor));
    }
    anchors_.erase(paragraph + 1);
    remove_collapsed(forward);
    paragraphs_[paragraph] += paragraphs_[paragraph + 1];
    const auto& next_format_ids = char_format_ids_[paragraph + 1];
    char_format_ids_[paragraph].insert(char_format_ids_[paragraph].end(), next_format_ids.begin(), next_format_ids.end());
    mark_format_ids_[paragraph] = mark_format_ids_[paragraph + 1];
    para_format_ids_[paragraph] = para_format_ids_[paragraph + 1];
    paragraphs_.erase(paragraph + 1);
    char_format_ids_.erase(paragraph + 1);
    mark_format_ids_.erase(paragraph + 1);
    para_format_ids_.erase(paragraph + 1);
    // Add the counts instead of counting again: a long deletion joins many times.
    section_counts_[paragraph] += section_counts_[paragraph + 1];
    section_counts_.erase(paragraph + 1);
    stamps_.erase(paragraph + 1);
    touch(paragraph);
}

Position Document::erase_before(Position position) {
    position = clamp(position);
    if (position.offset > 0) {
        const auto forward = forward_bookmarks();
        erase_anchors({position.paragraph, position.offset - 1});
        remove_collapsed(forward);
        section_counts_[position.paragraph] -= is_section_break(paragraphs_[position.paragraph][position.offset - 1]);
        paragraphs_[position.paragraph].erase(position.offset - 1, 1);
        touch(position.paragraph);
        auto& format_ids = char_format_ids_[position.paragraph];
        format_ids.erase(format_ids.begin() + static_cast<std::ptrdiff_t>(position.offset) - 1);
        return {position.paragraph, position.offset - 1};
    }
    if (position.paragraph == 0) return position;
    for (const auto& anchor : anchors_[position.paragraph])
        if (anchor.kind == Anchor::NoteText) return position;
    size_t join_offset = paragraphs_[position.paragraph - 1].size();
    join(position.paragraph - 1);
    return {position.paragraph - 1, join_offset};
}

Position Document::erase_at(Position position) {
    position = clamp(position);
    if (position.offset < paragraphs_[position.paragraph].size()) {
        const auto forward = forward_bookmarks();
        erase_anchors(position);
        remove_collapsed(forward);
        section_counts_[position.paragraph] -= is_section_break(paragraphs_[position.paragraph][position.offset]);
        paragraphs_[position.paragraph].erase(position.offset, 1);
        touch(position.paragraph);
        auto& format_ids = char_format_ids_[position.paragraph];
        format_ids.erase(format_ids.begin() + static_cast<std::ptrdiff_t>(position.offset));
    } else if (position.paragraph + 1 < paragraphs_.size()) {
        join(position.paragraph);
    }
    return position;
}

}  // namespace ep
