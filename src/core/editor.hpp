#pragma once
// Editing commands on a document, with the cursor kept on the laid-out lines.
// No terminal code here: the screen calls these.
#include <optional>
#include <string>

#include "core/character.hpp"
#include "core/document.hpp"
#include "core/layout.hpp"
#include "core/worddoc.hpp"

namespace ep {

class Editor {
public:
    Editor() { relayout(); }

    const Document& document() const { return document_; }
    const Layout& layout() const { return layout_; }
    const PageSetup& page() const { return page_; }
    Position cursor() const { return cursor_; }
    bool modified() const { return modified_; }
    const std::string& filename() const { return filename_; }

    // Editing. With a selection, each of these replaces or deletes it.
    void type(char32_t character);
    void type(std::u32string_view text);
    void enter();
    // Insert a formatted page break and move to the following paragraph.
    void page_break();
    void backspace();
    void delete_char();            // the Delete key: the character at the cursor

    // Selection: from where it was started to the cursor, in either direction.
    // Call select() before each movement: true starts or extends a selection,
    // false drops it.
    void select(bool extend);
    bool selected(Position position) const;
    bool has_selection() const { return selection_start_ && *selection_start_ != cursor_; }

    // Character formatting. current_format() is what text typed next gets
    // and what the ribbon shows.
    // format_character() changes the selection or, if there is none, the text
    // typed next.
    FormatBytes current_format() const;
    void format_character(CharacterField field, int value);
    // Turns an on/off attribute off if the whole selection has it, otherwise on
    // for all of it. With no selection, flips it for the text typed next.
    void toggle_character(CharacterField field);

    // Movement
    void left();
    void right();
    void up();
    void down();
    void line_start();
    void line_end();
    void page_up(size_t rows);
    void page_down(size_t rows);
    void doc_start();
    void doc_end();

    // Files. Opening goes by what the file holds: a Word document or plain
    // text. Saving writes the format given; Save keeps the document's own
    // format, Save As lets the user choose (suggested by format_for). Both
    // return a note for the user, or "" if there is nothing to say.
    enum class FileFormat { Word, Text };
    void clear();
    void set_filename(const std::string& path) { filename_ = path; file_format_ = file_format_for(path); }
    std::string load(const std::string& path);                  // throws std::runtime_error
    std::string save(const std::string& path, FileFormat file_format);   // throws std::runtime_error
    FileFormat file_format() const { return file_format_; }
    static FileFormat file_format_for(const std::string& path);   // .DOC is Word; any other name plain text

    // Where the cursor is, for the status line (all 1-based).
    size_t page_number() const { return layout_.page_of(line()) ; }
    size_t line_on_page() const { return layout_.line_on_page(line()); }
    size_t column() const { return layout_.column_of(cursor_) + 1; }
    size_t line() const { return layout_.line_of(cursor_); }

private:
    void relayout();
    void moved();                  // cursor moved by a non-vertical command
    void vertical(long delta);     // move by lines, keeping the column

    bool erase_selection();        // true if there was one

    std::optional<Position> selection_start_;       // where Shift was first used, if selecting
    std::optional<FormatBytes> pending_format_;     // for the text typed next; dropped on moving
    Document document_;
    PageSetup page_;
    Layout layout_;
    Position cursor_;
    size_t goal_column_ = 0;       // column kept while moving up and down
    bool modified_ = false;
    std::string filename_;
    FileFormat file_format_ = FileFormat::Word;
    WordInfo word_info_;           // what to keep from the Word file that was opened
};

}  // namespace ep
