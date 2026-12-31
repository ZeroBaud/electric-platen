/* Linux and Windows send nothing to a port: their print queues will do that. */
#include "port.h"

int port_exists(int port) { (void)port; return 0; }
int port_begin(int port, const SerialSettings *settings, int may_take) { (void)port; (void)settings; (void)may_take; return PORT_TROUBLE; }
void port_end(int port) { (void)port; }
int port_state(int port) { (void)port; return PORT_OFF_LINE; }
int port_send(int port, int byte) { (void)port; (void)byte; return 0; }
void port_forget_wait(int port) { (void)port; }
