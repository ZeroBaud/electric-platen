/* Lines on the screen while hidden text is left out. That needs the same rules as paper, but on DOS paper_lines.c is loaded where
 * layout_view.c is, and for every row one would push the other out. So the screen has its own copy, loaded together with layout_view.c. */
#define SCREEN_COPY 1
#define paper_leaves_out screen_paper_leaves_out
#define paper_look screen_look
#define paper_width screen_width
#define paper_letter_width screen_letter_width
#define small_capital_size screen_small_capital_size
#define paper_paragraph screen_paragraph
#define paper_place_above screen_place_above
#define paper_begin_paragraph screen_begin_paragraph
#define paper_align_line screen_align_line
#define paper_measure_behind screen_measure_behind
#define paper_run screen_paper_run
#include "paper_lines.c"
