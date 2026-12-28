/* The nested Colors editor keeps a private palette and previews it on the whole screen. */
#include "preferences.h"
#include "color_model.h"
#include "view_settings.h"
#include "properties.h"
#include "settings.h"
#include <string.h>
enum { SCHEME, PART, OK, CANCEL, RESET, FOCUSES, GRID_CONTROL = 40, LIST_CONTROL = 70 };
typedef struct {
    int top, left, height, width, rows, sample_rows, first, list_first;
    int entries[COLOR_SCHEMES+4], entry_count;
} ColorBox;

/* Keep scrolling and focus positions inside the available range. */
static int bounded(int number, int most) { return number < 0 ? 0 : number > most ? most : number; }

/* Write box text in a particular semantic surface. */
static void words(int row, int column, const char *text, int use) {
    screen_write(row,column,text,strlen(text),color_for(use));
}

/* Build nonselectable group headings and remember the selected scheme's row. */
static void scheme_entries(ColorBox *box, int selected) {
    int scheme, selected_row = 0;
    box->entry_count = 0;
    for (scheme = 0; scheme < COLOR_SCHEMES; ++scheme) {
        if (!scheme || strcmp(color_scheme_group(scheme),color_scheme_group(scheme-1))) box->entries[box->entry_count++] = -1-scheme;
        if (scheme == selected) selected_row = box->entry_count;
        box->entries[box->entry_count++] = scheme;
    }
    box->list_first = selected_row >= box->rows ? selected_row-box->rows+1 : 0;
}

/* Paint either the grouped scheme picker or the independently editable parts. */
static void draw_list(ColorBox *box, int focus, int selected, int scheme) {
    int offset;
    box->first = bounded(selected-box->rows+1,COLOR_PARTS-box->rows > 0 ? COLOR_PARTS-box->rows : 0);
    if (focus == SCHEME) scheme_entries(box,scheme);
    else {
        words(box->top+2,box->left+3,"Part",COLOR_BOX);
        well_draw(box->top+4,box->left+3,box->rows,26,COLOR_PARTS,box->first);
    }
    for (offset = 0; offset < box->rows; ++offset) {
        char text[80];
        int entry = box->first+offset, use;
        const char *label;
        if (focus == SCHEME) {
            entry = box->list_first+offset;
            if (entry >= box->entry_count) continue;
            entry = box->entries[entry];
            use = entry == scheme ? COLOR_BOX_CHOSEN : COLOR_FIELD;
            label = entry < 0 ? color_scheme_group(-1-entry) : color_scheme_name(entry);
            strcpy(text,entry < 0 ? "── " : entry == scheme ? "  * " : "    ");
        } else {
            if (entry >= COLOR_PARTS) continue;
            use = entry == selected ? COLOR_BOX_CHOSEN : COLOR_BOX;
            label = entry == PART_CAPITALS_BASELINE ? "Small caps / baseline" : color_part_label(entry);
            strcpy(text,entry == selected && focus == PART ? "> " : "  ");
        }
        strcat(text,label);
        if (focus == SCHEME && entry < 0) strcat(text," ");
        screen_fill(box->top+4+offset,box->left+3,focus == SCHEME ? 27 : 25,' ',color_for(use));
        clipped_draw(box->top+4+offset,box->left+3,text,focus == SCHEME ? 27 : 25,0,color_for(use));
        if (focus == SCHEME && entry < 0)
            screen_fill(box->top+4+offset,box->left+3+text_columns(text),27-text_columns(text),0x2500,color_for(use));
    }
}

/* A grid letter has the PC's visual color order, independent of saved enum numbers. */
static unsigned grid_color(int position) {
    static const uint8_t order[] = {0,4,2,6,1,5,3,7};
    return order[position%8] + (position/8)*8;
}

/* Resolve one swatch against the sixteen colors the screen currently shows. */
static Colors swatch(unsigned color) {
    ColorValue screen[16];
    PartColor pair;
    int number;
    for (number = 0; number < 16; ++number)
        screen[number] = 0x1000000UL + ((uint32_t)wanted_colors[number][0]<<16) + ((uint32_t)wanted_colors[number][1]<<8) + wanted_colors[number][2];
    pair.foreground = pair.background = color;
    { const uint8_t chosen = color_numbers(screen,pair); return (Colors)((chosen>>4)*17); }
}

