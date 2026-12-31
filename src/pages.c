/* Counts pages, as described in pages.h. */
#include "pages.h"
#include "memory.h"
#include <string.h>

enum { MOST_POINTS = 512, FIRST_SPACING = 16 }; /* The list takes 4 KB. */
/* The most lines to count at once when a place is asked for, and the most letters up to it: a key must not wait for more. */
enum { MOST_AHEAD = 60, NEAR_AHEAD = 4000 };
enum { FAR_BACK = 8000 };      /* A paragraph that starts further back is longer than a page. */
enum { READ_AHEAD = 400 };     /* Where a line ends depends on no more letters than this behind its start. */
enum { MOST_KEPT = 600 };      /* Paragraphs in a row that stay together. */
enum { ODD_PAGE = 3, EVEN_PAGE = 4 };
#define NOT_NEAR 0xFFFFFFFFul
#define NEVER 0xFFFFFFFFul

/* The document whose pages are counted. */
static const Document *document_of(const Pages *pages) { return pages->breaker.text.document; }

/* Where counting begins: the start of the text, at the top of page 1. */
static PagePoint first_point(void) {
    PagePoint point;
    point.place = 0;
    point.page = 1;
    point.used = 0;
    return point;
}

/* Remembers what the numbers are for. */
static void note_document(Pages *pages) {
    const Document *document = document_of(pages);
    pages->length = document->length;
    pages->link_count = document->link_count;
    pages->section_ends = document->section_ends;
}

/* Forgets where the page numbers get more digits. */
static void forget_long_pages(Pages *pages) {
    int number;
    for (number = 0; number < LONG_PAGES; ++number) pages->long_pages[number] = NEVER;
    pages->is_unsure = 0;
}

/* Begins breaking lines, with the right room for page numbers. */
static void begin_breakers(Pages *pages, const Document *document) {
    lines_begin(&pages->breaker, document);
    lines_begin(&pages->look_ahead, document);
    pages->breaker.long_pages = pages->look_ahead.long_pages = pages->long_pages;
}

void pages_begin(Pages *pages, const Document *document) {
    PagePoint *points = pages->points;
    if (!points) points = memory_resize(NULL, MOST_POINTS * sizeof *points);
    memset(pages, 0, sizeof *pages);
    pages->points = points;
    pages->room = pages->old = points ? MOST_POINTS : 0; /* It also works without a list, only slower. */
    pages->spacing = FIRST_SPACING;
    pages->reached = pages->asked = first_point();
    forget_long_pages(pages);
    begin_breakers(pages, document);
    note_document(pages);
}

void pages_free(Pages *pages) {
    memory_free(pages->points);
    pages->points = NULL;
}

/* ---- One row ---- */

/* 1 if this row begins a paragraph that must stay together. */
static int begins_kept(const TextLine *line, int part) {
    return (line->keeps & KEEP_LINES) && part == line->has_notes_rule - rows_above(line);
}

/* 1 if a key waits while pages are counted in the background. Paragraphs that stay together can fill a page, and on a slow PC the
   key would have to wait seconds for all their lines. */
static int is_stopped(Pages *pages) {
    if (pages->must_stop && !pages->was_stopped && pages->must_stop()) pages->was_stopped = 1;
    return pages->was_stopped;
}

/* The rows that must be on one page from this one on, or 1 if they are more than a page has. The row is the first of
   a paragraph that stays together, or the last of one that stays with the next. */
static int rows_together(Pages *pages, const TextLine *line, int part) {
    const int height = line->page_height;
    TextLine present = *line;
    int rows = 0, is_whole = begins_kept(line, part);
    for (;;) {
        if (!is_whole) ++rows;
        else for (;; part = -rows_above(&present)) {
            if (present.break_kind) return 1;
            rows += rows_below(&present) - part + 1;
            if (present.last || rows > height) break;
            if (is_stopped(pages)) return 1;
            present = line_from(&pages->look_ahead, present.next);
        }
        if (rows > height) return 1;
        if (present.final || !present.last || !(present.keeps & KEEP_NEXT)) return rows;
        if (is_stopped(pages)) return 1;
        present = line_from(&pages->look_ahead, present.next);
        part = -rows_above(&present);
        if (present.has_notes_rule || (present.break_kind && !part)) return rows;
        is_whole = begins_kept(&present, part);
        if (!is_whole) return rows < height ? rows + 1 : 1; /* One row of a paragraph that may be parted. */
    }
}

/* 1 if a row begins or ends something that must stay together. */
static int is_kept(const TextLine *line, int part) {
    return begins_kept(line, part) || ((line->keeps & KEEP_NEXT) && part == rows_below(line));
}

