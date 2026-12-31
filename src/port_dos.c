/* The parallel ports through the BIOS, so that programs that send a port elsewhere, such as over a network, still can.
   Sources: Ralf Brown's Interrupt List, INT 17h, functions 0 (write a character) and 2 (get status) with table 00631
   (http://www.ctyme.com/intr/rb-2098.htm, rb-2100.htm), and INT 11h with table 00226 (rb-0575.htm); the ports' addresses at 40:08 are from
   HelpPC, "BIOS Data Area" (https://stanislavs.org/helppc/bios_data_area.html).
   The serial ports by their chip, an 8250, 16450 or 16550, since the BIOS can't hear a printer say "wait" while it sends. Sources: HelpPC,
   "8250" (https://stanislavs.org/helppc/8250.html), for the registers, their bits and the speeds, the same as in
   https://www.lammertbies.nl/comm/info/serial-uart ; the ports' addresses at 40:00 from "BIOS Data Area" as above; XON and XOFF from
   https://www.lammertbies.nl/comm/info/rs-232-flow-control .
   All tried in an emulator, not on a real PC. */
#include "port.h"
#include "dos16.h"
#include <string.h>

enum { WRITE_CHARACTER = 0, GET_STATUS = 2 };
enum { TIMED_OUT = 1, IO_ERROR = 8, SELECTED = 0x10, OUT_OF_PAPER = 0x20, NOT_BUSY = 0x80 }; /* In the status. */

/* A serial chip's registers, counted from its address. While SHOWS_DIVISOR is set, the first two hold the speed instead. */
enum { DATA = 0, INTERRUPTS = 1, BUFFER_CONTROL = 2, LINE_CONTROL = 3, MODEM_CONTROL = 4, LINE_STATUS = 5, MODEM_STATUS = 6 };
enum { TWO_STOP_BITS = 4, HAS_PARITY = 8, IS_EVEN = 0x10, SHOWS_DIVISOR = 0x80 };                /* Line control. */
enum { TERMINAL_READY = 1, REQUEST_TO_SEND = 2, PASSES_INTERRUPTS = 8 };                         /* Modem control. */
enum { HAS_BYTE = 1, BAD_BYTE = 0x04 | 0x08 | 0x10, TAKES_BYTE = 0x20, ALL_SENT = 0x40 };        /* Line status. */
enum { CLEAR_TO_SEND = 0x10, PRINTER_READY = 0x20 };                                             /* Modem status. */
enum { XON = 17, XOFF = 19, LONGEST_WAIT = 4 }; /* Clock ticks: two letters at 300 bits a second take less than two. */

/* The serial port in use, and how it was before. */
static struct {
    unsigned address, divisor;
    uint8_t has_xon, was_used, interrupts, line, modem, had_buffer;
} serial;
static uint8_t is_held[SERIAL_PORTS]; /* The printer there sent XOFF. That lasts beyond a job, as the printer may still be full. */

/* Asks the BIOS and returns the status. All registers are saved, as some print spoolers spoil one. */
static unsigned ask_bios(int port, int function, int byte) {
    union REGPACK registers;
    memset(&registers, 0, sizeof registers);
    registers.h.ah = (uint8_t)function;
    registers.h.al = (uint8_t)byte;
    registers.x.dx = (unsigned)port;
    intr(0x17, &registers);
    return registers.h.ah;
}

/* Sets the chip's speed: 115200 divided by this. */
static void set_divisor(unsigned divisor) {
    const uint8_t line = (uint8_t)inp(serial.address + LINE_CONTROL);
    outp(serial.address + LINE_CONTROL, line | SHOWS_DIVISOR);
    outp(serial.address + DATA, divisor & 255);
    outp(serial.address + INTERRUPTS, divisor >> 8);
    outp(serial.address + LINE_CONTROL, line & ~SHOWS_DIVISOR);
}
/* Tells the chip's speed in the same way. */
static unsigned read_divisor(void) {
    const uint8_t line = (uint8_t)inp(serial.address + LINE_CONTROL);
    unsigned divisor;
    outp(serial.address + LINE_CONTROL, line | SHOWS_DIVISOR);
    divisor = inp(serial.address + DATA);
    divisor |= inp(serial.address + INTERRUPTS) << 8;
    outp(serial.address + LINE_CONTROL, line & ~SHOWS_DIVISOR);
    return divisor;
}

/* Waits a short while until the chip has sent what it holds, or can take a byte. Returns 0 if it doesn't. */
static int wait_for(unsigned wanted) {
    const uint16_t began = PEEK_WORD(0x46C);
    while (!(inp(serial.address + LINE_STATUS) & wanted)) if ((uint16_t)(PEEK_WORD(0x46C) - began) > LONGEST_WAIT) return 0;
    return 1;
}

/* Hears whether the printer said "wait" or "go on". No interrupt is needed: if several bytes came since the last look, the chip keeps
   the newest, and only that one counts. What arrived damaged, as when a printer is switched on, says nothing. */
