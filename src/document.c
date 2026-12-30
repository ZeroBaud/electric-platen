/* The list of pieces a document is made of, and finding text and formats through it.
 * The pieces stand in pages of the scratch file; only a short record for each page stays in memory. */
#include "document.h"
#include "scan.h"
#include "memory.h"
#include "store.h"
#include <string.h>

enum { WORD_PAGE = 128, RUN_SIZE = 6, RUNS_START = 4, RUN_COUNT_PLACE = 127, POSITIONED_LENGTH = 102, POSITIONED_SIZE = 108 };
#define PIECES_PER_PAGE (STORE_PAGE / sizeof(Piece))

/* ---- The formats in a Word file ---- */

/* The run found last in each of a file's two tables, and the page it is on. Text is mostly asked for in order. */
typedef struct {
    uint32_t from, until, page;
    uint32_t page_from, page_until; /* The places which that page covers. Both are 0 if that isn't known. */
    uint16_t format;
    uint8_t next_run;               /* The number of the run behind it on that page, or 0 if that isn't known. */
} FoundRun;
static FormatPlaces places_of[MOST_FILES];
static FoundRun found_runs[MOST_FILES][2];
/* For each table one more, on another page: Enter goes back and forth between a new paragraph and those around it. */
static FoundRun other_runs[2];
static int other_files[2];
static int has_damage;

/* The numbers of formats read from files lately: laying out pages comes back to the same few again and again. */
enum { KNOWN_FORMATS = 32 };        /* A power of 2. */
typedef struct {
    uint32_t place;                 /* Where the format is in the file, plus one; 0 for none. */
    uint16_t number;
    uint8_t file, table;
} KnownFormat;
static KnownFormat known_formats[KNOWN_FORMATS];

void format_places_set(int file, const FormatPlaces *places) {
    places_of[file] = *places;
    memset(found_runs[file], 0, sizeof found_runs[file]);
    memset(other_runs, 0, sizeof other_runs);
    memset(known_formats, 0, sizeof known_formats);
}

const FormatPlaces *format_places(int file) { return &places_of[file]; }

int format_damage(void) {
    const int damage = has_damage;
    has_damage = 0;
    return damage;
}

/* Numbers in a file have their lowest byte first. So has a DOS PC, which can read them at any place in one go. */
#ifdef __WATCOMC__
#define number16(bytes) (*(const uint16_t *)(bytes))
#define number32(bytes) (*(const uint32_t *)(bytes))
#else
static unsigned number16(const uint8_t *bytes) { return bytes[0] | (unsigned)bytes[1] << 8; }
static uint32_t number32(const uint8_t *bytes) { return number16(bytes) | (uint32_t)number16(bytes + 2) << 16; }
#endif

/* The place in the text where a format page begins, or 0 if it can't be read. */
static uint32_t page_start(int file, uint32_t page) {
    size_t available;
    const uint8_t *bytes = store_view(file, page * WORD_PAGE, &available);
    return bytes && available >= 4 ? number32(bytes) : 0;
}

/* The page of a table that covers a place: the last one that begins at or before it. */
static uint32_t search_page(int file, int table, uint32_t place) {
    const FormatPlaces *places = &places_of[file];
    uint32_t low = places->first_page[table], high = places->after_pages[table];
    const uint32_t guess = found_runs[file][table].page;
    if (guess >= low && guess < high && page_start(file, guess) <= place) {
        /* Text is mostly gone through in order, so the next page is the likeliest after this one. */
        if (guess + 1 == high || page_start(file, guess + 1) > place) return guess;
        if (guess + 2 == high || page_start(file, guess + 2) > place) return guess + 1;
        low = guess + 2;
    }
    while (high - low > 1) {
        const uint32_t middle = low + (high - low) / 2;
        if (page_start(file, middle) <= place) low = middle; else high = middle;
    }
    return low;
}

/* If the page found last doesn't cover a place, takes the one found before that instead if it does, and else keeps the last one. */
static void change_page(int file, int table, uint32_t place) {
    FoundRun *found = &found_runs[file][table], *other = &other_runs[table];
    FoundRun last;
    if (!found->page_until || (place >= found->page_from && place < found->page_until)) return;
    last = *found;
    if (other_files[table] == file && place >= other->page_from && place < other->page_until) *found = *other;
    *other = last;
    other_files[table] = file;
}

/* Makes the page that covers a place the one found last. Mostly it is already. */
static void find_page(int file, int table, uint32_t place) {
    FoundRun *found = &found_runs[file][table];
    if (place >= found->page_from && place < found->page_until) return;
    if (place == found->page_until && place && found->page + 1 < places_of[file].after_pages[table]) {
        /* Going through the text in order: the next page begins right there, and only its end must be looked up. */
        const uint32_t until = found->page + 2 < places_of[file].after_pages[table] ? page_start(file, found->page + 2) : 0xFFFFFFFFul;
        if (until > place) {
            found->page_from = place;
            found->page_until = until;
            found->next_run = 0;
            ++found->page;
            return;
        }
    }
    found->page = search_page(file, table, place);
    found->page_from = page_start(file, found->page);
    found->page_until = found->page + 1 < places_of[file].after_pages[table] ? page_start(file, found->page + 1) : 0xFFFFFFFFul;
    if (!found->page_from) found->page_until = 0; /* It couldn't be read: text never begins at 0. */
    found->next_run = 0;
}

