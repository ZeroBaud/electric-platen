#pragma once
// Editing commands on a document, with the cursor kept on the laid-out lines.
// No terminal code here: the screen calls these.
#include <algorithm>
#include <ctime>
#include <optional>
#include <utility>
#include <functional>
#include <string>

#include "core/entries.hpp"
#include "core/character.hpp"
#include "core/formatting.hpp"
#include "core/document.hpp"
#include "core/layout.hpp"
#include "core/page_view.hpp"
#include "core/worddoc.hpp"
#include "core/style_session.hpp"

namespace ep {

// What Insert > Break can put in. The section kinds have the numbers Word stores (bkc, MS 1989).
enum class BreakKind { SamePage = 0, NextPage = 2, OddPage = 3, EvenPage = 4, Page, Column };

// A named place or stretch of text.
struct Bookmark {
    std::string name;
    Position start, end;   // the same for a single spot
};
// The file format allows more, but we found no description of Word's own rules for names.
// These are the ones that are safe: letters, digits and _, starting with a letter.
constexpr size_t kLongestBookmarkName = 31;
// Why a name can't be used, or nothing if it can.
std::string bookmark_name_problem(const std::string& name);
// Names that differ only in capitals would be too easy to mix up.
bool same_bookmark_name(const std::string& left, const std::string& right);

class Editor {
public:
    Editor() { relayout(); }

    const Document& document() const { return document_; }
    const Layout& layout() const { return layout_; }
    // Switch between Draft (0) and Layout (1) without moving the stored cursor or selection.
    // Lines keep the page's printed width in both; the window's size never changes them.
    void view_width(int width);
    // Refine printed page-field widths in a bounded idle-time batch.
    bool settle_page_fields(size_t budget) { return page_view_.adjust_fields(document_, layout_, budget); }
    // Page rectangles are lazy even through const status queries.
    PageView& page_view() const { return page_view_; }
    const PageSetup& page() const { return page_; }
    // Break lines where this printer will, or by screen cells again with none.
    void break_lines_as(std::shared_ptr<const PrinterDescription> printer);
    // How far apart tab stops stand where a paragraph sets none, in twips.
    int default_tab_twips() const { return word_info_.default_tab_width ? word_info_.default_tab_width : 720; }
    Position cursor() const { return cursor_; }
    bool modified() const { return modified_; }
    const std::string& filename() const { return filename_; }

    // History commands restore document bytes and the editing position.
    void undo();
    // Bring back the most recently undone step.
    void redo();
    // Whether history has an earlier state.
    bool can_undo() const { return history_position_ > 0; }
    // Whether history has a later state.
    bool can_redo() const { return history_position_ < history_.size(); }
    // Limits the memory used for undo by dropping the oldest steps. The newest
    // step always stays, however large, so the last change can be undone.
    void history_limit(size_t bytes);
    // Program clipboard survives document changes and keeps character formatting.
    void copy();
    // Copy the selection and remove it as one step.
    void cut();
    // Replace the selection with the formatted clipboard.
    void paste();
    // Whether the program clipboard has contents.
    bool can_paste() const { return !clipboard_.empty(); }
    // Select every paragraph.
    void select_all();
    // Search options and text last until the editor is destroyed.
    struct Search {
        std::u32string text, replacement;
        bool match_case = false, whole_word = false, up = false;
    } search;
    // Select a match, reporting a wrap separately from failure.
    bool find_next(bool& wrapped);
    // Replace a matching selection.
    bool replace();
    // Replace original nonoverlapping matches in one step.
    size_t replace_all();
    // Single-paragraph prefill, or empty for other selections.
    std::u32string selected_text() const;