int pages_enter_row(Pages *pages, const TextLine *line, int part, PagePoint *point) {
    const int height = line->page_height;
    if (line->break_kind && !part) return 0; /* A break after a full page still belongs to that page. */
    if (!point->used) return 0;
    if ((int)point->used < height && (!is_kept(line, part) || rows_together(pages, line, part) <= height - (int)point->used)) return 0;
    ++point->page;
    point->used = 0;
    return 1;
}

void pages_leave_row(Pages *pages, const TextLine *line, int part, PagePoint *point) {
    unsigned start = 2;
    if (line->has_notes_rule && part == -rows_above(line)) return;
    if (!line->break_kind || part) { ++point->used; return; }
    if (line->break_kind == SECTION_BREAK) start = section_start(document_of(pages), line->next);
    if (!start) return; /* The section goes on, on the same page. */
    ++point->page;
    if ((start == ODD_PAGE && point->page % 2 == 0) || (start == EVEN_PAGE && point->page % 2)) ++point->page;
    point->used = 0;
}

/* Moves the count over a whole line. Returns the page with its text. */
static unsigned pass_line(Pages *pages, const TextLine *line, PagePoint *point) {
    const int first = -rows_above(line), last = rows_below(line);
    unsigned page = point->page;
    int part;
    if (!line->keeps && !line->break_kind && !line->has_notes_rule && (int)point->used + last - first < line->page_height)
        point->used = (uint16_t)(point->used + last - first + 1);
    else for (part = first; part <= last; ++part) {
        pages_enter_row(pages, line, part, point);
        if (!part) page = point->page;
        pages_leave_row(pages, line, part, point);
    }
    point->place = line->next;
    return page;
}

/* Corrects where page numbers get more digits, now that a line's page is known. Returns 1 if anything was wrong. */
static int correct_long_pages(Pages *pages, const TextLine *line, unsigned page) {
    unsigned first = 10;
    int number, is_changed = 0;
    for (number = 0; number < LONG_PAGES; ++number, first *= 10) {
        uint32_t *place = &pages->long_pages[number];
        if (page >= first) {
            if (*place <= line->start) continue;
            *place = line->start;
        } else {
            if (*place == NEVER || (*place >= line->next && !line->final)) continue;
            *place = NEVER;
        }
        is_changed = 1;
    }
    return is_changed;
}

/* Breaks the line at the count's place and moves the count over it. Returns 1 if it is the document's last. */
static int count_over(Pages *pages, PagePoint *point) {
    enum { MOST_TRIES = 3 }; /* The line may break elsewhere if its page number gets another digit. */
    const PagePoint before = *point;
    TextLine line;
    int tries;
    for (tries = 0; tries < MOST_TRIES; ++tries) {
        *point = before;
        uint32_t passed;
        line = line_from(&pages->breaker, before.place);
        passed = pass_line(pages, &line, point);
        if (pages->was_stopped) { *point = before; return 0; }
        if (!correct_long_pages(pages, &line, passed)) break;
        if (pages->has_fields) pages->has_moved = 1;
    }
    return line.final;
}

/* Takes notice of the first page number in the text. Returns 1 if all must be counted again for it. */
static int notice_fields(Pages *pages) {
    if (pages->has_fields || !pages->breaker.has_page_field) return 0;
    pages->has_fields = 1;
    if (pages->long_pages[0] != NEVER) pages->has_moved = 1;
    if (!pages->is_unsure) return 0;
    pages->known = pages->lines_since = 0;
    pages->old = pages->room;
    pages->is_settled = 0;
    pages->reached = pages->asked = first_point();
    forget_long_pages(pages);
    return 1;
}

/* ---- The list ---- */

/* Drops every second point, so that there is room again. */
static void thin_out(Pages *pages) {
    size_t from, to = 0;
    for (from = 1; from < pages->known; from += 2) pages->points[to++] = pages->points[from];
    pages->known = to;
    to = pages->room;
    for (from = pages->room; from > pages->old + 1; from -= 2) pages->points[--to] = pages->points[from - 1];
    pages->old = to;
    pages->spacing *= 2;
}

/* 1 if a section must start on an odd or even page: then a change of one page changes more behind it. */
static int counts_odd_pages(const Document *document) {
    size_t number;
    for (number = 0; number < document->link_count; ++number)
        if (document->links[number].kind == SECTION_END && section_start(document, document->links[number].place - 1) >= ODD_PAGE) return 1;
    return section_start(document, document->length) >= ODD_PAGE;
}