/* The length of the format at a place on a page. Word stores a positioned paragraph's format as 108 bytes but gives 102
   as its length. Electric Platen up to 0.3.0 left the last 6 out, so they only count if no other format begins there. */
static size_t stored_length(const uint8_t *page, size_t place) {
    const size_t length = page[place];
    unsigned run;
    if (length != POSITIONED_LENGTH || place + 1 + POSITIONED_SIZE > RUN_COUNT_PLACE) return length;
    for (run = 0; run < page[RUN_COUNT_PLACE]; ++run) {
        const size_t other = 4 + (size_t)number16(page + RUNS_START + 4 + RUN_SIZE * run);
        if (other > place && other < place + 1 + POSITIONED_SIZE) return length;
    }
    return POSITIONED_SIZE;
}

/* The number of the format that a run on a page of a file points to, or -1 if it is damaged. */
static int format_on_page(int file, uint32_t page_number, const uint8_t *page, unsigned run, int table) {
    const unsigned offset = number16(page + RUNS_START + 4 + RUN_SIZE * run);
    const size_t place = 4 + (size_t)offset;
    const uint32_t file_place = page_number * WORD_PAGE + place + 1;
    KnownFormat *known = &known_formats[((unsigned)place / 2 + (unsigned)page_number * 7u) % KNOWN_FORMATS];
    size_t length;
    int number;
    if (offset == 0xFFFF) return 0;
    if (place >= RUN_COUNT_PLACE) return -1;
    if (known->place == file_place && known->file == file && known->table == table) return (int)known->number;
    length = stored_length(page, place);
    if (place + 1 + length > RUN_COUNT_PLACE) return -1;
    number = format_number(table, page + place + 1, length);
    if (number >= 0) {
        known->place = file_place;
        known->number = (uint16_t)number;
        known->file = (uint8_t)file;
        known->table = (uint8_t)table;
    }
    return number;
}

/* Finds the run that covers a place on a page. Returns 0 if the page is damaged, or no run goes that far. */
static int find_run(int file, const uint8_t *page, int table, uint32_t place, FoundRun *found) {
    const unsigned count = page[RUN_COUNT_PLACE];
    unsigned run = 0;
    uint32_t start = number32(page);
    if (RUNS_START + count * RUN_SIZE > RUN_COUNT_PLACE) return 0;
    if (found->next_run && place >= found->until) {
        run = found->next_run; /* The runs up to there were looked at before. */
        start = found->until;
    }
    found->next_run = 0;
    for (; run < count; ++run) {
        const uint32_t end = number32(page + RUNS_START + RUN_SIZE * run);
        if (end <= start) return 0;
        if (place < end) {
            const int number = place < start ? -1 : format_on_page(file, found->page, page, run, table);
            found->from = start;
            found->until = end;
            found->format = (uint16_t)(number < 0 ? 0 : number);
            if (number >= 0) found->next_run = (uint8_t)(run + 1);
            return number >= 0;
        }
        start = end;
    }
    return 0;
}

unsigned stored_format(int file, int table, uint32_t place, uint32_t *from, uint32_t *until) {
    const FormatPlaces *places = &places_of[file];
    FoundRun *found = &found_runs[file][table];
    const uint8_t *page;
    size_t available;
    if (found->until > found->from && place >= found->from && place < found->until) {
        *from = found->from;
        *until = found->until;
        return found->format;
    }
    change_page(file, table, place);
    if (found->until > found->from && place >= found->from && place < found->until) {
        *from = found->from;
        *until = found->until;
        return found->format;
    }
    found->format = 0;
    if (places->first_page[table] < places->after_pages[table]) {
        find_page(file, table, place);
        page = store_view(file, found->page * WORD_PAGE, &available); /* Nothing else is read while it is looked at. */
        if (!page || available < WORD_PAGE || !find_run(file, page, table, place, found)) {
            /* Behind the text nothing needs to be stored. */
            if (place < places->text_end) has_damage = 1;
            if (found->until <= place || found->from > place) { found->from = place; found->until = place + 1; }
            found->format = 0;
            found->next_run = 0;
        }
    } else {
        found->from = place;
        found->until = place + 1;
        if (place < places->text_end) has_damage = 1;
        else if (!places->text_end) { found->from = 0; found->until = 0xFFFFFFFFul; } /* Plain text has no formats. */
    }
    *from = found->from;
    *until = found->until;
    return found->format;
}