/* Foreground and background markers remain visible beside their named choices. */
static void draw_grid(const ColorBox *box, const Palette *draft, int selected) {
    const PartColor pair = draft->parts[selected];
    int position;
    if (selected == PART_BOLD || selected == PART_UNDERLINE)
        words(box->top+3,box->left+30,pair.foreground == COLOR_INHERIT ? "Fore S Same as document text" : "     S Same as document text",COLOR_BOX);
    for (position = 0; position < 16; ++position) {
        const unsigned color = grid_color(position);
        const int row = box->top+4+position%8, column = box->left+30+position/8*21;
        const int fore = pair.foreground == color, back = selected < PART_AUTO_BREAK && pair.background == color;
        char scratch[16], name[32];
        words(row,column,fore && back ? "Both" : fore ? "Fore" : back ? "Back" : "    ",COLOR_BOX);
        screen_letter(row,column+5,(uint32_t)('A'+position),color_for(COLOR_BOX));
        words(row,column+6,"[  ]",COLOR_BOX);
        screen_fill(row,column+7,2,' ',swatch(color));
        strcpy(name,color_name(color,scratch)); name[0] = (char)(name[0] >= 'a' && name[0] <= 'z' ? name[0]-32 : name[0]);
        words(row,column+11,name,COLOR_BOX);
    }
}

/* Draw a colored stretch and return the next column. */
static int piece(int row, int column, const char *text, int part) {
    Colors colors = color_for(color_part_use(part));
    if (part == PART_BOLD || part == PART_FRAME || part == PART_COMBINATION) colors |= LOOK_BOLD << LOOK_SHIFT;
    if (part == PART_UNDERLINE || part == PART_DOUBLE_UNDERLINE || part == PART_COMBINATION || part == PART_MENU_LETTER)
        colors |= LOOK_UNDERLINE << LOOK_SHIFT;
    if (part == PART_ITALIC) colors |= LOOK_ITALIC << LOOK_SHIFT;
    if (part == PART_HIDDEN) colors |= LOOK_HIDDEN << LOOK_SHIFT;
    if (part == PART_CAPITALS_BASELINE) colors |= LOOK_RAISED_OR_SMALL << LOOK_SHIFT;
    if (part == PART_STRIKE) colors |= LOOK_STRIKE << LOOK_SHIFT;
    screen_write(row,column,text,strlen(text),colors);
    return column + text_columns(text);
}

/* Samples retain their surrounding menu, dialog or document surface. */
static void sample_words(int row, int column, int selected) {
    static const char *const simple[] = {
        "The document contains a plain sentence.","┌──────── Document ────────┐","Font:[Pica] 12 pt     Bld Ital Ul",
        "[.......1.......2.......3.......]"," File   Edit   View "
    };
    if (selected <= PART_MENU) { piece(row,column,simple[selected],selected); return; }
    if (selected == PART_STATUS) { piece(row,column,"Pg1 Li1 Co1       <F1=Help>",selected); return; }
    if (selected == PART_MESSAGE) { piece(row,column,"Esc or F10 for menus",selected); return; }
    if (selected == PART_DIALOG) { piece(row,column,"File name:  ( ) Choice   [X] Option",selected); return; }
    if (selected == PART_FIELD) { column = piece(row,column,"File name: ",PART_DIALOG); piece(row,column,"[LETTER.DOC      ]",selected); return; }
    if (selected == PART_DIALOG_HIGHLIGHT) {
        column = piece(row,column,"   ",PART_DIALOG); column = piece(row,column,"< OK >",selected); piece(row,column,"     < Cancel >",PART_DIALOG); return;
    }
    if (selected == PART_MENU_HIGHLIGHT || selected == PART_HIGHLIGHTED_LETTER) {
        column = piece(row,column," ",PART_MENU_HIGHLIGHT); column = piece(row,column,"F",selected == PART_HIGHLIGHTED_LETTER ? selected : PART_MENU_HIGHLIGHT);
        column = piece(row,column,"ile ",PART_MENU_HIGHLIGHT); piece(row,column,"  Edit   View",PART_MENU); return;
    }
    if (selected == PART_MENU_LETTER) {
        const char *const tails[] = {"ile   ","dit   ","iew"};
        int number;
        column = piece(row,column," ",PART_MENU);
        for (number = 0; number < 3; ++number) {
            char letter[2]; letter[0] = "FEV"[number]; letter[1] = 0;
            column = piece(row,column,letter,selected); column = piece(row,column,tails[number],PART_MENU);
        }
        return;
    }
    if (selected >= PART_AUTO_BREAK && selected <= PART_SECTION_BREAK) {
        static const char *const rules[] = {"────────── page 2 ──────────","──────── page break ────────","══════ Section 2: 1 column ══════"};
        piece(row,column,rules[selected-PART_AUTO_BREAK],selected); return;
    }
    {
        char label[48];
        strcpy(label,color_part_label(selected)); label[0] = (char)(label[0] >= 'A' && label[0] <= 'Z' ? label[0]+32 : label[0]);
        column = piece(row,column,"This is ",PART_TEXT); column = piece(row,column,label,selected); piece(row,column,".",PART_TEXT);
    }
}