/* If the count has come to an old point and agrees with it, takes over all points behind it. */
static int meet_old_points(Pages *pages) {
    unsigned moved;
    size_t count, number;
    while (pages->old < pages->room && pages->points[pages->old].place < pages->reached.place) ++pages->old;
    if (pages->old == pages->room || pages->points[pages->old].place != pages->reached.place ||
        pages->points[pages->old].used != pages->reached.used) return 0;
    moved = pages->reached.page - (unsigned)pages->points[pages->old].page;
    if (moved && counts_odd_pages(document_of(pages))) return 0;
    if (moved && (pages->old_reached.page >= 10 || (uint16_t)(pages->old_reached.page + moved) >= 10)) {
        if (pages->has_fields) return 0; /* Other numbers get another digit now. */
        pages->is_unsure = 1;
    }
    count = pages->room - pages->old;
    memmove(pages->points + pages->known, pages->points + pages->old, count * sizeof *pages->points);
    for (number = pages->known; number < pages->known + count; ++number)
        pages->points[number].page = (uint16_t)(pages->points[number].page + moved);
    pages->known += count;
    pages->old = pages->room;
    pages->lines_since = 0;
    pages->is_settled = pages->old_is_settled;
    pages->reached = pages->old_reached;
    pages->reached.page = (uint16_t)(pages->reached.page + moved);
    if (pages->is_settled) pages->total = pages->reached.page;
    return 1;
}

/* Counts one line more. */
static void count_line(Pages *pages) {
    int is_last;
    if (meet_old_points(pages)) return;
    if (pages->lines_since >= pages->spacing && pages->room) {
        if (pages->known == pages->old) thin_out(pages);
        pages->points[pages->known++] = pages->reached;
        pages->lines_since = 0;
    }
    ++pages->lines_since;
    is_last = count_over(pages, &pages->reached);
    if (pages->was_stopped) { --pages->lines_since; return; }
    if (notice_fields(pages) || !is_last) return;
    pages->is_settled = 1;
    pages->total = pages->reached.page;
    pages->old = pages->room;
}

void pages_count(Pages *pages, int lines) {
    pages->was_stopped = 0;
    while (lines-- > 0 && !pages->is_settled && !pages->was_stopped) count_line(pages);
    pages->was_stopped = 0;
}

/* How many of the known points are at or before a place. */
static size_t points_until(const Pages *pages, uint32_t place) {
    size_t low = 0, high = pages->known;
    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        if (pages->points[middle].place <= place) low = middle + 1; else high = middle;
    }
    return low;
}

/* The last known point at or before a place. */
static PagePoint point_before(const Pages *pages, uint32_t place) {
    const size_t count = points_until(pages, place);
    PagePoint best = count ? pages->points[count - 1] : first_point();
    if (!pages->is_settled && pages->reached.place <= place && pages->reached.place > best.place) best = pages->reached;
    if (pages->asked.place <= place && pages->asked.place > best.place) best = pages->asked;
    return best;
}

int pages_find(Pages *pages, const TextLine *line, int part, PagePoint *point) {
    const uint32_t place = line->start;
    int row, lines = pages->reached.place < place && place - pages->reached.place > NEAR_AHEAD ? 0 : MOST_AHEAD;
    if (pages->asked.place > place || pages->asked.place < pages->reached.place)
        while (!pages->is_settled && pages->reached.place < place && lines--) count_line(pages);
    *point = point_before(pages, place);
    /* What is far ahead of all known points is counted while the user pauses, not before the screen is drawn. */
    if (!pages->is_settled && (lines < 0 || (point->place < place && place - point->place > NEAR_AHEAD))) return 0;
    while (point->place < place) {
        const PagePoint before = *point;
        if (count_over(pages, point) || point->place > place) { *point = before; break; }
    }
    pages->asked = *point;
    for (row = -rows_above(line); row < part; ++row) {
        pages_enter_row(pages, line, row, point);
        pages_leave_row(pages, line, row, point);
    }
    return 1;
}

/* ---- After an edit ---- */

/* 1 if a section's end came or went, or stands in a stretch that is new. */
static int sections_changed(const Pages *pages, uint32_t from, uint32_t to) {
    const Document *document = document_of(pages);
    size_t number = first_link_from(document, from + 1);
    if (document->section_ends != pages->section_ends) return 1;
    for (; number < document->link_count && document->links[number].place <= to; ++number)
        if (document->links[number].kind == SECTION_END) return 1;
    return 0;
}

/* Where the section around a place starts. */
static uint32_t start_of_section(const Document *document, uint32_t place) {
    size_t number = first_link_from(document, place + 1);
    while (number--) if (document->links[number].kind == SECTION_END) return document->links[number].place;
    return 0;
}

/* Goes back from a paragraph's start over those before it whose rows or pages depend on it. */
static uint32_t dependent_start(Pages *pages, uint32_t start) {
    TextReader *text = &pages->breaker.text;
    int count;
    for (count = 0; start && count < MOST_KEPT; ++count) {
        const ParagraphShape *shape = paragraph_shape(&pages->breaker, format_of_paragraph(text, start - 1));
        if (!(shape->keeps & KEEP_NEXT) && (count || !shape->border_sides)) break; /* Like frames are joined. */
        start = paragraph_start_near(text, start - 1, FAR_BACK);
        if (start == NOT_NEAR) return 0;
    }
    return start;
}

