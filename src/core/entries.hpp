#pragma once
// Words marked for an index or a table of contents, and the lists made from them.
// The marks are Word 5.5's: hidden .i. or .c. before the words, and ; or the end of the paragraph behind.
#include "core/document.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ep {

enum class ListKind { Index, Contents };

// One marked entry. An index entry has a word for each level, such as fruit and apple.
// A contents entry has only its own words, and says how deep it stands.
struct MarkedEntry {
    Position place;     // where the mark begins
    Position end;       // behind the last character that belongs to it
    std::vector<std::u32string> words;
    size_t level = 0;   // contents only; 0 is a main heading
};
constexpr size_t kDeepestEntry = 9;

// The mark that begins exactly here, whatever its words are.
std::optional<MarkedEntry> entry_at(const Document& document, Position place, ListKind kind);
// All entries with words in them, in the order of the text, leaving out finished lists.
std::vector<MarkedEntry> marked_entries(const Document& document, ListKind kind);

// The paragraphs of a list made earlier, including its two hidden marker lines.
struct ListPlace { size_t first = 0, last = 0; };
std::optional<ListPlace> list_place(const Document& document, ListKind kind);

// How a list looks. The defaults are Word's own, except the dots.
struct ListLook {
    enum Numbers { None, Right, Dotted, Comma };
    Numbers numbers = Right;
    int indent = 288;                 // twips for each level
    bool capitals = true;             // index only: main entries begin with a capital
    bool at_end = true;               // a new list goes to the end of the document, else to the cursor
};
// The finished list. `width` is the text's width in twips; `page` gives the printed page of an entry.
std::vector<ParagraphData> list_paragraphs(const std::vector<MarkedEntry>& entries, ListKind kind, const ListLook& look, int width,
                                           const std::function<std::u32string(const MarkedEntry&)>& page);

// Words as they must stand inside a mark: in quotation marks if a ; or : would end them.
// Throws a message for people when that can't work.
std::u32string words_in_mark(const std::u32string& words);

} // namespace ep