    // Editing. With a selection, each of these replaces or deletes it.
    void type(char32_t character);
    void type(std::u32string_view text);
    void enter();
    // Insert a formatted page break and move to the following paragraph.
    void page_break();
    // Insert any kind of break. A section break divides the cursor's section in two.
    void insert_break(BreakKind kind);
    // Insert a footnote number after the cursor or selection, and go to the note's own text,
    // which is kept at the end of the document. Notes are numbered in the order of the text.
    void insert_note();
    // Insert an annotation: a numbered note that also shows its writer's mark, such as initials,
    // behind the number. The note can begin with today's date and the time, as plain text.
    void insert_annotation(std::u32string_view mark, bool with_date, bool with_time);
    // Mark words for the index, in front of the selection or cursor. `under` can be empty, or name
    // the main entry that these words belong below. Throws a message when the words can't be used.
    void mark_index_entry(const std::u32string& words, const std::u32string& under);
    // What a new index entry most likely is: the selected words, or the word at the cursor.
    std::u32string words_at_cursor() const;
    // How the cursor's paragraph stands in the table of contents: 0 not at all, 1 a main heading.
    size_t heading_level() const;
    // The same for every selected paragraph with text in it.
    void set_heading_level(size_t level);
    // Make the index or table of contents, or bring the one that is there up to date.
    // False if nothing is marked for it. The cursor goes to the list.
    bool make_list(ListKind kind, const ListLook& look);
    // Go between a footnote's text and its number. False if the cursor is at neither.
    bool other_end_of_note();
    // Whether the cursor is in the text of a footnote, where breaks and other notes can't go.
    bool in_note() const { return in_note(cursor_.paragraph); }
    // Whether that note is an annotation rather than a footnote.
    bool in_annotation() const;
    void backspace();
    void delete_char();            // the Delete key: the character at the cursor

    // Selection: from where it was started to the cursor, in either direction.
    // Call select() before each movement: true starts or extends a selection,
    // false drops it.
    void select(bool extend);
    bool selected(Position position) const;
    // Both ends of the selection in document order, or nothing.
    std::optional<std::pair<Position, Position>> selection() const {
        if (!has_selection()) return {};
        return std::pair(std::min(*selection_start_, cursor_), std::max(*selection_start_, cursor_));
    }
    // Get ready, a little at a time, for typing at the cursor, so that the first Enter in
    // a long document is as quick as the next. For idle moments; true when done.
    bool prepare_typing(size_t most_moves) {
        // Enter puts its new paragraph after this one, and its new line after the cursor's.
        const size_t next_paragraph = cursor_.paragraph + 1;
        const bool text = document_.prepare(next_paragraph, most_moves);
        if (page_.layout_width && !layout_.prepare_page_view(next_paragraph, most_moves)) return false;
        return layout_.prepare(line() + 1, next_paragraph, most_moves) && text;
    }
    bool has_selection() const { return selection_start_ && *selection_start_ != cursor_; }

    // Character formatting. current_format() is what text typed next gets
    // and what the ribbon shows.
    // format_character() changes the selection or, if there is none, the text
    // typed next.
    FormatBytes current_format() const;
    // Resolved values for the ribbon and Character dialog, without materializing typed text.
    FormatBytes current_display_format() const;
    void format_character(CharacterField field, int value);
    // Turns an on/off attribute off if the whole selection has it, otherwise on
    // for all of it. With no selection, flips it for the text typed next.
    void toggle_character(CharacterField field);

    // Inclusive paragraph endpoints: even a selected endpoint touches its paragraph.
    std::pair<size_t, size_t> paragraph_targets() const;
    // Common values for a dialog; mixed fields have no value.
    ParagraphPatch paragraph_values() const;
    // Apply only supplied fields to touched paragraphs as one history step.
    void format_paragraph(const ParagraphPatch& patch);
    // Apply a whole Tabs draft to the touched paragraphs in one history step.
    void format_tabs(const std::vector<TabEdit>& edits);
    // Summarize running paragraph flags and distance, leaving mixed fields empty.
    HeaderPatch header_footer_values() const;
    // The distance from the edge a new header or footer would get here.
    int header_distance(bool footer) const;
    PositionPatch position_values() const;
    void format_position(const PositionPatch& patch);
    // Change paragraph flags and section distances together as one Undo step.
    void format_header_footer(const HeaderPatch& patch);
    // Common border values for the touched paragraphs, with mixed fields empty.
    BorderPatch border_values() const;
    // Apply a complete Borders draft in one Undo step.
    void format_borders(const BorderPatch& patch);