static void listen(int port) {
    const unsigned status = inp(serial.address + LINE_STATUS);
    unsigned byte;
    if (!(status & HAS_BYTE)) return;
    byte = inp(serial.address + DATA) & 127;
    if (!serial.has_xon || status & BAD_BYTE) return;
    if (byte == XOFF) is_held[port - FIRST_SERIAL] = 1;
    else if (byte == XON) is_held[port - FIRST_SERIAL] = 0;
}

int port_begin(int port, const SerialSettings *settings, int may_take) {
    unsigned divisor;
    uint8_t line;
    if (port < FIRST_SERIAL) return PORT_READY;
    memset(&serial, 0, sizeof serial);
    serial.address = PEEK_WORD(0x400 + 2 * (port - FIRST_SERIAL));
    if (!serial.address) return PORT_TROUBLE;
    serial.line = (uint8_t)(inp(serial.address + LINE_CONTROL) & ~SHOWS_DIVISOR);
    outp(serial.address + LINE_CONTROL, serial.line);
    serial.interrupts = (uint8_t)(inp(serial.address + INTERRUPTS) & 15);
    serial.modem = (uint8_t)inp(serial.address + MODEM_CONTROL);
    serial.was_used = serial.interrupts && serial.modem & PASSES_INTERRUPTS;
    if (serial.was_used && !may_take) return PORT_IN_USE;
    serial.had_buffer = (inp(serial.address + BUFFER_CONTROL) & 0xC0) == 0xC0;
    outp(serial.address + INTERRUPTS, 0);
    outp(serial.address + BUFFER_CONTROL, 0); /* Its buffer would keep the oldest bytes. An 8250 has none and ignores this. */
    serial.divisor = read_divisor();
    serial.has_xon = settings->has_xon;
    divisor = (unsigned)(115200ul / settings->speed);
    line = (uint8_t)(settings->data_bits - 5);
    if (settings->stop_bits == 2) line |= TWO_STOP_BITS;
    if (settings->parity != PARITY_NONE) line |= HAS_PARITY;
    if (settings->parity == PARITY_EVEN) line |= IS_EVEN;
    if (serial.divisor != divisor || serial.line != line || serial.was_used) { /* What came before can't have been from this printer. */
        outp(serial.address + LINE_CONTROL, line);
        set_divisor(divisor);
        inp(serial.address + DATA);
        inp(serial.address + LINE_STATUS);
        is_held[port - FIRST_SERIAL] = 0;
    }
    outp(serial.address + MODEM_CONTROL, TERMINAL_READY | REQUEST_TO_SEND);
    if ((uint8_t)inp(serial.address + LINE_CONTROL) == line && read_divisor() == divisor) return PORT_READY;
    port_end(port);
    return PORT_TROUBLE;
}

/* The printer goes on seeing a PC that is ready, unless the port belonged to another program. */
void port_end(int port) {
    if (port < FIRST_SERIAL) return;
    wait_for(ALL_SENT);
    if (!serial.was_used) return;
    outp(serial.address + LINE_CONTROL, serial.line);
    set_divisor(serial.divisor);
    if (serial.had_buffer) outp(serial.address + BUFFER_CONTROL, 1);
    inp(serial.address + DATA);
    outp(serial.address + MODEM_CONTROL, serial.modem);
    outp(serial.address + INTERRUPTS, serial.interrupts);
}

int port_exists(int port) {
    union REGPACK registers;
    if (port < 0 || port >= MOST_PORTS) return 0;
    if (port >= FIRST_SERIAL) return PEEK_WORD(0x400 + 2 * (port - FIRST_SERIAL)) != 0;
    if (PEEK_WORD(0x408 + 2 * port)) return 1;
    memset(&registers, 0, sizeof registers);
    intr(0x11, &registers); /* The upper two bits count the parallel ports. */
    return port < (int)(registers.x.ax >> 14);
}

/* By cable, a printer is on if it says so at DSR, and takes letters if it says so at CTS. Usual printer cables lead to both. */
static int serial_state(int port) {
    unsigned status;
    listen(port);
    if (serial.has_xon) return is_held[port - FIRST_SERIAL] ? PORT_HELD : PORT_READY;
    status = inp(serial.address + MODEM_STATUS);
    if (!(status & PRINTER_READY)) return PORT_OFF_LINE;
    return status & CLEAR_TO_SEND ? PORT_READY : PORT_BUSY;
}

int port_state(int port) {
    unsigned status;
    if (port >= FIRST_SERIAL) return serial_state(port);
    status = ask_bios(port, GET_STATUS, 0);
    if (status & OUT_OF_PAPER) return PORT_NO_PAPER;
    if (!(status & SELECTED)) return PORT_OFF_LINE;
    if (status & IO_ERROR) return PORT_TROUBLE;
    return status & NOT_BUSY ? PORT_READY : PORT_BUSY;
}

int port_send(int port, int byte) {
    if (port < FIRST_SERIAL) return !(ask_bios(port, WRITE_CHARACTER, byte) & TIMED_OUT);
    if (!wait_for(TAKES_BYTE) || serial_state(port) != PORT_READY) return 0; /* The printer may have said "wait" meanwhile. */
    outp(serial.address + DATA, byte);
    return 1;
}

void port_forget_wait(int port) { if (port >= FIRST_SERIAL) is_held[port - FIRST_SERIAL] = 0; }
