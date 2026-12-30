#ifndef EP_SERIAL_BOX_H
#define EP_SERIAL_BOX_H
/* How a serial port and the printer at it talk. ep.ini remembers it for each port, such as "com1 = 9600,8,None,1,By cable". */
#include "dialog.h"
#include "port.h"

int serial_read(int port, SerialSettings *settings); /* Returns 0 if nobody has chosen it yet; then these are the most usual ones. */
int serial_box(const Backdrop *backdrop, int port, const char *title); /* Asks for them and remembers them. 0 if the user left. */
#endif