/* Takes a page to go through. Returns 0 if it can't be read or is damaged. */
static int load_runs(StoredRuns *runs, uint32_t page) {
    size_t available;
    const uint8_t *bytes = page < places_of[runs->file].after_pages[runs->table] ? store_view(runs->file, page * WORD_PAGE, &available) : NULL;
    runs->run = runs->count = 0;
    if (!bytes || available < WORD_PAGE || RUNS_START + bytes[RUN_COUNT_PLACE] * RUN_SIZE > RUN_COUNT_PLACE) return 0;
    memcpy(runs->bytes, bytes, WORD_PAGE); /* Other pages are looked at in between. */
    runs->page = page;
    runs->count = bytes[RUN_COUNT_PLACE];
    return 1;
}

void runs_begin(StoredRuns *runs, int file, int table, uint32_t place, uint32_t limit) {
    uint32_t start;
    memset(runs, 0, sizeof *runs);
    runs->file = file;
    runs->table = table;
    runs->from = runs->until = place;
    runs->limit = limit;
    if (places_of[file].first_page[table] >= places_of[file].after_pages[table] || !load_runs(runs, search_page(file, table, place))) return;
    start = number32(runs->bytes);
    if (start > place) runs->count = 0;
    for (; runs->run < runs->count; ++runs->run) {
        const uint32_t end = number32(runs->bytes + RUNS_START + RUN_SIZE * runs->run);
        if (end <= start) runs->count = 0; /* Damaged: runs_next() then goes the usual way. */
        if (end > place) break;
        start = end;
    }
}

void runs_next(StoredRuns *runs) {
    uint32_t place = runs->until;
    unsigned last_offset = 0;
    int is_begun = 0;
    runs->from = place;
    for (;;) {
        const uint8_t *run;
        uint32_t end;
        unsigned offset;
        if (runs->run >= runs->count) {
            last_offset = 0; /* No format stands there. */
            if (!runs->page || !load_runs(runs, runs->page + 1) || !runs->count || number32(runs->bytes) != place) break;
        }
        run = runs->bytes + RUNS_START + RUN_SIZE * runs->run;
        end = number32(run);
        if (end <= place) break;
        if (is_begun && end > runs->limit) return;
        offset = number16(run + 4);
        if (offset != last_offset || !last_offset) {
            const int number = format_on_page(runs->file, runs->page, runs->bytes, runs->run, runs->table);
            if (number < 0) break;
            if (is_begun && (unsigned)number != runs->format) return;
            runs->format = (unsigned)number;
            last_offset = offset;
        }
        runs->until = place = end;
        ++runs->run;
        is_begun = 1;
    }
    /* Something is missing or wrong there. The usual way knows what to do. */
    runs->run = runs->count = 0;
    runs->page = 0;
    if (is_begun) return;
    {
        uint32_t from;
        runs->format = stored_format(runs->file, runs->table, place, &from, &runs->until);
    }
}

/* ---- Pages of pieces ---- */

/* Reads a block's pieces. Returns how many, 0 after a disk error. */
static size_t read_block(const Document *document, size_t block, Piece *pieces) {
    const size_t count = document->blocks[block].count;
    return store_read(SCRATCH, document->blocks[block].place, pieces, count * sizeof *pieces) ? count : 0;
}

/* The pieces found last. For each key many readers begin anew, but nearly always near the cursor. */
enum { FOUND_PIECES = 4 };
typedef struct {
    const PieceBlock *blocks; /* Whose piece it is, or NULL. */
    uint32_t start;           /* Where it begins in the text. */
    Piece piece;
    size_t block, number;     /* Where it stands in the list. */
} FoundPiece;
static FoundPiece found_pieces[FOUND_PIECES];
static unsigned next_found;   /* The one to be replaced next. */

/* Paragraph formats found last: they hold from one place to another within a paragraph. */
enum { KNOWN_PARAGRAPHS = 3 };
typedef struct {
    const PieceBlock *blocks; /* Whose paragraph it is, or NULL. */
    uint32_t from, until;
    unsigned format, last_format; /* The second is what the document's last paragraph had then. */
} KnownParagraph;
static KnownParagraph known_paragraphs[KNOWN_PARAGRAPHS];
static unsigned next_known;   /* The one to be replaced next. */

/* Called before any list of pieces changes or goes away. */
static void forget_found_pieces(void) {
    memset(found_pieces, 0, sizeof found_pieces);
    memset(known_paragraphs, 0, sizeof known_paragraphs);
}

/* Finds the block that holds a place, and where that block starts. The end of the text belongs to the last one. */
static size_t find_block(const Document *document, uint32_t place, uint32_t *start) {
    size_t block = document->near_block;
    *start = document->near_start;
    if (place < *start / 2) { block = 0; *start = 0; }
    while (place < *start) *start -= document->blocks[--block].length;
    while (block + 1 < document->block_count && place >= *start + document->blocks[block].length)
        *start += document->blocks[block++].length;
    return block;
}

/* 1 if a piece goes on where another ends, with the same formats, so that one can stand for both. */
static int goes_on(const Piece *first, const Piece *second) {
    return first->source == second->source && first->letters == second->letters && first->paragraphs == second->paragraphs &&
        first->place + first->length == second->place;
}

