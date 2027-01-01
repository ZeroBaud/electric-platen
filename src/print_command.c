/* File > Print: the box that asks what to print, and the printing: to a printer port, a printer of Linux or Windows or a file, with the chosen printer's own codes if its
   description has any, or else as plain text for any printer. On DOS this always stays in memory, because its functions are asked for every byte. */
#include "print_command.h"
#include "box.h"
#include "code_pages.h"
#include "file_box.h"
#include "files.h"
#include "folder.h"
#include "layout_view.h"
#include "memory.h"
#include "port.h"
#include "printer.h"
#include "progress.h"
#include "queue_print.h"
#include "serial_box.h"
#include "settings.h"
#include "store.h"
#include "text_pages.h"
#include "view_settings.h"
#include <string.h>

enum { WHERE, COPIES, PAGES, FROM, TO, LETTERS, LOOKS, FIELDS };
enum { ALL_PAGES, THIS_PAGE, SOME_PAGES };
static const char *const page_choices[] = {"All", "This page", "From ... to", NULL};
static const char *const letter_choices[] = {"Plain ASCII", "IBM PC", NULL};
static const char *const look_choices[] = {"Left out", "By backspace", NULL};
static const char *const port_names[MOST_PORTS] = {"LPT1", "LPT2", "LPT3", "COM1", "COM2", "COM3", "COM4"};
static const char *const serial_button[] = {"&Serial Port...", NULL};
static const char a_file[] = "File";

/* What is sent to a port now. */
static struct {
    int port;
    int is_stopped;
    uint32_t count; /* Bytes that the printer took. */
    unsigned pages_before; /* Of the copies that are done. */
    int is_code;           /* 1 while the bytes are parts of a printer's code. */
    int rest_count;        /* If the user stopped in the middle of one: what is still to be sent of it. */
    uint8_t rest[MOST_CODE_BYTES];
} sending;

typedef struct {
    BoxField fields[FIELDS];
    BoxExtras extras;
    const Backdrop *backdrop; /* While the box is open. */
    TextWishes wishes;
    PrinterCodes codes;
    int has_fonts;          /* 1 if the chosen printer's letters have widths, as those of a PDF file: a printer of Linux or Windows then gets drawn pages. */
    int has_codes;          /* 1 if the chosen printer has some: then nothing needs to be asked about letters and looks. */
    char title[PRINTER_NAME_ROOM + 32]; /* Says at the bottom of the box how it will print. */
    const char *ports[MOST_PORTS + 2]; /* The ports that this PC has, a file, and NULL. */
    const char *const *places; /* These, or the printers of Linux or Windows and a file. */
    int first;              /* The first field that is shown: without ports, where to and how many needn't be asked. */
    int port;               /* -1 for a file, and for a printer of Linux or Windows: */
    int queue;              /* then this is more than 0. */
    const char *problem;    /* What went wrong there, or NULL. */
    unsigned copies;
    char path[PATH_ROOM];
} PrintDraft;

/* Lets only the digits of a page's number be typed. */
static int is_page_number(int field, const char *value) {
    (void)field;
    if (strlen(value) > 5) return 0;
    for (; *value; ++value) if (*value < '0' || *value > '9') return 0;
    return 1;
}

/* Reads a page's number, or 0. */
static uint32_t read_page(const char *value) {
    uint32_t number = 0;
    for (; *value; ++value) number = number * 10 + (uint32_t)(*value - '0');
    return number;
}

/* The number of a port by its name, or -1 for anything else. */
static int find_port(const char *name) {
    int port = MOST_PORTS - 1;
    while (port >= 0 && strcmp(name, port_names[port])) --port;
    return port;
}

/* 1 if the pages will be drawn with real fonts: on the chosen printer of Linux or Windows, unless it has codes of its own or takes only plain text. */
static int is_drawn(const PrintDraft *draft) { return !draft->has_codes && draft->has_fonts && queue_find(draft->fields[WHERE].value) > 0; }