    // Summarize just the sections touched by the current selection, for mixed fields.
    MarginPatch margin_values() const;
    // Apply requested margins atomically using the existing section history representation.
    void format_margins(const MarginPatch& patch);

    // Common section settings, with differing values left empty for the dialog.
    SectionPatch section_values() const;
    // Apply the complete Section form atomically as one history step.
    void format_section(const SectionPatch& patch);
    // Insert > Page Numbers, for the selected sections; one history step.
    PageNumberPatch page_number_values() const;
    void format_page_numbers(const PageNumberPatch& patch);

    // Place a pointer-selected position, clamping untrusted screen coordinates.
    void place_cursor(Position position, bool extend = false);
    // Insert > File: put everything in another file at the cursor, as one change. Returns what
    // the user should know, or nothing. Throws if the file can't be read, or can't be kept whole.
    std::string insert_file(const std::string& path);
    // Insert > Picture: a link to a picture file in a paragraph of its own, sized in twips.
    // The kind is one of picture_kinds(). Throws when the name or size can't be written.
    void insert_picture(const std::string& name, const std::string& kind, int width, int height);
    // All bookmarks, in the order of the text.
    std::vector<Bookmark> bookmarks() const;
    // Name the selection, or the cursor's place. True if a bookmark of that name moved here.
    bool set_bookmark(const std::string& name);
    void delete_bookmark(const std::string& name);
    // Select a bookmark's text, or put the cursor at its place. False if there is none.
    bool go_to_bookmark(const std::string& name);
    // Select the word under the pointer without copying document text.
    void select_word(Position position);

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
    // A missing confirmation callback refuses any potentially lossy write.
    std::string save(const std::string& path, FileFormat file_format,
                     const std::function<bool(const std::string&)>& confirm = {});   // throws std::runtime_error
    // Opening notice for external paragraph styles; never affects save eligibility.
    std::string style_notice() const;
    // Attach a parsed sheet or detach, changing only the header reference and display cache.
    void attach_style_sheet(const std::string& name, std::shared_ptr<const StyleSheet> sheet, const std::string& path = "");
    // Apply a stored style reference to the appropriate selection, as one history step.
    void apply_style(int code);
    // Style identity at the paragraph cursor, without looking up the sheet.
    int paragraph_style_code() const;
    // Record effective cursor formatting without writing the sheet to disk.
    Style style_at_cursor(int code, const std::string& key, const std::u32string& remark) const;
    void record_style(int code, const std::string& key, const std::u32string& remark);
    // Add or replace a validated definition, with one immutable history snapshot.
    void put_style(const Style& style);
    int next_free_style(StyleKind kind) const;
    // Deleting a referenced definition is refused rather than guessing Word's replacement policy.
    bool style_in_use(int code) const;
    void delete_style(int code);
    // All retained sheets are considered at close, including versions restored by undo.
    std::vector<std::shared_ptr<StyleSession>> dirty_style_sheets() const;
    void save_style_sheet(std::shared_ptr<StyleSession> session = {});
    // Write the styles to another file. If they are this document's, it uses that sheet from then on,
    // and the sheet they came from is left as it was. `name` is what the document stores.
    void save_style_sheet_as(std::shared_ptr<StyleSession> session, const std::string& name, const std::string& path);
    // Ask about every unsaved sheet again, after closing was called off.
    void reconsider_style_saves() { for (const auto& session : style_sessions_) session->discarded.reset(); }
    // Where a changed Normal sheet is kept. The file need not exist: a built-in one stands in for it.
    void set_normal_sheet_path(const std::string& path);
    const std::string& normal_sheet_path() const { return normal_sheet_path_; }
    void attach_normal_sheet();
    // Take back an attachment that was the last thing done and that nothing has used.
    void drop_unused_attachment();
    void decline_style_save(const std::shared_ptr<StyleSession>& session);
    // The stored attachment name, preserved verbatim on saving.
    const std::string& attached_style_name() const { return word_info_.style_sheet_name; }
    std::string attached_sheet_path() const { return style_session_ ? style_session_->path : ""; }
    // Imported limitations remain attached even after exporting plain text.
    bool word_save_blocked() const { return !word_info_.not_understood.empty(); }
    FileFormat file_format() const { return file_format_; }
    static FileFormat file_format_for(const std::string& path);   // .DOC is Word; any other name plain text