/* New pages of pieces being filled. */
struct BlockWriter {
    PieceBlock *blocks;
    size_t count, room;
    Piece pieces[STORE_PAGE / sizeof(Piece)];
    size_t waiting;       /* How many of `pieces` aren't in a page yet. */
    uint32_t length;      /* Of their text. */
    uint32_t added;       /* Of the text in the new pieces that weren't in the document. */
    uint16_t files;       /* A bit for each file these come from. */
    int failed;
};

/* Puts the waiting pieces in a new page. */
static void end_block(BlockWriter *writer) {
    PieceBlock *block;
    if (!writer->waiting || writer->failed) return;
    if (!memory_grow((void **)&writer->blocks, &writer->room, writer->count + 1, sizeof *writer->blocks)) { writer->failed = 1; return; }
    block = &writer->blocks[writer->count];
    block->place = store_new_page();
    if (block->place == NO_ROOM) { writer->failed = 1; return; }
    block->count = (uint16_t)writer->waiting;
    block->length = writer->length;
    ++writer->count;
    if (!store_write(block->place, writer->pieces, writer->waiting * sizeof(Piece))) writer->failed = 1;
    writer->waiting = 0;
    writer->length = 0;
}

/* Adds one piece, joined to the one before it if it goes on there. */
static void add_piece(BlockWriter *writer, const Piece *piece) {
    if (!piece->length) return;
    if (writer->waiting && goes_on(&writer->pieces[writer->waiting - 1], piece)) writer->pieces[writer->waiting - 1].length += piece->length;
    else {
        if (writer->waiting == PIECES_PER_PAGE) end_block(writer);
        if (writer->failed) return;
        writer->pieces[writer->waiting++] = *piece;
    }
    writer->length += piece->length;
}

/* Adds the pieces of a block, but only the text before `end` or the text from `begin` on, both counted from its start. */
static int add_block_part(BlockWriter *writer, const Document *document, size_t block, uint32_t begin, uint32_t end) {
    Piece pieces[STORE_PAGE / sizeof(Piece)];
    const size_t count = read_block(document, block, pieces);
    size_t number;
    uint32_t start = 0;
    if (count != document->blocks[block].count) return 0;
    for (number = 0; number < count; ++number) {
        Piece piece = pieces[number];
        const uint32_t piece_end = start + piece.length;
        const uint32_t low = start > begin ? start : begin, high = piece_end < end ? piece_end : end;
        if (low < high) {
            piece.place += low - start;
            piece.length = high - low;
            add_piece(writer, &piece);
        }
        start = piece_end;
    }
    return 1;
}

/* Keeps the file of a piece open for the document. */
static void keep_file(Document *document, unsigned source) {
    if (source == SCRATCH || (document->files >> source & 1)) return;
    document->files |= (uint16_t)(1u << source);
    store_use_file((int)source);
}

/* Puts new blocks in the place of old ones. Returns 0 if there is no memory. */
static int replace_blocks(Document *document, size_t first, size_t removed, const PieceBlock *fresh, size_t added) {
    const size_t behind = document->block_count - first - removed;
    size_t number;
    if (added > removed && !memory_grow((void **)&document->blocks, &document->block_room,
                                        document->block_count + added - removed, sizeof *document->blocks)) return 0;
    for (number = 0; number < removed; ++number) store_free_page(document->blocks[first + number].place);
    memmove(document->blocks + first + added, document->blocks + first + removed, behind * sizeof *document->blocks);
    if (added) memcpy(document->blocks + first, fresh, added * sizeof *fresh);
    document->block_count = document->block_count - removed + added;
    return 1;
}

int pieces_add(BlockWriter *writer, const Piece *piece) {
    if (!piece->length) return 1;
    add_piece(writer, piece);
    writer->added += piece->length;
    writer->files |= (uint16_t)(1u << piece->source);
    return !writer->failed;
}

/* Adds all pieces of a source. Returns 0 if they can't be read. */
static int add_source(BlockWriter *writer, const PieceSource *source) {
    Piece piece;
    uint32_t number;
    size_t count;
    for (count = 0; count < source->first_count; ++count) pieces_add(writer, source->first + count);
    for (number = 0; number < source->list.count && !writer->failed; ++number) {
        if (!store_read(SCRATCH, source->list.place + number * (uint32_t)sizeof piece, &piece, sizeof piece)) return 0;
        pieces_add(writer, &piece);
    }
    if (source->fill && !source->fill(source->context, writer)) return 0;
    pieces_add(writer, &source->last);
    return 1;
}