/* Says at the bottom of the box how it will print, and shows the letters and looks only where they matter: for plain text. */
static void describe_printing(PrintDraft *draft) {
    strcpy(draft->title, "Prints only the words: no fonts, shading or pictures.");
    if (is_drawn(draft)) strcpy(draft->title, "Prints with fonts, shading and pictures.");
    if (draft->has_codes) { strcpy(draft->title, "Prints with the fonts of "); strcat(draft->title, printer_name()); strcat(draft->title, "."); }
    draft->extras.hidden = draft->has_codes || is_drawn(draft) ? FIELDS - LETTERS : 0;
}

/* Who types a page wants only some of them; who chooses all or this one doesn't. Public, like the next one, for box.c. */
void print_box_changed(void *context, BoxField *shown, int field) {
    PrintDraft *draft = context;
    BoxField *fields = draft->fields;
    (void)shown;
    field += draft->first;
    if ((field == FROM || field == TO) && *fields[field].value) strcpy(fields[PAGES].value, page_choices[SOME_PAGES]);
    if (field == WHERE) describe_printing(draft);
    if (field == PAGES && strcmp(fields[PAGES].value, page_choices[SOME_PAGES])) *fields[FROM].value = *fields[TO].value = 0;
}

/* The button for the settings of the serial port that is chosen above. Public, like the two around it. */
const char *print_box_button(void *context, BoxField *shown, int number) {
    PrintDraft *draft = context;
    const int port = find_port(draft->fields[WHERE].value);
    (void)shown; (void)number;
    if (port < FIRST_SERIAL) return "Choose a COM port at Where to first.";
    serial_box(draft->backdrop, port, port_names[port]);
    draft->backdrop->draw(draft->backdrop->context);
    return NULL;
}

/* Reads the box. Returns what is wrong, or NULL. */
const char *print_box_accept(void *context, BoxField *shown) {
    PrintDraft *draft = context;
    const BoxField *fields = draft->fields;
    const uint32_t from = read_page(fields[FROM].value), to = read_page(fields[TO].value);
    (void)shown;
    draft->port = find_port(fields[WHERE].value);
    draft->queue = queue_find(fields[WHERE].value);
    draft->copies = (unsigned)read_page(fields[COPIES].value);
    if (!draft->copies || draft->copies > 99) return "Type how many copies, from 1 to 99.";
    if (draft->port < 0 && draft->queue < 0 && draft->copies > 1) return "A file holds one copy.";
    draft->wishes.first = draft->wishes.last = 0;
    draft->wishes.is_one_place = !strcmp(fields[PAGES].value, page_choices[THIS_PAGE]);
    if (!strcmp(fields[PAGES].value, page_choices[SOME_PAGES])) {
        if (!from && !to) return "Type the first page, the last page or both.";
        if (from > 60000ul || to > 60000ul) return "There can't be that many pages.";
        if (to && from > to) return "The first page comes after the last one.";
        draft->wishes.first = (unsigned)from;
        draft->wishes.last = (unsigned)to;
    }
    draft->wishes.has_pc_letters = !strcmp(fields[LETTERS].value, letter_choices[1]);
    draft->wishes.has_backspaces = !strcmp(fields[LOOKS].value, look_choices[1]);
    return is_drawn(draft) ? queue_wants_bytes(fields[WHERE].value) : NULL;
}

/* Prepares a field of the box. */
static void set_field(BoxField *field, const char *label, const char *const *choices, const char *value) {
    field->label = label;
    field->kind = choices ? FIELD_CHOICE : FIELD_TEXT;
    field->choices = choices;
    field->drops_list = choices != NULL;
    strcpy(field->value, value);
    if (!choices) { field->allowed = is_page_number; field->text_limit = 5; }
}