    // Where the cursor is, for the status line (all 1-based).
    size_t page_number() const { return page_.layout_width ? page_view_.locate_cursor(cursor_, line(), document_, layout_).page : layout_.page_of(line()); }
    // In Layout the line number is a physical row inside the printed body.
    size_t line_on_page() const {
        if (!page_.layout_width) return layout_.line_on_page(line());
        const auto place = page_view_.locate_cursor(cursor_, line(), document_, layout_);
        return place.row - page_view_.at_row(place.row, document_, layout_).top;
    }
    size_t column() const {
        return (page_.layout_width && !layout_.positioned_paragraphs().empty() ?
            page_view_.column(cursor_, document_, layout_) : layout_.screen_column(line(), cursor_.offset)) + 1;
    }
    // Many parts of the screen ask, so the last answer is kept while it is still right.
    size_t line() const {
        if (line_revision_ != layout_.revision() || line_position_ != cursor_) {
            line_ = layout_.line_of(cursor_);
            line_position_ = cursor_;
            line_revision_ = layout_.revision();
        }
        return line_;
    }

private:
    // Disjoint paragraph changes avoid retaining untouched paragraphs between matches.
    struct ParagraphChange {
        size_t paragraph;
        StoredParagraph before, after;
    };
    // Attachment snapshots are allocated only by the attachment command, never by typing.
    struct Attachment {
        std::string name, warning; // Header reference and presentation warning.
        std::shared_ptr<const StyleSheet> sheet; // Immutable parsed data survives undo.
        std::shared_ptr<StyleSession> session; // Disk baseline survives attachment and sheet-edit history.
    };
    // Restore an attachment without file I/O, including after its file has moved.
    void restore_attachment(const Attachment& attachment);
    // A session is registered only when loading or attaching, never during ordinary edits.
    std::shared_ptr<StyleSession> track_style_sheet(const std::string& path, std::shared_ptr<const StyleSheet> sheet);
    void replace_style_sheet(std::shared_ptr<const StyleSheet> sheet);
    // The stored sheet name for a document saved at this path, which may be in another folder than before.
    std::string moved_sheet_name(const std::string& name, const std::shared_ptr<StyleSession>& session, const std::string& path) const;
    std::shared_ptr<StyleSession> style_session_; // Active disk baseline.
    std::vector<std::shared_ptr<StyleSession>> style_sessions_; // Retained versions requiring close-time decisions.
    // A step owns only its changed paragraph range and both selection endpoints.
    struct Step {
        // Only character-style insertion changes keep pending formats in history.
        struct PendingStyle { std::optional<FormatBytes> before, after; };
        std::shared_ptr<PendingStyle> pending_style;
        std::shared_ptr<Attachment> attachment_before, attachment_after; // Empty for ordinary editing.
        std::vector<ParagraphChange> separate;
        size_t first = 0;
        std::vector<StoredParagraph> before, after;
        size_t bytes = 0; // Memory held, counted once when the step is made or extended.
        Position cursor_before, cursor_after;
        std::optional<Position> selection_before, selection_after;
        size_t state_before = 0, state_after = 0;
        // The last section has no break to keep its properties in, so they are kept here if they changed.
        struct LastSection {
            SectionProperties properties;
            bool has_table = false, has_own = false;
            bool operator==(const LastSection&) const = default;
        };
        std::optional<LastSection> section_before, section_after;
    };
    Step::LastSection last_section() const {
        return {document_.final_section, document_.has_section_table, document_.has_final_section};
    }
    void set_last_section(const Step::LastSection& section) {
        document_.final_section = section.properties;
        document_.has_section_table = section.has_table;
        document_.has_final_section = section.has_own;
    }
    // Ending breaks of selected sections; an absent position identifies the final section.
    std::vector<std::optional<Position>> section_targets() const;
    // The properties of a section found by section_targets().
    SectionProperties section_at(const std::optional<Position>& ending) const;
    // The section properties of a document that has none of its own.
    SectionProperties plain_section() const;
    // Footnotes belong together by order: the third number in the text has the third note.
    size_t notes_before(Position position) const;
    bool in_note(size_t paragraph) const;
    // Footnotes and annotations differ only in their number's character and what follows it.
    void insert_numbered_note(char32_t number_character, std::u32string_view mark, std::u32string_view opening);
    // Divide the cursor's section in two, as part of a change.
    void divide_section(BreakKind kind);
    // The place behind an annotation's number and the mark that belongs to it.
    size_t behind_mark(size_t paragraph, size_t number_offset) const;
    Position note_place(Anchor::Kind kind, size_t number) const;
    // One entry point records every document mutation, including compound edits.
    // `others` are changed paragraphs away from the cursor, first and last.
    void change(const std::string& kind, const std::function<void()>& operation,
                std::pair<size_t, size_t> others = {static_cast<size_t>(-1), 0});
    // Take away a bookmark and, if asked, put it at a new place, as one change.
    void replace_bookmark(const std::string& name, const std::optional<Bookmark>& replacement);
    // Whether typing at the cursor only makes the last typing step longer.
    bool extends_last_typing() const;
    // Extend that step without copying what it already holds.
    void extend_typing(const std::function<void()>& operation);
    // Stop coalescing after cursor movement, saving or a different command.
    void break_group() { group_.clear(); }
    std::vector<Step> history_;
    size_t history_position_ = 0, state_ = 0, saved_state_ = 0, next_state_ = 1;
    // Four megabytes: many large edits, and still modest for a 386 with extended memory.
    size_t history_limit_ = 4 * 1024 * 1024;
    size_t history_bytes_ = 0; // Held by all steps together, so that no key has to add them up.
    std::string group_;
    bool changing_ = false;
    // The last answer of line(), with the cursor and the layout it was for.
    mutable size_t line_ = 0, line_revision_ = 0;
    mutable Position line_position_{};
    std::vector<ParagraphData> clipboard_;
    // Section bytes are independent of the source document after Copy.
    std::vector<SectionProperties> clipboard_sections_;
    // Complete note paragraphs belonging to references on the clipboard.
    std::vector<std::vector<ParagraphData>> clipboard_notes_;
    // Locate the neighboring letters shared by typing and the formatting controls.
    Position format_source() const;
    // Resolve insertion style only when it changes, not on every typed letter.
    void refresh_pending_style();
    FormatBytes direct_current_format() const;
    FormatBytes pending_style_reference_, pending_style_display_; // Cached insertion-style letters.
    void relayout();
    void moved();                  // cursor moved by a non-vertical command
    void vertical(long delta);     // move by lines, keeping the column

    bool erase_selection();        // true if there was one

    std::optional<Position> selection_start_;       // where Shift was first used, if selecting
    std::optional<FormatBytes> pending_format_;     // for the text typed next; dropped on moving
    Document document_;
    PageSetup page_;
    Layout layout_;
    mutable PageView page_view_; // Printed-page cache is unused in Draft view.
    std::tm clock_{};       // local time shown by date and time fields
    Position cursor_;
    size_t goal_column_ = 0;       // column kept while moving up and down
    bool modified_ = false;
    std::string filename_;
    FileFormat file_format_ = FileFormat::Word;
    std::string normal_sheet_path_; // Empty when the program has no folder for it.
    std::shared_ptr<const StyleSheet> read_normal_sheet() const;
    std::string style_warning_; // Missing or unreadable sheet, separate from save-blocking document issues.
    // Resolve the attached name before the first layout, without modifying document bytes.
    void load_display_styles();
    WordInfo word_info_;           // what to keep from the Word file that was opened
};

}  // namespace ep
