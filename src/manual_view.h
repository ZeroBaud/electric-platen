#ifndef EP_MANUAL_VIEW_H
#define EP_MANUAL_VIEW_H
/* Help > Manual: the user's manual on the whole screen. tools/make_help.c makes its file, ep.hlp, from docs/manual.md.

   The file, with the lower byte of a number first:
     the mark, the numbers of lines and of topics, and the topic that is the index, 2 bytes each;
     for each topic its line, its level (0 for a chapter, 1 for a part of one), 2 bytes each, and its title, filled up with zeros;
     for each line, and for the end of the last one, its place in the file, 4 bytes each;
     the lines in UTF-8. A letter MANUAL_BOLD or MANUAL_CODE begins or ends that look. MANUAL_LINK begins
     a link, then come two digits to the base 64 with the topic's number, the words, and MANUAL_LINK again.
     A line never relies on the one before. */
enum { MANUAL_MARK = 0x4846, MANUAL_HEAD = 8, MANUAL_TITLE = 60, MANUAL_TOPIC = MANUAL_TITLE + 4,
       MANUAL_LINE = 320,    /* More bytes than a line has. */
       MANUAL_WIDTH = 74,    /* The columns of its text, and */
       MANUAL_EXAMPLE = 78,  /* those of its pictures of the screen. */
       MANUAL_BOLD = 1, MANUAL_CODE = 2, MANUAL_LINK = 3,
       MANUAL_DIGIT = 48, /* The digit 0; all 64 are printable letters. */
       MANUAL_TOPICS = 200 /* It never has more topics. */ };

/* Shows it until the user leaves. Returns 0 if the file isn't there or is damaged. */
int manual_show(void);
#endif