/* Reads a choice from ep.ini that is one of a list. Otherwise takes the first of them. */
static void read_choice(const char *name, const char *const *choices, char *value, size_t room) {
    int number;
    if (settings_read(name, value, room)) for (number = 0; choices[number]; ++number) if (!strcmp(choices[number], value)) return;
    strcpy(value, choices[0]);
}

/* Remembers where to print and what the printer can do, for the next time. A failure doesn't matter for printing. */
static void remember_choices(const PrintDraft *draft) {
    settings_hold();
    if (!draft->first && draft->fields[WHERE].changed) settings_write("print_to", draft->fields[WHERE].value);
    if (draft->fields[LETTERS].changed) settings_write("print_letters", draft->fields[LETTERS].value);
    if (draft->fields[LOOKS].changed) settings_write("print_bold_underline", draft->fields[LOOKS].value);
    settings_release();
}

/* Asks what to print. Returns 0 if the user left. */
static int ask_what(Window *window, PrintDraft *draft) {
    const Backdrop backdrop = window_backdrop(window);
    char value[24];
    int done, port, count = 0;
    draft->places = queue_places(a_file);
    if (draft->places) count = 1;
    else {
        for (port = 0; port < MOST_PORTS; ++port) if (port_exists(port)) draft->ports[count++] = port_names[port];
        draft->ports[count] = a_file;
        draft->places = draft->ports;
    }
    draft->first = count ? 0 : PAGES;
    read_choice("print_to", draft->places, draft->path, sizeof draft->fields[WHERE].value); /* Nothing else needs that room yet. */
    set_field(&draft->fields[WHERE], "&Where to", draft->places, draft->path);
    set_field(&draft->fields[COPIES], "&Number of copies", NULL, "1");
    draft->fields[COPIES].text_limit = 2;
    set_field(&draft->fields[PAGES], "&Pages", page_choices, page_choices[ALL_PAGES]);
    set_field(&draft->fields[FROM], "&From", NULL, "");
    set_field(&draft->fields[TO], "&To", NULL, "");
    read_choice("print_letters", letter_choices, value, sizeof value);
    set_field(&draft->fields[LETTERS], "&Letters", letter_choices, value);
    read_choice("print_bold_underline", look_choices, value, sizeof value);
    set_field(&draft->fields[LOOKS], "&Bold and underline", look_choices, value);
    if (draft->places != draft->ports) {
        draft->fields[WHERE].width = 26; /* Such printers have long names. */
        if (draft->has_fonts) draft->fields[LETTERS].heading = "Plain text in a file";
    }
    draft->extras.context = draft;
    draft->extras.changed = print_box_changed;
    draft->extras.accept = print_box_accept;
    draft->backdrop = &backdrop;
    for (port = FIRST_SERIAL; port < MOST_PORTS; ++port) if (port_exists(port)) {
        draft->extras.buttons = serial_button;
        draft->extras.count = 1;
        draft->extras.button = print_box_button;
    }
    describe_printing(draft);
    done = box_form(&backdrop, count ? "Print" : "Print to a File", draft->fields + draft->first, FIELDS - draft->first, draft->title, &draft->extras);
    if (done) remember_choices(draft);
    redraw_all(window);
    return done;
}

/* Proposes the document's name with another ending. */
static void propose_name(const Window *window, char *path) {
    char *name, *ending;
    strcpy(path, window->path);
    if (!*path) return;
    name = path + (file_name(path) - path);
    ending = strrchr(name, '.');
    if (ending && ending != name) *ending = 0;
    if (strlen(path) + 5 < PATH_ROOM) strcat(path, ".PRN");
    else *path = 0;
}

/* Lets the user choose the file, but never the document itself. */
static int choose_file(Window *window, char *path) {
    const Backdrop backdrop = window_backdrop(window);
    char present[PATH_ROOM];
    int is_text = 0, done;
    propose_name(window, path);
    done = file_box(&backdrop, BOX_PRINT_FILE, path, &is_text);
    redraw_all(window);
    if (!done) return 0;
    if (*window->path && folder_join("", window->path, present, sizeof present) && same_path(path, present)) {
        show_problem(window, "Print", "That is the document itself. Please choose another name.");
        return 0;
    }
    return may_replace(window, path, "Print");
}

