#ifndef EP_FORM_FIELDS_H
#define EP_FORM_FIELDS_H
/* The fields that the Format boxes and the style forms have in common: their choices, and turning what they show into
   Word's numbers and back. The functions that read a field return 0 if its text means nothing. */
#include "box.h"
#include "font_lists.h"
#include "sections.h"

/* The Character or Paragraph form, with the lists it offers. */
typedef struct {
    BoxField fields[MOST_PROPERTIES];
    char baseline[24];
    const char *positions[5];
    FontLists lists;
} FormatDraft;

extern const int character_properties[];
extern const char *const on_off[];
extern const char *const border_shapes[];
extern const char *const border_styles[];
extern const char *const border_colors[];
extern const char *const shading[];
extern const char *const header_kinds[];
extern const char *const tab_kinds[];
extern const char *const tab_leaders[];
extern const char *const tab_positions[];
extern const char *const tab_buttons[];
extern const char *const starts[];
extern const char *const continues[];
extern const char *const number_styles[];
extern const char *const papers[];
extern const int paper_sizes[3][2];
extern const int margin_properties[];

/* What each does is said in form_fields.c. By their names:
   _value and _read   turn what a field shows into a number,
   _write, _inches    turn a number into what a field shows,
   _allowed, _valid   are 1 if a typed text can be used,
   _choices           are the lists that fields offer,
   _changed           keep fields together that depend on each other,
   _field, _fields    fill in fields before a box is shown. */
int character_value(int field, const char *text, int *value);
int paragraph_value(int field, const char *text, int *value);
/* Used only in form_fields.c, but boxes call them: not private, because DOS may have to load them first. */
int character_allowed(int field, const char *text);
int paragraph_allowed(int field, const char *text);
void step_size(char *text, int direction);
void setup_field(BoxField *field, const char *label, const char *heading, int kind, const char *const *choices, int (*allowed)(int, const char *));
void character_fields(FormatDraft *draft, const int *common, const int *first);
void paragraph_fields(BoxField *fields, const int *common);
int choice_number(const char *const *choices, const char *text);
void choice_value(BoxField *field, int value);
int percent_read(const char *text, int *value);
void percent_write(char *text, int value);
int border_allowed(int field, const char *text);
void border_changed(void *context, BoxField *fields, int number);
const char *const *position_choices(int field);
int position_read(int field, const char *text, int *value);
int position_valid(int field, const char *text);
int header_allowed(int field, const char *text);
char *number_write(char *text, int32_t number);
void section_inches(char *text, int32_t twips);
int number_read(const char *text, int32_t largest, int32_t *value);
const char *const *section_choices(int field);
int section_read(int field, const char *text, int32_t *value);
int section_allowed(int field, const char *text);
int margin_allowed(int field, const char *text);
void section_changed(void *context, BoxField *fields, int field);
void margins_changed(void *context, BoxField *fields, int field);
void section_field(BoxField *field, const char *label, const char *heading, const char *const *choices, int kind, int32_t value, int measurement);
#endif