/* Finds the piece that holds a place, or NULL behind the end or after a disk error. */
static FoundPiece *find_piece(const Document *document, uint32_t place) {
    Piece pieces[STORE_PAGE / sizeof(Piece)];
    FoundPiece *found;
    uint32_t start;
    size_t block, number, count;
    if (place >= document->length) return NULL;
    for (found = found_pieces; found < found_pieces + FOUND_PIECES; ++found)
        if (found->blocks == document->blocks && place >= found->start && place - found->start < found->piece.length) return found;
    block = find_block(document, place, &start);
    count = read_block(document, block, pieces);
    for (number = 0; number < count; ++number) {
        if (place - start >= pieces[number].length) { start += pieces[number].length; continue; }
        found = &found_pieces[next_found];
        next_found = (next_found + 1) % FOUND_PIECES;
        found->blocks = document->blocks;
        found->start = start;
        found->piece = pieces[number];
        found->block = block;
        found->number = number;
        return found;
    }
    return NULL;
}

/* The usual case while typing: a letter that goes on where the piece before it ends. Only that piece gets longer, and all that is known
   about the text stays right. Returns 0, with nothing changed, if it isn't that. */
static int grow_piece(Document *document, uint32_t from, uint32_t to, const PieceSource *source) {
    const Piece *letter = source->first;
    FoundPiece *found, *other;
    KnownParagraph *known;
    Piece longer;
    uint8_t bytes[2];
    if (!from || from != to || source->first_count != 1 || source->list.count || source->last.length || letter->length != 1 ||
        letter->source != SCRATCH || !letter->place) return 0;
    found = find_piece(document, from - 1);
    if (!found || found->start + found->piece.length != from || !goes_on(&found->piece, letter)) return 0;
    /* A paragraph's mark, or a letter behind one, starts or ends something. */
    if (!store_read(SCRATCH, letter->place - 1, bytes, 2) || bytes[0] < ' ' || bytes[1] < ' ') return 0;
    longer = found->piece;
    ++longer.length;
    if (!store_write(document->blocks[found->block].place + (uint32_t)(found->number * sizeof longer), &longer, sizeof longer)) return 0;
    ++document->blocks[found->block].length;
    ++document->length;
    if (document->near_block > found->block) ++document->near_start;
    for (other = found_pieces; other < found_pieces + FOUND_PIECES; ++other)
        if (other->blocks == document->blocks && other->start >= from) ++other->start;
    found->piece = longer;
    for (known = known_paragraphs; known < known_paragraphs + KNOWN_PARAGRAPHS; ++known) {
        if (known->blocks != document->blocks) continue;
        if (known->from >= from) ++known->from; /* The letter itself can't belong to what follows. */
        if (known->until >= from) ++known->until;
    }
    return 1;
}

int pieces_put(Document *document, uint32_t from, uint32_t to, const PieceSource *source) {
    BlockWriter writer;
    uint32_t first_start = 0, last_start = 0;
    size_t first = 0, last = 0, number, removed = 0;
    int done = 1, file;
    if (grow_piece(document, from, to, source)) return 1;
    forget_found_pieces();
    memset(&writer, 0, sizeof writer);
    if (document->block_count) {
        first = find_block(document, from, &first_start);
        last = find_block(document, to, &last_start);
        removed = last - first + 1;
        done = add_block_part(&writer, document, first, 0, from - first_start);
    }
    done = done && add_source(&writer, source);
    if (document->block_count && done) done = add_block_part(&writer, document, last, to - last_start, 0xFFFFFFFFul);
    if (source->fill) forget_found_pieces(); /* It has read the old text meanwhile. */
    if (done && removed == 1 && !writer.count && writer.waiting) {
        /* Everything still fits in the page: the common case when typing. */
        PieceBlock *block = &document->blocks[first];
        done = !writer.failed && store_write(block->place, writer.pieces, writer.waiting * sizeof(Piece));
        if (done) {
            block->count = (uint16_t)writer.waiting;
            block->length = writer.length;
        }
    } else {
        end_block(&writer);
        done = done && !writer.failed && replace_blocks(document, first, removed, writer.blocks, writer.count);
        if (!done) for (number = 0; number < writer.count; ++number) store_free_page(writer.blocks[number].place);
    }
    memory_free(writer.blocks);
    if (!done) return 0;
    document->length = document->length - (to - from) + writer.added;
    document->near_block = first < document->block_count ? first : 0;
    document->near_start = first < document->block_count ? first_start : 0;
    for (file = 1; file < MOST_FILES; ++file) if (writer.files >> file & 1) keep_file(document, (unsigned)file);
    return 1;
}

int pieces_replace(Document *document, uint32_t from, uint32_t to, const Piece *pieces, size_t count) {
    PieceSource source;
    memset(&source, 0, sizeof source);
    source.first = pieces;
    source.first_count = count;
    return pieces_put(document, from, to, &source);
}

int pieces_between(const Document *document, uint32_t from, uint32_t to, int (*take)(void *context, const Piece *piece), void *context) {
    Piece pieces[STORE_PAGE / sizeof(Piece)];
    uint32_t start;
    size_t block, number;
    if (from >= to) return 1;
    for (block = find_block(document, from, &start); block < document->block_count && start < to; ++block) {
        const size_t count = read_block(document, block, pieces);
        if (!count) return 0;
        for (number = 0; number < count && start < to; ++number) {
            Piece piece = pieces[number];
            const uint32_t end = start + piece.length;
            const uint32_t low = start > from ? start : from, high = end < to ? end : to;
            if (low < high) {
                piece.place += low - start;
                piece.length = high - low;
                if (!take(context, &piece)) return 0;
            }
            start = end;
        }
    }
    return 1;
}