/* What a printer's state means to the user. */
static const char *describe_state(int port, int state) {
    switch (state) {
    case PORT_HELD: return "The printer asked to wait (XOFF).";
    case PORT_NO_PAPER: return "The printer is out of paper.";
    case PORT_OFF_LINE: return port < FIRST_SERIAL ? "The printer is off or off line." : "The printer is off, or its cable is silent.";
    case PORT_TROUBLE: return "The printer reports an error.";
    default: return "The printer is busy.";
    }
}

/* Looks at the printer before anything is sent, so that trying again can't print anything twice. Returns 0 if the user gave up. */
static int printer_answers(Window *window, int port) {
    static const char *const buttons[] = {"&Try Again", "&Cancel", NULL}, *const held_buttons[] = {"&Try Again", "Send &Anyway", "&Cancel", NULL};
    int state, pressed;
    while ((state = port_state(port)) != PORT_READY) {
        char text[128];
        strcpy(text, describe_state(port, state));
        strcat(text, state == PORT_NO_PAPER ? "\nOr there is no printer at " : "\nIt is wanted at ");
        strcat(text, port_names[port]);
        strcat(text, ". Nothing was sent yet.");
        pressed = show_box(window, "Print", text, state == PORT_HELD ? held_buttons : buttons, 0);
        if (state == PORT_HELD && pressed == 1) port_forget_wait(port);
        else if (pressed != 0) return 0;
    }
    return 1;
}

/* Prepares the port. A serial one is asked about when it is used for the first time. Returns 0 if it can't be used or the user gave up. */
static int prepare_port(Window *window, const PrintDraft *draft) {
    static const char *const buttons[] = {"&Use It", "&Cancel", NULL};
    const Backdrop backdrop = window_backdrop(window);
    SerialSettings settings;
    int result;
    memset(&settings, 0, sizeof settings);
    if (draft->port >= FIRST_SERIAL && !serial_read(draft->port, &settings)) {
        const int done = serial_box(&backdrop, draft->port, port_names[draft->port]);
        redraw_all(window);
        if (!done) return 0;
        serial_read(draft->port, &settings);
    }
    if (draft->port >= FIRST_SERIAL && settings.data_bits < 8 && (draft->has_codes || draft->wishes.has_pc_letters)) {
        show_problem(window, "Print", draft->has_codes ? "This printer's codes need 8 data bits. Please choose 8 at Serial Port." :
                     "IBM PC letters need 8 data bits. Please choose Plain ASCII, or 8 at Serial Port.");
        return 0;
    }
    result = port_begin(draft->port, &settings, 0);
    if (result == PORT_IN_USE) {
        if (show_box(window, "Print", "Another program listens to this port. It may be the mouse's.\nUse it for printing all the same?", buttons, 1) != 0) return 0;
        result = port_begin(draft->port, &settings, 1);
    }
    if (result != PORT_READY) show_problem(window, "Print", "This serial port doesn't work.");
    return result == PORT_READY;
}

/* Keeps in mind which bytes belong together. Codes that begin after a stop don't matter: nothing of them was sent. */
static void send_code(int begins) { sending.is_code = begins && !sending.is_stopped; }

/* Sends a byte, and waits as long as the printer or the user wants. After the user gave up, nothing is sent any more. */
static void send_byte(int byte) {
    while (!sending.is_stopped) {
        const int state = port_state(sending.port);
        if (state == PORT_READY && port_send(sending.port, byte)) {
            ++sending.count;
            progress_wait(NULL);
            return;
        }
        if (progress_wait(describe_state(sending.port, state))) sending.is_stopped = 1;
    }
    if (sending.is_code && sending.rest_count < MOST_CODE_BYTES) sending.rest[sending.rest_count++] = (uint8_t)byte;
}

