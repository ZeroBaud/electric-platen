#ifndef EP_PORT_H
#define EP_PORT_H
/* Printer ports: LPT1 to LPT3 and COM1 to COM4 on DOS. Other systems have none here. A port only takes bytes; what they are is up to others. */
enum { FIRST_SERIAL = 3, SERIAL_PORTS = 4, MOST_PORTS = FIRST_SERIAL + SERIAL_PORTS }; /* Counted from 0, the parallel ones first. */
enum { PORT_READY, PORT_BUSY, PORT_NO_PAPER, PORT_OFF_LINE, PORT_TROUBLE,
       PORT_HELD,    /* A serial printer sent XOFF, "wait", and no XON since. */
       PORT_IN_USE   /* Only from port_begin(). */ };
enum { PARITY_NONE, PARITY_EVEN, PARITY_ODD };
typedef struct {
    unsigned speed;         /* Bits in a second, 300 to 19200. */
    unsigned char data_bits, stop_bits, parity;
    unsigned char has_xon;  /* The printer says "wait" by XOFF and XON, otherwise by its cable. */
} SerialSettings;

int port_exists(int port);
/* Before the first byte. Only a serial port needs the settings, and only that can fail: with PORT_IN_USE if another program, such as a
   mouse driver, listens to it and `may_take` is 0, or with PORT_TROUBLE. Otherwise PORT_READY, which says nothing about the printer. */
int port_begin(int port, const SerialSettings *settings, int may_take);
void port_end(int port);            /* After the last byte. Gives a port back that another program used. */
int port_state(int port);           /* It never waits. */
int port_send(int port, int byte);  /* Only when it is ready. Returns 0 if the byte wasn't taken; then it may be sent again. */
void port_forget_wait(int port);    /* The user knows that a printer's XOFF no longer counts. */
#endif