/* ---- The document ---- */

int document_begin(Document *document) {
    memset(document, 0, sizeof *document);
    document->code_page = 437;
    return 1;
}

void document_free(Document *document) {
    size_t number;
    int file;
    for (number = 0; number < document->block_count; ++number) store_free_page(document->blocks[number].place);
    for (file = 1; file < MOST_FILES; ++file) if (document->files >> file & 1) store_release_file(file);
    forget_found_pieces();
    memory_free(document->blocks);
    memory_free(document->links);
    memory_free(document->summary);
    memset(document, 0, sizeof *document);
}

size_t first_link_from(const Document *document, uint32_t place) {
    size_t low = 0, high = document->link_count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        if (document->links[middle].place < place) low = middle + 1; else high = middle;
    }
    return low;
}

int document_has_notes(const Document *document) {
    size_t number;
    for (number = 0; number < document->link_count; ++number) if (document->links[number].kind == NOTE_TEXT) return 1;
    return 0;
}

int document_add_link(Document *document, Link link) {
    size_t slot;
    if (!memory_grow((void **)&document->links, &document->link_room, document->link_count + 1, sizeof *document->links)) return 0;
    slot = link.place == 0xFFFFFFFFul ? document->link_count : first_link_from(document, link.place + 1);
    memmove(document->links + slot + 1, document->links + slot, (document->link_count - slot) * sizeof link);
    document->links[slot] = link;
    ++document->link_count;
    document->section_ends += link.kind == SECTION_END;
    return 1;
}

/* ---- Reading ---- */

void reader_begin(TextReader *reader, const Document *document, uint32_t place) {
    memset(reader, 0, sizeof *reader);
    reader->document = document;
    reader->bytes_from = place;
}

/* Goes to the piece that holds a place. Returns 0 behind the end or after a disk error. */
static int go_to(TextReader *reader, uint32_t place) {
    const FoundPiece *found;
    if (reader->piece.length && place >= reader->piece_start && place - reader->piece_start < reader->piece.length) return 1;
    found = find_piece(reader->document, place);
    if (!found) return 0;
    reader->piece = found->piece;
    reader->piece_start = found->start;
    reader->block = found->block;
    reader->number = found->number;
    return 1;
}

size_t text_copy(TextReader *reader, uint32_t place, uint8_t *bytes, size_t length) {
    size_t available;
    const uint8_t *view;
    uint32_t offset;
    if (!go_to(reader, place)) return 0;
    offset = place - reader->piece_start;
    view = store_view((int)reader->piece.source, reader->piece.place + offset, &available);
    if (!view) return 0;
    if (available > reader->piece.length - offset) available = (size_t)(reader->piece.length - offset);
    if (available > length) available = length;
    memcpy(bytes, view, available);
    return available;
}

int text_byte(TextReader *reader, uint32_t place) {
    /* A place before the first byte becomes a very large number here. */
    if (place - reader->bytes_from >= reader->byte_count || reader->emptied != store_emptied) {
        uint32_t offset, before;
        size_t available;
        reader->byte_count = 0;
        if (!go_to(reader, place)) return -1;
        /* All of the page that belongs to the piece, since the next place can be on either side. */
        offset = place - reader->piece_start;
        before = (reader->piece.place + offset) % STORE_PAGE;
        if (before > offset) before = offset;
        offset -= before;
        reader->bytes = store_view((int)reader->piece.source, reader->piece.place + offset, &available);
        if (!reader->bytes) return -1;
        reader->emptied = store_emptied; /* Only now, since finding it can have emptied another page. */
        if (available > reader->piece.length - offset) available = (size_t)(reader->piece.length - offset);
        reader->bytes_from = reader->piece_start + offset;
        reader->byte_count = available;
        if (place - reader->bytes_from >= available) { reader->byte_count = 0; return -1; } /* The file became shorter. */
    }
    return reader->bytes[(unsigned)(place - reader->bytes_from)];
}

const uint8_t *text_run(TextReader *reader, uint32_t place, unsigned *count) {
    unsigned first;
    if (text_byte(reader, place) < 0) return NULL;
    first = (unsigned)(place - reader->bytes_from);
    *count = (unsigned)reader->byte_count - first;
    return reader->bytes + first;
}

/* Finds the format of a place and the stretch of the text it holds for. */
static unsigned look_up_format(TextReader *reader, int table, uint32_t place, uint32_t *from, uint32_t *until) {
    const Piece *piece = &reader->piece;
    const unsigned number = table == LETTER_FORMATS ? piece->letters : piece->paragraphs;
    uint32_t file_from, file_until;
    int format;
    *from = reader->piece_start;
    *until = reader->piece_start + piece->length;
    if (piece->source == SCRATCH) return number;
    format = (int)stored_format((int)piece->source, table, piece->place + (place - reader->piece_start), &file_from, &file_until);
    if (file_from > piece->place) *from += file_from - piece->place;
    if (file_until < piece->place + piece->length) *until = reader->piece_start + (file_until - piece->place);
    format = format_changed(table, (unsigned)format, number, NULL);
    return format < 0 ? 0 : (unsigned)format;
}