/* Fill a sunken sample using its natural surface, with descriptions underneath. */
static void draw_sample(const ColorBox *box, const Palette *draft, int selected, int custom) {
    Palette baseline;
    const PartColor pair = color_effective(draft,selected);
    int row, base = selected, invisible = color_invisible(draft);
    const int column = box->left+31, sample_top = box->top+14, width = box->width-33;
    const int middle = sample_top+box->sample_rows/2, description = box->top+15+box->sample_rows;
    char text[160], scratch[16];
    strcpy(text,"Sample: "); strcat(text,color_part_label(selected));
    words(box->top+12,column,text,COLOR_BOX);
    well_draw(sample_top,column,box->sample_rows,width,0,0);
    if (selected >= PART_AUTO_BREAK) base = PART_TEXT;
    if (selected == PART_FIELD || selected == PART_DIALOG_HIGHLIGHT) base = PART_DIALOG;
    if (selected == PART_MENU_LETTER || selected == PART_MENU_HIGHLIGHT || selected == PART_HIGHLIGHTED_LETTER) base = PART_MENU;
    for (row = 0; row < box->sample_rows; ++row) screen_fill(sample_top+row,column,width,' ',color_for(color_part_use(base)));
    if (selected >= PART_AUTO_BREAK && selected <= PART_SECTION_BREAK && box->sample_rows >= 3) {
        piece(middle-1,column+2,"The line before.",PART_TEXT); piece(middle+1,column+2,"The line after.",PART_TEXT);
    }
    sample_words(middle,column+2,selected);
    color_scheme(&baseline,draft->scheme);
    if (!memcmp(&draft->parts[selected],&baseline.parts[selected],sizeof(PartColor))) strcpy(text,"Scheme color");
    else {
        strcpy(text,color_name(pair.foreground,scratch)); strcat(text," on "); strcat(text,color_name(pair.background,scratch));
        text[0] = (char)(text[0] >= 'a' && text[0] <= 'z' ? text[0]-32 : text[0]);
        { char *back = strstr(text," on "); if (back && back[4] >= 'a' && back[4] <= 'z') back[4] -= 32; }
    }
    if (draft->parts[selected].foreground == COLOR_INHERIT) strcat(text," (same as document)");
    else if (selected >= PART_AUTO_BREAK) strcat(text," (document background)");
    clipped_draw(description,column,text,box->width-34,0,color_for(COLOR_BOX));
    *text = 0;
    if (invisible >= 0) { strcpy(text,color_part_label(invisible)); strcat(text,": same colors"); }
    else if (custom) strcpy(text,"Scheme replaces changes; Cancel restores");
    else if (color_hard_to_read(pair)) strcpy(text,"Hard to read");
    clipped_draw(description+1,column,text,box->width-34,0,color_for(COLOR_BOX));
}

