// Finding index and contents entries, and making the lists. The rules were read off lists that
// Word 5.5 made from test documents: see docs/reference/word-doc-format/COVERAGE.md, "Index and contents".
#include "core/entries.hpp"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <utility>

#include "core/character.hpp"
#include "core/formatting.hpp"
#include "core/worddoc.hpp"

namespace ep {
namespace {

bool hidden_at(const Document& document, size_t paragraph, size_t offset) {
    return character_value(document.char_format(paragraph, offset), CharacterField::Hidden) != 0;
}

std::u32string trimmed(const std::u32string& words) {
    const size_t first = words.find_first_not_of(U' ');
    return first == words.npos ? U"" : words.substr(first, words.find_last_not_of(U' ') - first + 1);
}

// A letter without its accent, in small letters, for sorting. Covers the letters of Western Europe.
char32_t plain_letter(char32_t letter) {
    if (letter >= U'A' && letter <= U'Z') return letter + 32;
    if (letter < 0xC0 || letter > 0xFF || letter == 0xD7 || letter == 0xF7) return letter;
    static const char plain[] = "aaaaaaaceeeeiiiidnooooo.ouuuuyts";   // from À to ß
    return static_cast<char32_t>(plain[letter == 0xFF ? 0x1D : (letter - 0xC0) % 32]);
}

char32_t small_letter(char32_t letter) {
    const bool capital = (letter >= U'A' && letter <= U'Z') || (letter >= 0xC0 && letter <= 0xDE && letter != 0xD7);
    return capital ? letter + 32 : letter;
}

char32_t capital_letter(char32_t letter) {
    const bool small = (letter >= U'a' && letter <= U'z') || (letter >= 0xE0 && letter <= 0xFE && letter != 0xF7);
    return small ? letter - 32 : letter;
}

// Apple and apple are one entry. An accent makes another one, but next to the plain word.
using SortKey = std::pair<std::u32string, std::u32string>;
SortKey sort_key(const std::u32string& words) {
    SortKey key{words, words};
    std::transform(words.begin(), words.end(), key.first.begin(), plain_letter);
    std::transform(words.begin(), words.end(), key.second.begin(), small_letter);
    return key;
}

struct IndexNode {
    std::u32string words;                 // as first written
    std::vector<std::u32string> pages;    // in the order of the text, each once
    std::map<SortKey, IndexNode> below;
};

const std::u32string& marker(ListKind kind, bool begin) {
    static const std::u32string texts[] = {U".Begin Index.", U".End Index.", U".Begin Table C.", U".End Table C."};
    return texts[(kind == ListKind::Contents ? 2 : 0) + (begin ? 0 : 1)];
}

ParagraphData marker_paragraph(ListKind kind, bool begin) {
    ParagraphData line;
    line.text = marker(kind, begin);
    line.char_formats.assign(line.text.size(), character_change(FormatBytes(), CharacterField::Hidden, 1));
    return line;
}

ParagraphData list_line(const std::u32string& words, const std::vector<std::u32string>& pages, size_t level,
                        const ListLook& look, ListKind kind, int width) {
    ParagraphData line;
    line.text = words;
    if (look.numbers != ListLook::None && !pages.empty()) {
        line.text += look.numbers == ListLook::Comma ? U", " : U"\t";
        for (size_t page = 0; page < pages.size(); ++page) line.text += (page ? U", " : U"") + pages[page];
    }
    line.char_formats.assign(line.text.size(), FormatBytes());
    // As Word does it: lines that are too long go on further in, so that entries stand out.
    const int hanging = kind == ListKind::Index ? 576 : 1152;
    const int left = std::min(hanging + static_cast<int>(level) * look.indent, std::max(hanging, width - 1440));
    FormatBytes format = paragraph_change(FormatBytes(), ParagraphField::Left, left);
    format = paragraph_change(format, ParagraphField::First, -hanging);
    if (look.numbers == ListLook::Right || look.numbers == ListLook::Dotted) {
        TabEdit stop;
        stop.position = width;
        constexpr int right_aligned = 2, dots = 1;
        stop.kind = right_aligned;
        stop.leader = look.numbers == ListLook::Dotted ? dots : 0;
        format = tabs_change(format, {stop});
    }
    line.para_format = format;
    return line;
}

} // namespace

std::optional<MarkedEntry> entry_at(const Document& document, Position place, ListKind kind) {
    const auto& text = document[place.paragraph];
    const char32_t letter = kind == ListKind::Index ? U'i' : U'c';
    constexpr size_t introducer = 3;
    if (place.offset + introducer > text.size() || text[place.offset] != U'.' || text[place.offset + 2] != U'.' ||
        small_letter(text[place.offset + 1]) != letter) return {};
    for (size_t part = 0; part < introducer; ++part)
        if (!hidden_at(document, place.paragraph, place.offset + part)) return {};
    MarkedEntry entry;
    entry.place = place;
    size_t offset = place.offset + introducer;
    if (kind == ListKind::Contents)
        for (; offset < text.size() && (text[offset] == U':' || text[offset] == U' '); ++offset) entry.level += text[offset] == U':';
    entry.level = std::min(entry.level, kDeepestEntry - 1);
    std::u32string words;
    bool quoted = false, was_quoted = false;
    for (; offset < text.size(); ++offset) {
        const char32_t character = text[offset];
        if (is_break(character) || character == kColumnBreak) break;
        if (quoted) {
            if (character == U'"') quoted = false;
            else words += character;
            continue;
        }
        if (character == U';') { ++offset; break; }
        if (character == U'"' && !was_quoted && trimmed(words).empty()) { quoted = was_quoted = true; words.clear(); continue; }
        if (character == U':' && kind == ListKind::Index) {
            entry.words.push_back(trimmed(words));
            words.clear();
            was_quoted = false;
            continue;
        }
        if (kind == ListKind::Contents && character == U'.') {
            // An index entry inside a heading gives the heading only the words people see.
            if (const auto inside = entry_at(document, {place.paragraph, offset}, ListKind::Index)) {
                for (; offset < inside->end.offset; ++offset)
                    if (!hidden_at(document, place.paragraph, offset)) words += text[offset];
                --offset;
                continue;
            }
        }
        if (character == U'\t' || character == U'\v') words += U' ';
        else if (character >= U' ') words += character;   // Not a note's number or another field.
    }
    entry.words.push_back(trimmed(words));
    entry.end = {place.paragraph, offset};
    while (!entry.words.empty() && entry.words.back().empty()) entry.words.pop_back();
    if (entry.words.size() > kDeepestEntry) entry.words.resize(kDeepestEntry);
    return entry;
}

std::vector<MarkedEntry> marked_entries(const Document& document, ListKind kind) {
    const auto index = list_place(document, ListKind::Index), contents = list_place(document, ListKind::Contents);
    std::vector<MarkedEntry> entries;
    for (size_t paragraph = 0; paragraph < document.size(); ++paragraph) {
        if (index && paragraph >= index->first && paragraph <= index->last) continue;
        if (contents && paragraph >= contents->first && paragraph <= contents->last) continue;
        const auto& text = document[paragraph];
        for (size_t offset = text.find(U'.'); offset != text.npos; offset = text.find(U'.', offset)) {
            const auto entry = entry_at(document, {paragraph, offset}, kind);
            if (!entry) { ++offset; continue; }
            if (!entry->words.empty()) entries.push_back(*entry);
            offset = entry->end.offset;
        }
    }
    return entries;
}

std::optional<ListPlace> list_place(const Document& document, ListKind kind) {
    const auto is_marker = [&](size_t paragraph, bool begin) {
        return document[paragraph] == marker(kind, begin) && hidden_at(document, paragraph, 0);
    };
    for (size_t first = 0; first < document.size(); ++first) {
        if (!is_marker(first, true)) continue;
        for (size_t last = first + 1; last < document.size(); ++last)
            if (is_marker(last, false)) return ListPlace{first, last};
    }
    return {};
}

std::vector<ParagraphData> list_paragraphs(const std::vector<MarkedEntry>& entries, ListKind kind, const ListLook& look, int width,
                                           const std::function<std::u32string(const MarkedEntry&)>& page) {
    std::vector<ParagraphData> lines = {marker_paragraph(kind, true)};
    if (kind == ListKind::Contents) {
        for (const auto& entry : entries)
            lines.push_back(list_line(entry.words.front(), {page(entry)}, entry.level, look, kind, width));
    } else {
        IndexNode root;
        for (const auto& entry : entries) {
            IndexNode* node = &root;
            for (const auto& words : entry.words) {
                node = &node->below[sort_key(words)];
                if (node->words.empty()) node->words = words;
            }
            const auto number = page(entry);
            if (std::find(node->pages.begin(), node->pages.end(), number) == node->pages.end()) node->pages.push_back(number);
        }
        const std::function<void(const IndexNode&, size_t)> add = [&](const IndexNode& above, size_t level) {
            for (const auto& [key, node] : above.below) {
                std::u32string words = node.words;
                if (!level && look.capitals && !words.empty()) words.front() = capital_letter(words.front());
                lines.push_back(list_line(words, node.pages, level, look, kind, width));
                add(node, level + 1);
            }
        };
        add(root, 0);
    }
    lines.push_back(marker_paragraph(kind, false));
    return lines;
}

std::u32string words_in_mark(const std::u32string& words) {
    if (words.empty()) throw std::invalid_argument("Type the words first.");
    if (std::any_of(words.begin(), words.end(), [](char32_t letter) { return letter < U' ' || is_break(letter); }))
        throw std::invalid_argument("The words can't hold a tab, a break or a field.");
    if (words.front() != U'"' && words.find_first_of(U";:") == words.npos) return words;
    if (words.find(U'"') != words.npos)
        throw std::invalid_argument("Words with a \" can't also hold a : or ; or begin with it.");
    return U'"' + words + U'"';
}

} // namespace ep