/* Says which page begins, counted through all copies. */
static int begin_page(unsigned page) { return progress_page(sending.pages_before + page); }

/* After a job was broken off: offers to push out the sheet that is in the printer. */
static void offer_form_feed(Window *window, const PrintDraft *draft) {
    static const char *const buttons[] = {"&Yes", "&No", NULL};
    int number;
    const int is_wanted = show_box(window, "Print", "The printer still prints what it has already, so the last page may be incomplete.\nPush out the paper?",
                                   buttons, 0) == 0;
    if (!is_wanted && !draft->has_codes) return;
    sending.is_stopped = sending.is_code = 0;
    progress_begin("Print", 0);
    for (number = 0; number < sending.rest_count; ++number) send_byte(sending.rest[number]); /* Or the printer would take what follows as its end. */
    if (draft->has_codes) code_pages_quiet(&draft->codes, send_byte); /* The next job mustn't begin in bold. */
    if (is_wanted) { send_byte('\r'); send_byte('\f'); }
    redraw_all(window);
}

/* How many pages will be written, as far as that is known, or 0. */
static unsigned count_pages(const PrintPages *pages, const TextWishes *wishes) {
    const unsigned first = wishes->first ? wishes->first : 1, known = print_all_known(pages) ? print_known(pages) : 0;
    unsigned last = wishes->last;
    if (wishes->is_one_place) return 1;
    if (known && (!last || last > known)) last = known;
    return last >= first ? last - first + 1 : 0;
}

/* Writes or sends the wanted pages once, in the way that the printer takes them. */
static int write_copy(PrintPages *pages, PrintDraft *draft, uint32_t *replaced) {
    return draft->has_codes ? code_pages_write(pages, draft->path, &draft->wishes, &draft->codes, replaced) :
                              text_pages_write(pages, draft->path, &draft->wishes, replaced);
}

/* Lays the pages out for the printer, and writes or sends them. Returns a TEXT_ result. */
static int write_pages(Window *window, PrintDraft *draft, uint32_t *replaced) {
    PrintPages *pages = print_begin_kept(&window->editor->document, &window->kept_pages); /* It sees by itself whether those are of use. */
    uint32_t replaced_again;
    unsigned copy, count;
    int result;
    if (!pages) return TEXT_NO_MEMORY;
    count = count_pages(pages, &draft->wishes);
    draft->wishes.place = window->cursor;
    draft->wishes.begin_page = begin_page;
    draft->wishes.must_stop = progress_step;
    if (draft->port >= 0) { draft->wishes.put = send_byte; draft->wishes.code = send_code; }
    memset(&sending, 0, sizeof sending);
    sending.port = draft->port;
    if (is_drawn(draft)) {
        result = queue_print_pages(window, pages, &draft->wishes, draft->fields[WHERE].value, draft->path, draft->copies, &draft->problem);
        print_end(pages);
        return result;
    }
    progress_begin("Print", count > 65535u / draft->copies ? 0 : count * draft->copies);
    result = write_copy(pages, draft, replaced);
    if (draft->queue > 0 && result == TEXT_WRITTEN) draft->problem = queue_send_bytes(draft->fields[WHERE].value, draft->path, draft->copies);
    for (copy = 1; draft->port >= 0 && copy < draft->copies && result == TEXT_WRITTEN && !sending.is_stopped; ++copy) {
        if (!count) count = count_pages(pages, &draft->wishes); /* Now all are known. */
        sending.pages_before = count * copy;
        result = write_copy(pages, draft, &replaced_again);
    }
    if (sending.is_stopped) result = TEXT_STOPPED;
    print_end(pages);
    return result;
}