/* Apply a changed draft once, then draw all controls at the reference coordinates. */
static void draw_colors(ColorBox *box, const Backdrop *backdrop, const Palette *draft, int focus, int selected, int custom) {
    static const char *const actions[] = {"OK","Cancel","&Reset this part"};
    int height, width;
    screen_size(&height,&width);
    box->width = width-2 < 110 ? width-2 : 110; box->height = height-1 < COLOR_PARTS+8 ? height-1 : COLOR_PARTS+8;
    box->top = (height-box->height)/2; box->left = (width-box->width)/2;
    box->rows = box->height-8; box->sample_rows = box->height-20 < 5 ? box->height-20 : 5;
    backdrop->draw(backdrop->context);
    panel_draw(box->top,box->left,box->height,box->width,"Colors");
    words(box->top+1,box->left+2,"Scheme: ",focus == SCHEME ? COLOR_BOX_CHOSEN : COLOR_BOX);
    words(box->top+1,box->left+10,color_scheme_name(draft->scheme),COLOR_BOX);
    words(box->top+1,box->left+12+(int)strlen(color_scheme_name(draft->scheme)),"(Tab to browse)",COLOR_BOX);
    draw_list(box,focus,selected,draft->scheme); draw_grid(box,draft,selected); draw_sample(box,draft,selected,custom);
    buttons_draw(box->top+box->height-3,box->left,box->width,actions,3,focus-OK);
    if (color_invisible(draft) >= 0) {
        const int column = box->left+box->width-44, row = box->top+box->height-3;
        screen_recolor(row,column,6,color_for(COLOR_MENU_GRAYED));
    }
    {
        char hint[120]; strcpy(hint,"Letter: fore  ");
        if (selected == PART_BOLD || selected == PART_UNDERLINE) strcat(hint,"S: same  ");
        if (selected < PART_AUTO_BREAK) strcat(hint,"Shift+letter: back  ");
        strcat(hint,focus == SCHEME ? "Arrows: scheme  Initial: jump" : "Up/Down: part"); hint_draw(hint);
    }
    screen_cursor(-1,0); screen_show();
}

/* Hit-test grid and list cells without growing the resident shared control table. */
static int hit_color(const ColorBox *box, int focus, int selected) {
    int offset, column;
    if (mouse_inside(box->top+1,box->left+2,1,box->width-4)) return SCHEME;
    if ((selected == PART_BOLD || selected == PART_UNDERLINE) && mouse_inside(box->top+3,box->left+30,1,27)) return GRID_CONTROL+16;
    for (column = 0; column < 2; ++column) for (offset = 0; offset < 8; ++offset)
        if (mouse_inside(box->top+4+offset,box->left+30+column*21,1,21)) return GRID_CONTROL+column*8+offset;
    if (mouse_inside(box->top+4,box->left+3,box->rows,focus == SCHEME ? 27 : 25)) {
        offset = mouse.row-box->top-4;
        if (focus == SCHEME) {
            const int entry = box->list_first+offset;
            return entry < box->entry_count && box->entries[entry] >= 0 ? LIST_CONTROL+box->entries[entry] : -1;
        }
        return LIST_CONTROL+box->first+offset;
    }
    { const int hit = control_under_mouse(); return hit >= CONTROL_BUTTON ? OK+hit-CONTROL_BUTTON : -1; }
}