/* The count is still right up to the returned place. */
static uint32_t unchanged_until(Pages *pages, uint32_t from, int is_typing) {
    TextReader *text = &pages->breaker.text;
    uint32_t start;
    if (is_typing && pages->has_typed && from >= pages->typed_start && from <= pages->typed_at + 1) start = pages->typed_start;
    else start = paragraph_start_near(text, from, FAR_BACK);
    pages->has_typed = is_typing && start != NOT_NEAR && text_byte(text, from) >= ' '; /* A typed break would start another paragraph. */
    pages->typed_at = from;
    pages->typed_start = start;
    if (is_typing && (start == NOT_NEAR || !(paragraph_shape(&pages->breaker, format_of_paragraph(text, from))->keeps & KEEP_LINES))) {
        const uint32_t safe = from > READ_AHEAD ? from - READ_AHEAD : 0;
        return start != NOT_NEAR && start > safe ? start : safe;
    }
    return start == NOT_NEAR ? 0 : dependent_start(pages, start);
}

/* Keeps the old points behind an edit, whose text ended at `to` before it. */
static void move_old_points(Pages *pages, uint32_t to, uint32_t added) {
    size_t number;
    while (pages->old < pages->room && pages->points[pages->old].place <= to) ++pages->old;
    for (number = pages->old; number < pages->room; ++number) pages->points[number].place += added;
    if (!pages->old_is_settled && pages->old_reached.place <= to) pages->old = pages->room;
    pages->old_reached.place += added;
}

/* Makes the known points behind the first few into old ones. */
static void age_points(Pages *pages, size_t first) {
    const size_t count = pages->known - first;
    memmove(pages->points + pages->room - count, pages->points + first, count * sizeof *pages->points);
    pages->old = pages->room - count;
    pages->old_reached = pages->reached;
    pages->old_is_settled = pages->is_settled;
}

/* Drops the old points behind a place: from there on they are wrong. */
static void shorten_old_points(Pages *pages, uint32_t place) {
    size_t count = 0;
    while (pages->old + count < pages->room && pages->points[pages->old + count].place <= place) ++count;
    if (count) {
        pages->old_reached = pages->points[pages->old + count - 1];
        pages->old_is_settled = 0;
        memmove(pages->points + pages->room - count, pages->points + pages->old, count * sizeof *pages->points);
    }
    pages->old = pages->room - count;
}

/* Moves the places where page numbers get more digits along with the text. */
static void move_long_pages(Pages *pages, uint32_t from, uint32_t to, uint32_t added) {
    int number;
    for (number = 0; number < LONG_PAGES; ++number) {
        uint32_t *place = &pages->long_pages[number];
        if (*place == NEVER) continue;
        if (*place >= to) *place += added;
        else if (*place > from) *place = from;
    }
}

void pages_edited(Pages *pages, uint32_t from, uint32_t behind, int is_typing) {
    const Document *document = document_of(pages);
    const uint32_t added = document->length - pages->length, old_end = pages->length - behind;
    uint32_t until;
    int is_asked_right;
    notice_fields(pages);
    move_long_pages(pages, from, old_end, added);
    begin_breakers(pages, document);
    until = unchanged_until(pages, from, is_typing);
    if (sections_changed(pages, from, document->length - behind)) {
        const uint32_t start = start_of_section(document, from);
        if (start < until) until = start;
    }
    /* If a line still starts at the same place, so do all before it. */
    is_asked_right = pages->asked.place <= until || (is_typing && pages->asked.place <= from &&
        !(paragraph_shape(&pages->breaker, format_of_paragraph(&pages->breaker.text, from))->keeps & KEEP_LINES) &&
        line_containing(&pages->breaker, pages->asked.place) == pages->asked.place);
    if (pages->is_settled || pages->reached.place > until) {
        const size_t count = points_until(pages, until);
        if (pages->old == pages->room) age_points(pages, count);
        pages->known = count;
        pages->is_settled = 0;
        pages->lines_since = 0;
        pages->reached = count ? pages->points[count - 1] : first_point();
        if (is_asked_right && pages->asked.place > pages->reached.place) pages->reached = pages->asked;
        move_old_points(pages, old_end, added);
    } else shorten_old_points(pages, until);
    if (!is_asked_right) pages->asked = pages->reached;
    if (document->link_count != pages->link_count) pages->old = pages->room; /* Footnotes may have other numbers now. */
    note_document(pages);
}
