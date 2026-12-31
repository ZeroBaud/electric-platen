/* The box for a serial port's settings. On DOS it always stays in memory, as its texts must outlast the drawing of the document behind it. */
#include "serial_box.h"
#include "box.h"
#include "memory.h"
#include "settings.h"
#include <string.h>

enum { SPEED, DATA_BITS, PARITY, STOP_BITS, HANDSHAKE, FIELDS };
enum { TEXT_ROOM = 40 };
static const char *const speeds[] = {"300", "600", "1200", "2400", "4800", "9600", "19200", NULL};
static const char *const data_bits[] = {"8", "7", NULL};
static const char *const parities[] = {"None", "Even", "Odd", NULL}; /* In the order of PARITY_. */
static const char *const stop_bits[] = {"1", "2", NULL};
static const char *const handshakes[] = {"By cable", "XON/XOFF", NULL};
static const char *const *const choices[FIELDS] = {speeds, data_bits, parities, stop_bits, handshakes};
static const char *const labels[FIELDS] = {"&Speed", "&Data bits", "&Parity", "Stop &bits", "Printer says &wait"};
static const char usual[] = "9600,8,None,1,By cable";
static unsigned char kept[SERIAL_PORTS][FIELDS]; /* Numbers of choices, counted from 1. Chosen since the start, in case ep.ini can't be written. */

/* Takes the texts between the commas and finds each among its choices. Returns 0 if one isn't there. */
static int read_numbers(const char *text, int *numbers) {
    int field;
    for (field = 0; field < FIELDS; ++field) {
        const char *end = strchr(text, ',');
        const size_t length = end ? (size_t)(end - text) : strlen(text);
        int number = 0;
        while (choices[field][number] && (strlen(choices[field][number]) != length || memcmp(choices[field][number], text, length))) ++number;
        if (!choices[field][number] || !end != (field == FIELDS - 1)) return 0;
        numbers[field] = number;
        text = end + 1;
    }
    return 1;
}

/* The numbers of a port's choices. Returns 0 if these are only the usual ones. */
static int read_choices(int port, int *numbers) {
    char name[] = "com1", text[TEXT_ROOM];
    port -= FIRST_SERIAL;
    if (*kept[port]) {
        int field;
        for (field = 0; field < FIELDS; ++field) numbers[field] = kept[port][field] - 1;
        return 1;
    }
    name[3] = (char)('1' + port);
    if (settings_read(name, text, sizeof text) && read_numbers(text, numbers)) return 1;
    strcpy(text, usual);
    read_numbers(text, numbers);
    return 0;
}

int serial_read(int port, SerialSettings *settings) {
    int numbers[FIELDS];
    const int is_chosen = read_choices(port, numbers);
    settings->speed = 300u << numbers[SPEED]; /* Each is twice the one before. */
    settings->data_bits = (unsigned char)(8 - numbers[DATA_BITS]);
    settings->parity = (unsigned char)numbers[PARITY];
    settings->stop_bits = (unsigned char)(1 + numbers[STOP_BITS]);
    settings->has_xon = (unsigned char)numbers[HANDSHAKE];
    return is_chosen;
}

int serial_box(const Backdrop *backdrop, int port, const char *title) {
    BoxField *fields = memory_resize(NULL, FIELDS * sizeof *fields);
    char name[] = "com1", text[TEXT_ROOM];
    int numbers[FIELDS], field, done;
    if (!fields) return 0;
    memset(fields, 0, FIELDS * sizeof *fields);
    read_choices(port, numbers);
    for (field = 0; field < FIELDS; ++field) {
        fields[field].label = labels[field];
        fields[field].kind = FIELD_CHOICE;
        fields[field].choices = choices[field];
        fields[field].drops_list = 1;
        strcpy(fields[field].value, choices[field][numbers[field]]);
    }
    done = box_form(backdrop, title, fields, FIELDS, "As they are set on the printer; its manual tells", NULL);
    if (done) {
        *text = 0;
        for (field = 0; field < FIELDS; ++field) {
            if (field) strcat(text, ",");
            strcat(text, fields[field].value);
        }
        name[3] = (char)('1' + port - FIRST_SERIAL);
        settings_write(name, text);
        read_numbers(text, numbers);
        for (field = 0; field < FIELDS; ++field) kept[port - FIRST_SERIAL][field] = (unsigned char)(numbers[field] + 1);
    }
    memory_free(fields);
    return done;
}
