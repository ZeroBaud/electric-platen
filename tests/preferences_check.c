/* Exercise settings and modal drafts on a deterministic eighty-column screen. */
#include "../src/preferences.h"
#include "../src/view_settings.h"
#include "../src/color_model.h"
#include "../src/settings.h"
#include "../src/start_screen.h"
#include "../src/memory.h"
#include "../src/utf8.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

enum { HEIGHT = 25, WIDTH = 80, MOST_KEYS = 100 };
static uint32_t cells[HEIGHT][WIDTH], keys[MOST_KEYS];
static MouseEvent events[MOST_KEYS];
static int key_count, next_key, mouse_used = 1, timeouts;

/* Report the fixed comparison size. */
void screen_size(int *height, int *width) { *height = HEIGHT; *width = WIDTH; }
/* Record a letter while enforcing the real screen's clipping policy. */
void screen_letter(int row, int column, uint32_t letter, Colors colors) {
    (void)colors;
    if (row >= 0 && row < HEIGHT && column >= 0 && column < WIDTH) cells[row][column] = letter;
}
/* Fill through the same path so negative or clipped spans are harmless. */
void screen_fill(int row, int column, int count, uint32_t letter, Colors colors) {
    for (; count > 0; --count) screen_letter(row,column++,letter,colors);
}
/* Decode interface strings, as the real screen does. */
void screen_write(int row, int column, const char *text, size_t length, Colors colors) {
    size_t place, size;
    for (place = 0; place < length; place += size) screen_letter(row,column++,letter_at(text,length,place,&size),colors);
}
/* Recoloring preserves all text. */
void screen_recolor(int row, int column, int count, Colors colors) { (void)row; (void)column; (void)count; (void)colors; }
/* The simulated screen is updated immediately. */
void screen_show(void) {}
/* Cursor placement does not affect the tests' text. */
void screen_cursor(int row, int column) { (void)row; (void)column; }
/* Scheme installation has no hardware side effects here. */
void screen_refresh_colors(void) {}
/* The preview has checks of its own. */
const char *preview_options_box(const Backdrop *backdrop) { (void)backdrop; return NULL; }
/* Remember whether a committed preference enabled the mouse. */
void screen_use_mouse(int wanted) { mouse_used = wanted; }
/* About must not ask for a timeout, unlike the start-up screen. */
int screen_key_within(int tenths) { (void)tenths; ++timeouts; return 1; }
/* Deliver scripted keys and matching mouse reports; an extra read is a failure. */
uint32_t screen_key(void) {
    assert(next_key < key_count);
    mouse = events[next_key];
    return keys[next_key++];
}
/* Clear the previous dialog without involving the editor. */
static void backdrop_draw(void *context) { (void)context; memset(cells,0,sizeof cells); }
/* Install a fresh script and reset mouse capture with an outside release. */
static void script(const uint32_t *input, int count) {
    assert(count <= MOST_KEYS);
    memcpy(keys,input,(size_t)count*sizeof *keys); memset(events,0,sizeof events);
    key_count = count; next_key = 0;
    mouse.kind = MOUSE_RELEASE; mouse.button = 1; (void)mouse_clicked(-1);
}
/* Check that a line contains exactly the expected setting value. */
static void setting(const char *name, const char *expected) {
    char value[180];
    assert(settings_read(name,value,sizeof value)); assert(!strcmp(value,expected));
}
/* Enter a script through the Preferences box and require complete consumption. */
static void preferences(const Backdrop *backdrop, const uint32_t *input, int count) {
    script(input,count); assert(!preferences_box(backdrop)); assert(next_key == key_count);
}
/* Snapshot the selected palette's resident screen numbers. */
static void table(Colors pairs[COLOR_USES]) {
    int use;
    for (use = 0; use < COLOR_USES; ++use) pairs[use] = color_for(use);
}