/* Colors remain live after a failed save, as in the reference. */
const char *colors_box(const Backdrop *backdrop) {
    Palette draft = active_palette;
    ColorBox box;
    int selected = 0, focus = PART, custom = color_matches(&draft) < 0, dirty = 1, grab = 0;
    memset(&box,0,sizeof box);
    for (;;) {
        uint32_t key;
        int action, invisible;
        if (dirty) { color_apply(&draft); screen_refresh_colors(); dirty = 0; }
        if (color_matches(&draft) < 0) custom = 1;
        draw_colors(&box,backdrop,&draft,focus,selected,custom);
read_input:
        key = screen_key();
        invisible = color_invisible(&draft) >= 0;
        if (key == KEY_MOUSE) {
            int hit;
            if (mouse_wheel() && mouse_inside(box.top+4,box.left+3,box.rows,27)) {
                if (focus == SCHEME) {
                    color_scheme(&draft,(draft.scheme+(mouse_wheel()<0 ? COLOR_SCHEMES-1 : 1))%COLOR_SCHEMES);
                    draft.scheme_selected = 1;
                    dirty = 1;
                }
                else selected = bounded(selected+mouse_wheel(),COLOR_PARTS-1);
                continue;
            }
            if (focus != SCHEME) {
                int length, wanted, thumb = well_thumb(box.rows,COLOR_PARTS,box.first,&length);
                const int request = mouse_bar(&grab,box.top+4,box.left+28,box.rows,1,thumb,length,&wanted);
                if (request != BAR_NOTHING) {
                    int first = box.first;
                    if (request == BAR_BACK) --first;
                    if (request == BAR_ON) ++first;
                    if (request == BAR_PAGE_BACK) first -= box.rows;
                    if (request == BAR_PAGE_ON) first += box.rows;
                    if (request == BAR_DRAG && box.rows-2-length > 0) first = (int)((long)wanted*(COLOR_PARTS-box.rows)/(box.rows-2-length));
                    first = bounded(first,COLOR_PARTS-box.rows);
                    selected = bounded(first+box.rows-1,COLOR_PARTS-1); continue;
                }
                if (mouse_inside(box.top+4,box.left+28,box.rows,1)) goto read_input;
            }
            hit = mouse_clicked(hit_color(&box,focus,selected));
            if (hit < 0) goto read_input;
            if (hit == OK && invisible) goto read_input;
            if (hit >= LIST_CONTROL) {
                if (focus == SCHEME) { color_scheme(&draft,hit-LIST_CONTROL); draft.scheme_selected = 1; dirty = 1; }
                else { selected = bounded(hit-LIST_CONTROL,COLOR_PARTS-1); focus = PART; }
                continue;
            }
            if (hit >= GRID_CONTROL) {
                key = hit == GRID_CONTROL+16 ? 's' : (uint32_t)('a'+hit-GRID_CONTROL);
                if (mouse.shift && key != 's') key -= 32;
                focus = PART;
            }
            else { focus = hit; if (focus == SCHEME) continue; key = 13; }
        }
        action = dialog_action(key,1,focus >= OK);
        if (focus != SCHEME && small_letter(key) == 'r') { focus = RESET; action = ACTION_ACCEPT; }
        if (action == ACTION_CANCEL || (action == ACTION_ACCEPT && focus == CANCEL)) {
            color_apply(&active_palette); screen_refresh_colors(); return NULL;
        }
        if (action == ACTION_SHORTCUT) {
            if (small_letter(key-KEY_ALT) != 'r') continue;
            focus = RESET; action = ACTION_ACCEPT;
        }
        if (action == ACTION_ACCEPT) {
            if (focus == RESET) {
                Palette baseline;
                color_scheme(&baseline,draft.scheme);
                draft.parts[selected] = baseline.parts[selected];
                dirty = 1;
            }
            else if (!invisible) {
                active_palette = draft;
                return view_save() ? NULL : settings_failure();
            }
            continue;
        }
        if (action == ACTION_NEXT || action == ACTION_PREVIOUS) {
            const int direction = action == ACTION_NEXT ? 1 : FOCUSES-1;
            focus = (focus+direction)%FOCUSES;
            if (invisible && focus == OK) focus = (focus+direction)%FOCUSES;
            continue;
        }
        if (focus >= OK && (key == KEY_LEFT || key == KEY_RIGHT)) {
            focus = OK+(focus-OK+(key == KEY_LEFT ? 2 : 1))%3;
            if (invisible && focus == OK) focus = key == KEY_LEFT ? RESET : CANCEL;
            continue;
        }
        if (focus == SCHEME) {
            int scheme = draft.scheme;
            if (key == KEY_LEFT || key == KEY_UP) scheme = (scheme+COLOR_SCHEMES-1)%COLOR_SCHEMES;
            else if (key == KEY_RIGHT || key == KEY_DOWN || key == ' ') scheme = (scheme+1)%COLOR_SCHEMES;
            else if (key < 128) {
                int step;
                for (step = 1; step <= COLOR_SCHEMES; ++step) {
                    const int candidate = (scheme+step)%COLOR_SCHEMES;
                    if (small_letter((uint32_t)color_scheme_name(candidate)[0]) == small_letter(key)) { scheme = candidate; break; }
                }
            }
            if (scheme != draft.scheme) { color_scheme(&draft,scheme); draft.scheme_selected = 1; dirty = 1; }
            continue;
        }
        if (focus == PART) {
            if (key == KEY_UP) selected = bounded(selected-1,COLOR_PARTS-1);
            if (key == KEY_DOWN) selected = bounded(selected+1,COLOR_PARTS-1);
            if (key == KEY_PAGE_UP) selected = bounded(selected-box.rows,COLOR_PARTS-1);
            if (key == KEY_PAGE_DOWN) selected = bounded(selected+box.rows,COLOR_PARTS-1);
            if (key == KEY_HOME) selected = 0;
            if (key == KEY_END) selected = COLOR_PARTS-1;
        }
        if (key == 's' && (selected == PART_BOLD || selected == PART_UNDERLINE)) { draft.parts[selected].foreground = COLOR_INHERIT; dirty = 1; }
        else if (key >= 'a' && key <= 'p') { draft.parts[selected].foreground = grid_color((int)(key-'a')); dirty = 1; }
        else if (key >= 'A' && key <= 'P' && selected < PART_AUTO_BREAK) { draft.parts[selected].background = grid_color((int)(key-'A')); dirty = 1; }
        if (dirty && selected >= PART_ITALIC) draft.monochrome = 0;
    }
}
