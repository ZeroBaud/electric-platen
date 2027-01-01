#ifndef EP_START_SCREEN_H
#define EP_START_SCREEN_H
/* The box with the program's name, version and authors. The maintainer alone decides on the version. */
#include "build_number.h"
#define PROGRAM_VERSION "Version 0.9.1"
#define PROGRAM_BUILD "Build " BUILD_NUMBER

void start_screen_show(void); /* For about three seconds. Any key ends it and does nothing else. */
void about_show(void); /* The same drawing, until a key or click. */
#endif
