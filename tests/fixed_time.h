/* Takes the place of the system's clock, so that a document with today's date gives the same result every day. */
#include <time.h>

time_t time(time_t *place) {
    const time_t moment = 1000000000; /* September 9, 2001. */
    if (place) *place = moment;
    return moment;
}
