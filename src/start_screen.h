#ifndef EP_START_SCREEN_H
#define EP_START_SCREEN_H
/* The box with the program's name, version and authors. The maintainer alone decides on the version. */
#define PROGRAM_VERSION "Development version"

void start_screen_show(void); /* For about three seconds. Any key ends it and does nothing else. */
void about_show(void); /* The same drawing, until a key or click. */
#endif