/* Says in the bottom line what was written. That it was printed, nobody can know. */
static void show_result(Window *window, const PrintDraft *draft, int result, uint32_t replaced) {
    const int is_file = draft->port < 0 && draft->queue < 0;
    window->notice[0] = 0;
    if (result == TEXT_STOPPED) append_text(window->notice, sizeof window->notice, is_file ? "Stopped. No file was written" : "Stopped");
    else {
        append_text(window->notice, sizeof window->notice, is_file ? "Wrote " : "Sent to ");
        append_text(window->notice, sizeof window->notice, is_file ? file_name(draft->path) : draft->fields[WHERE].value);
        if (replaced) {
            char text[48] = "; ";
            add_digits(text, replaced > 9999 ? 9999u : (unsigned)replaced);
            strcat(text, replaced == 1 ? " letter has a stand-in" : " letters have stand-ins");
            append_text(window->notice, sizeof window->notice, text);
        }
    }
    window->message = window->notice;
}

/* Prints with the chosen printer's codes, or with the built-in printer for plain text; then the chosen one comes back, as with Save as PDF. */
static void print_draft(Window *window, PrintDraft *draft) {
    const int has_layout = window->layout != NULL;
    char before[PRINTER_NAME_ROOM];
    const char *problem = NULL;
    uint32_t replaced = 0;
    int result = TEXT_NOT_WRITTEN;
    if (has_layout) layout_end(window); /* Its sheets need the memory. */
    store_make_room();
    strcpy(before, printer_file());
    memset(&sending, 0, sizeof sending);
    if (draft->has_codes) {
        problem = printer_codes_read(&draft->codes);
        if (!problem) problem = printer_breaks(1);
    } else if (is_drawn(draft)) problem = queue_use_fonts(before);
    else {
        printer_breaks(0);
        if (printer_is_measured()) printer_use_plain();
    }
    if (!problem) result = write_pages(window, draft, &replaced);
    if (!problem) problem = draft->problem;
    if (*before && strcmp(before, printer_file())) printer_choose(before);
    printer_breaks(view_settings.printed_breaks);
    if (result == TEXT_WRITTEN || !sending.count) printer_codes_free(&draft->codes); /* Layout view may need the memory. */
    store_take_back();
    if (has_layout && !layout_begin(window)) window->message = "There isn't enough memory for Layout view.";
    redraw_all(window);
    if (result != TEXT_WRITTEN && sending.count) offer_form_feed(window, draft);
    printer_codes_free(&draft->codes);
    if (problem) show_problem(window, "Print", problem);
    else if (result == TEXT_NO_SUCH_PAGE) show_problem(window, "Print", "The document has no such page. Nothing was printed.");
    else if (result == TEXT_NOT_WRITTEN) show_problem(window, "Print", "The file couldn't be written. The disk may be full or protected.");
    else if (result == TEXT_NO_MEMORY) show_problem(window, "Print", "There isn't enough memory for that.");
    else show_result(window, draft, result, replaced);
}

void print_command(Window *window) {
    PrintDraft *draft = memory_resize(NULL, sizeof *draft);
    if (!draft) { window->message = "There isn't enough memory for that."; return; }
    memset(draft, 0, sizeof *draft);
    draft->has_codes = printer_has_codes();
    draft->has_fonts = printer_is_measured();
    if (draft->has_codes < 0) show_problem(window, "Print", "The printer's description can't be read now. There may be too little memory.");
    else if (ask_what(window, draft)) {
        if (draft->queue > 0) {
            if (queue_file_begin(draft->path, sizeof draft->path)) {
                print_draft(window, draft);
                queue_file_end(draft->path);
            } else show_problem(window, "Print", "There is no room for a temporary file. Nothing was printed.");
        } else if (draft->port < 0) { if (choose_file(window, draft->path)) print_draft(window, draft); }
        else if (prepare_port(window, draft)) {
            if (printer_answers(window, draft->port)) print_draft(window, draft);
            port_end(draft->port);
        }
    }
    queue_places_free();
    memory_free(draft);
}