/* Check independent drafts, nesting, reset, invalid acceptance and matching mouse releases. */
int main(int count, char **arguments) {
    static const uint32_t cancel[] = {'a','m','w','b','z','v','l','e','u','d',27};
    static const uint32_t accept[] = {'a','m','w','b','z','v','l','e','u','d',13};
    static const uint32_t nested[] = {'m','o',KEY_SHIFT+9,KEY_RIGHT,13,27};
    static const uint32_t invisible[] = {'e','E',13,27};
    static const uint32_t reset[] = {'e','r',KEY_SHIFT+9,KEY_SHIFT+9,13};
    static const uint32_t click[] = {KEY_MOUSE,KEY_MOUSE,13};
    static const uint32_t about[] = {KEY_RESIZED,KEY_MOUSE};
    static const unsigned grid[] = {0,4,2,6,1,5,3,7,8,12,10,14,9,13,11,15};
    const Backdrop backdrop = {backdrop_draw,NULL};
    ViewSettings original;
    Palette before;
    uint8_t rgb[16][3];
    Colors pairs[COLOR_USES], after[COLOR_USES];
    char path[512];
    unsigned position;
    assert(count == 2);
    assert(!setenv("HOME",arguments[1],1)); assert(!setenv("XDG_CONFIG_HOME",arguments[1],1));
    assert(settings_begin(arguments[0]));
    assert(settings_write("future_choice","still here"));
    assert(settings_write("layout","on")); assert(settings_write("printed_breaks","on"));
    view_load(); color_load(); original = view_settings;
    assert(original.layout && original.printed_breaks && original.hidden_text);
    {
        static const uint32_t hide[] = {KEY_ALT+'h',13};
        static const uint32_t cancel_hidden[] = {KEY_ALT+'h',27};
        preferences(&backdrop,hide,2);
        assert(!view_settings.hidden_text); setting("hidden_text","off");
        view_load(); assert(!view_settings.hidden_text);
        preferences(&backdrop,cancel_hidden,2); assert(!view_settings.hidden_text);
        view_set_all(&view_settings,1); assert(view_settings.hidden_text && view_show_all(&view_settings));
        view_settings = original;
    }
    preferences(&backdrop,cancel,sizeof cancel/sizeof *cancel);
    assert(!memcmp(&view_settings,&original,sizeof original)); assert(mouse_used);
    preferences(&backdrop,accept,sizeof accept/sizeof *accept);
    assert(!view_settings.menu && !view_settings.mouse && !mouse_used);
    assert(view_show_all(&view_settings)); setting("future_choice","still here");
    setting("layout","on"); setting("printed_breaks","on");
    view_settings = original; assert(view_save());
    preferences(&backdrop,nested,sizeof nested/sizeof *nested);
    assert(view_settings.menu && active_palette.scheme == 1); setting("menu","on"); setting("color_scheme","blue");
    before = active_palette; memcpy(rgb,wanted_colors,sizeof rgb); table(pairs);
    script(invisible,sizeof invisible/sizeof *invisible); assert(!colors_box(&backdrop));
    assert(next_key == key_count && !memcmp(&before,&active_palette,sizeof before));
    table(after); assert(!memcmp(rgb,wanted_colors,sizeof rgb)); assert(!memcmp(pairs,after,sizeof pairs));
    script(reset,sizeof reset/sizeof *reset); assert(!colors_box(&backdrop));
    assert(next_key == key_count && !memcmp(before.parts,active_palette.parts,sizeof before.parts));
    script(click,sizeof click/sizeof *click);
    events[0].kind = MOUSE_PRESS; events[0].button = 1; events[0].row = 8; events[0].column = 32;
    events[1] = events[0]; events[1].kind = MOUSE_RELEASE;
    assert(!colors_box(&backdrop)); assert(active_palette.parts[PART_TEXT].foreground == 1);
    script(click,sizeof click/sizeof *click);
    events[0].kind = MOUSE_PRESS; events[0].button = 1; events[0].row = 5; events[0].column = 53; events[0].shift = 1;
    events[1] = events[0]; events[1].kind = MOUSE_RELEASE;
    assert(!colors_box(&backdrop)); assert(active_palette.parts[PART_TEXT].background == 12);
    setting("color_text","red on bright blue");
    for (position = 0; position < 16; ++position) {
        const unsigned background = position == 1 ? 0 : 1;
        const uint32_t input[] = {'a'+position,'A'+background,13};
        script(input,3); assert(!colors_box(&backdrop));
        assert(active_palette.parts[PART_TEXT].foreground == grid[position]);
        assert(active_palette.parts[PART_TEXT].background == grid[background]);
    }
    script(click,sizeof click/sizeof *click);
    events[0].kind = MOUSE_PRESS; events[0].button = 1; events[0].row = 9; events[0].column = 19;
    events[1] = events[0]; events[1].kind = MOUSE_RELEASE;
    assert(!preferences_box(&backdrop)); assert(!view_settings.menu);
    script(about,sizeof about/sizeof *about); events[1].kind = MOUSE_PRESS; events[1].button = 1;
    timeouts = 0; about_show(); assert(next_key == key_count && !timeouts);
    assert(settings_beside("ep.ini",path,sizeof path));
    settings_end(); assert(!memory_in_use());
    puts("same"); return 0;
}

/* This check has no screen of its own to move rows in, so they are painted anew. */
int screen_move_rows(int top, int left, int count, int width, int distance) {
    (void)top; (void)left; (void)count; (void)width; (void)distance;
    return 0;
}

/* Nothing is typed into a text here. */
int screen_insert(int behind, uint32_t letter) { (void)behind; (void)letter; return 0; }
/* Drawing takes no time here. */
int screen_is_slow(void) { return 0; }
unsigned screen_ticks(void) { return 0; }