unsigned letter_format_at(TextReader *reader, uint32_t place, uint32_t *until) {
    if (place < reader->letters_from || place >= reader->letters_until) {
        if (!go_to(reader, place)) {
            if (until) *until = place + 1;
            return 0;
        }
        reader->letter_format = (uint16_t)look_up_format(reader, LETTER_FORMATS, place, &reader->letters_from, &reader->letters_until);
    }
    if (until) *until = reader->letters_until;
    return reader->letter_format;
}

unsigned paragraph_format_at(TextReader *reader, uint32_t place, uint32_t *until) {
    if (place < reader->paragraphs_from || place >= reader->paragraphs_until) {
        if (!go_to(reader, place)) {
            if (until) *until = place + 1;
            return reader->document->last_paragraph_format;
        }
        reader->paragraph_format = (uint16_t)look_up_format(reader, PARAGRAPH_FORMATS, place, &reader->paragraphs_from, &reader->paragraphs_until);
    }
    if (until) *until = reader->paragraphs_until;
    return reader->paragraph_format;
}

/* ---- Paragraphs ---- */

/* 1 if a paragraph ends with the byte just before a place. */
static int is_behind_mark(TextReader *reader, uint32_t place) {
    const int byte = text_byte(reader, place - 1);
    return byte == LETTER_BREAK || (byte == LETTER_LF && place > 1 && text_byte(reader, place - 2) == LETTER_CR);
}

int starts_paragraph(TextReader *reader, uint32_t place) { return !place || is_behind_mark(reader, place); }

/* The last LF or break before a place, looked for a page at a time and hardly further back than `lowest`. NO_ROOM if there is none. */
static uint32_t byte_before(TextReader *reader, uint32_t place, uint32_t lowest) {
    while (place > lowest && go_to(reader, place - 1)) {
        const Piece *piece = &reader->piece;
        const uint32_t last = piece->place + (place - 1 - reader->piece_start);
        uint32_t low = last - last % STORE_PAGE;
        size_t available;
        unsigned count;
        const uint8_t *view;
        if (low < piece->place) low = piece->place;
        view = store_view((int)piece->source, low, &available);
        if (!view) return NO_ROOM;
        count = scan_back_to_mark(view, (unsigned)(last - low) + 1);
        if (count) return reader->piece_start + (low - piece->place) + (uint32_t)count - 1;
        place = reader->piece_start + (low - piece->place);
    }
    return NO_ROOM;
}

/* The next LF or break from a place on, in the same way, or the end of the text. */
static uint32_t byte_from(TextReader *reader, uint32_t place) {
    while (go_to(reader, place)) {
        const uint32_t offset = place - reader->piece_start;
        size_t available;
        unsigned count;
        const uint8_t *view = store_view((int)reader->piece.source, reader->piece.place + offset, &available);
        if (!view) break;
        if (available > reader->piece.length - offset) available = (size_t)(reader->piece.length - offset);
        count = scan_to_mark(view, (unsigned)available);
        if (count < available) return place + count;
        place += (uint32_t)available;
    }
    return reader->document->length;
}

/* Finds the paragraph around a place, unless it is the one found last. */
static void find_paragraph(TextReader *reader, uint32_t place) {
    const uint32_t length = reader->document->length;
    uint32_t mark;
    if (reader->found_next > reader->found_start && place >= reader->found_start && place < reader->found_next) return;
    /* The end of the text follows the last paragraph, but starts another one only behind a mark. */
    if (reader->found_next != place || !reader->found_next || (place == length && !is_behind_mark(reader, place))) {
        for (mark = byte_before(reader, place, 0); mark != NO_ROOM && !is_behind_mark(reader, mark + 1); mark = byte_before(reader, mark, 0)) {}
        reader->found_start = mark == NO_ROOM ? 0 : mark + 1;
    } else reader->found_start = place; /* The next one in order; no need to look back. */
    for (mark = byte_from(reader, place); mark < length && !is_behind_mark(reader, mark + 1); mark = byte_from(reader, mark + 1)) {}
    reader->found_next = mark < length ? mark + 1 : length;
}

uint32_t paragraph_start(TextReader *reader, uint32_t place) {
    if (!place || (place < reader->document->length && is_behind_mark(reader, place))) return place; /* Its end needn't be looked for. */
    find_paragraph(reader, place);
    return reader->found_start;
}

uint32_t paragraph_start_near(TextReader *reader, uint32_t place, uint32_t most) {
    const uint32_t lowest = place > most ? place - most : 0;
    uint32_t mark;
    if (reader->found_next > reader->found_start && place >= reader->found_start && place < reader->found_next)
        return reader->found_start >= lowest ? reader->found_start : 0xFFFFFFFFul;
    for (mark = byte_before(reader, place, lowest); mark != NO_ROOM && !is_behind_mark(reader, mark + 1); mark = byte_before(reader, mark, lowest)) {}
    if (mark != NO_ROOM && mark + 1 >= lowest) return mark + 1;
    return lowest ? 0xFFFFFFFFul : 0;
}

uint32_t paragraph_next(TextReader *reader, uint32_t place) {
    find_paragraph(reader, place);
    return reader->found_next;
}

uint32_t paragraph_end(TextReader *reader, uint32_t place) {
    const uint32_t next = paragraph_next(reader, place), start = reader->found_start;
    if (next == start || !is_behind_mark(reader, next)) return next;
    return next - (text_byte(reader, next - 1) == LETTER_BREAK ? 1 : 2);
}

/* Looks for a paragraph's mark in the piece around a place. Returns 1 if it is there, 0 if not, -1 if that would take
   reading a file's text. If the answer isn't 0, `*format` is the paragraph's format if the mark is there. */
static int find_mark(TextReader *reader, uint32_t place, unsigned *format) {
    const Piece piece = reader->piece;
    const uint32_t start = reader->piece_start;
    uint32_t from, until;
    if (piece.source == SCRATCH) {
        while (place < start + piece.length) {
            unsigned count, before;
            const uint8_t *bytes = text_run(reader, place, &count);
            if (!bytes) return -1;
            before = scan_to_mark(bytes, count);
            place += before;
            if (before == count) continue; /* The bytes at hand can go on into the next piece, which the loop then ends. */
            if (place >= start + piece.length) break;
            if (is_behind_mark(reader, ++place)) { *format = piece.paragraphs; return 1; }
        }
        return 0;
    }
    /* In a Word file a stretch of one paragraph format always ends with a paragraph. */
    *format = paragraph_format_at(reader, place, NULL);
    if (reader->paragraphs_until >= start + piece.length) { /* If not, it surely ends in this piece. */
        stored_format((int)piece.source, PARAGRAPH_FORMATS, piece.place + (place - start), &from, &until);
        if (until > piece.place + piece.length) return -1;
    }
    /* This file-format stretch ends with its paragraph mark and has one format throughout. */
    reader->format_from = place;
    reader->format_until = reader->paragraphs_until;
    reader->found_format = *format;
    return 1;
}

/* Finds a paragraph's format without reading its text, which can be very long. All pieces that may have its mark must
   agree. Returns -1 if they don't, or if there are too many. */
static int format_from_pieces(TextReader *reader, uint32_t place) {
    enum { MOST_PIECES = 100 };
    int count, possible = -1;
    for (count = 0; count < MOST_PIECES; ++count) {
        unsigned format = 0;
        int found = 1;
        if (go_to(reader, place)) found = find_mark(reader, place, &format);
        else if (place >= reader->document->length) format = reader->document->last_paragraph_format;
        else return -1;
        if (found && possible >= 0 && (unsigned)possible != format) return -1;
        if (found == 1) return (int)format;
        if (found) possible = (int)format;
        if (!go_to(reader, place)) return -1;
        place = reader->piece_start + reader->piece.length;
    }
    return -1;
}

/* Reuses a proven paragraph-format stretch until reader_begin forgets the document state. */
unsigned format_of_paragraph(TextReader *reader, uint32_t place) {
    const Document *document = reader->document;
    KnownParagraph *known;
    int quick;
    uint32_t next, end;
    if (place >= reader->format_from && place < reader->format_until) return reader->found_format;
    for (known = known_paragraphs; known < known_paragraphs + KNOWN_PARAGRAPHS; ++known)
        if (known->blocks == document->blocks && place >= known->from && place < known->until && known->last_format == document->last_paragraph_format) return known->format;
    quick = format_from_pieces(reader, place);
    if (quick >= 0 && document->blocks) {
        known = &known_paragraphs[next_known];
        next_known = (next_known + 1) % KNOWN_PARAGRAPHS;
        known->blocks = document->blocks;
        known->from = place;
        known->until = place + 1;
        known->format = (unsigned)quick;
        known->last_format = document->last_paragraph_format;
    }
    if (quick >= 0) return (unsigned)quick;
    next = paragraph_next(reader, place);
    end = paragraph_end(reader, place);
    reader->found_format = end == next ? reader->document->last_paragraph_format : paragraph_format_at(reader, next - 1, NULL);
    reader->format_from = reader->found_start;
    reader->format_until = next;
    return reader->found_format;
}

unsigned format_of_paragraphs(TextReader *reader, uint32_t place, uint32_t *until) {
    int format;
    if (place < reader->format_from || place >= reader->format_until) {
        format = format_from_pieces(reader, place);
        if (format < 0) format = (int)format_of_paragraph(reader, place);
    } else format = (int)reader->found_format;
    *until = place >= reader->format_from && place < reader->format_until ? reader->format_until : paragraph_next(reader, place);
    return (unsigned)format;
}
