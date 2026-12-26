# Electric Platen design

How Electric Platen works, the choices behind it, and what is planned.
For building and using it, see the [README](../README.md).

Most of this describes the C++ version, which ended with 0.5.0. Its aims, file facts and choices
hold for the [C version](#the-c-version) too; its code layout does not. Its code is in
`archive/cpp`, and paths outside the section on the C version mean the files there.

## The C version

The C++ version converted to C: it must look and behave the same, only what is inside changes. The C++ version took about 2.8 MB with a short
document open. Word 5.5 did its work in the first 640 KB, because it never loaded the document. This
version works the same way.

- **Memory comes first.** On DOS everything must run on a PC with 384 KB: DOS, the program, the screen, all open
  documents and undo. The program is a 16-bit one with no memory extender; more memory is
  not used. All memory is asked for through `memory.h`, so that it can be counted. No floating point: a maths
  chip isn't needed.
- **The document stays on disk** (`document.c`). It is a list of pieces, each a stretch of the opened file or of a scratch
  file that takes everything typed. An edit changes the list, never the text. Places are counted in bytes from the
  start; paragraphs aren't numbered. So no paragraph is too long, and the length hardly matters.
- **The store** (`store.c`) reads files in pages of 512 bytes and keeps the last used ones in memory, 16 KB on DOS, shared by all
  documents. The scratch file is made only when they no longer hold what is new. Room on the disk is taken before it is needed:
  an edit that doesn't fit is refused and changes nothing. If a disk can't be read, the program asks for it.
- **Formats** (`formats.c`) are Word's own bytes, each different one kept once. Which text has which is looked up in the file's own tables.
- **Undo** is a chain of records in the scratch file: what was where before. Its only limit is the disk.
- **Lines** for the screen are worked out when needed. In a very long paragraph they are counted from a place shortly before,
  not from its start, so they may break a little differently after a jump.
- **Page numbers in the text** take as many columns as they have digits. The page count (`pages.c`) keeps where the pages 10, 100,
  1,000 and 10,000 start, and line breaking looks there. After an edit these places move along until the count has been there again.
- **Links** (footnotes, bookmarks, section ends) are places in the text and move with it. Deleting a footnote's number deletes
  the footnote.
- **Cut, copy and paste** bring footnotes along, and bookmarks if both their ends were cut and the document
  hasn't got them any more. Pasted text that ends in the middle of a paragraph takes over the layout found
  there. Replacing a selection, by typing or pasting, is one undo step.
- **Saving** writes in small pieces to a temporary file beside the document, which then takes its place. The old file
  stays as `.BAK`. Damaged formatting tables lose the formatting, not the text, and are a reason not to save.
- **Plain text** (`text_open.c`) opens by what the file holds, not by its name. DOS text stays where it is on the disk; UTF-8 and
  other line ends are translated into the scratch file. It is saved with the letters and line ends it had, unlike in the C++
  version, which always wrote UTF-8 with LF. Text with letters that neither code page 437 nor 850 has shows them as ? and can't
  be saved. A new file is a Word document if its name ends in `.DOC`, else plain text.
- **Page Down and Page Up** move the whole page and keep two rows, with the cursor in its place on the screen, as in Word 5.5.
  The C++ version moved the cursor and scrolled only as far as needed.
- **Formatting** changes single properties inside Word's own bytes and leaves the others as they are. A layout
  for the document's last paragraph adds a plain empty paragraph after it, as Word does.
- **Boxes** look and work as in the C++ version. `dialog.c` has what they share: panel, fields, buttons, keys and
  questions; `box.c` the forms, `drop_list.c` the lists, `file_box.c` Open and Save As. Each system lists folders in its own
  `folder_*.c`. Menus are fixed tables.
- **Saving a Word document as text** keeps its looks on the screen while it is open, as in the C++ version. On DOS, a file
  that is open already is never opened a second time.
- **Pages** (`pages.c`) follow the C++ version's rules: rows to a page from the section's size, breaks, and paragraphs that
  stay together or with the next. A line's page depends on all lines before it, so a list of at most 512 points (4 KB) keeps what
  the count was there; it gets sparser as the document gets longer. The rest is counted while no key is pressed. After an
  edit the count goes on from before it, and ends where it agrees with an old point. Going to a place far beyond
  the count shows it at once, with ? for the page until the count gets there; the C++ version made the user wait.
- **The window** draws only the rows that changed, and doesn't work out again lines that only moved.
- **Parts loaded from disk:** on DOS, opening, saving, the style sheets and most boxes are in `EP.EXE` but not in memory. Open Watcom's own
  loader reads the group that is needed into one shared place; the Makefile lists the groups (`LOADED_1` and on). A private function
  whose address is given away may only be called while its group is loaded, so what calls it (`box.c`, `dialog.c`, `drop_list.c`,
  `edit.c`) always stays in memory. If the disk with `EP.EXE` can't be read, `dos16.c` asks for it and tries again.
- **The screen** has one small interface, `screen.h`, with a file for each system: straight into video
  memory on DOS, ncurses on Linux. PDCurses is not used.
- **Checks:** `make check` does random edits in two documents and undoes them, also on a full disk, presses random keys on
  a made-up screen, opens damaged files, and compares the sums of saved samples with `tests/saved.txt`. The first ones were
  made when the files were still equal to those of the versions before, which had been checked against Word 5.5.
  `tests/pages_check.c` compares the page count after random edits with one made from nothing.
  `make measure` builds a DOS program that measures memory and time.

Limits: a file of about 8 MB, which is Word's own, and 65,535 different formats.

Steps:

1. **Built:** open a Word file, show it in Draft view and scroll. Lines used the whole window at first, and style sheets were not applied.
2. **Built:** typing, undo and saving.
3. **Built:** menus, dialog boxes, selecting text, cut, copy and paste, letter and paragraph formatting,
   and the File menu's New, Open, Save and Save As.

   Then the storage was changed to the one above. `EP.EXE` is 315 KB, of which only part is in memory at a time. On a PC with 384 KB, about 80 KB stay free with the
   165 pages of `demos/SHOPBOOK.DOC` open. On a slow 386 in DOSBox-X a letter takes 20 to 30 ms, Enter and Page Down 40 to 90, Page Up 90 to 160; Word 5.5 takes
   10 to 20, 20 to 105 and 50 to 100. Saving 70,000 paragraphs takes both about 100 seconds.
   **Speed work since:** a key no longer waits for pages that are counted in the background. Draft counts one line at a time, Layout stops
   in the middle of a page when a key comes, and a page number far ahead is filled in later. A typed letter keeps every row it doesn't
   change, also beside positioned paragraphs. `scan.h` goes through words and looks for paragraph ends in assembly language on DOS, about one
   and a half times as fast as C; `scan.c` says the same in C for other systems. On the slow 386, before, now and in Word 5.5: a letter on the
   title page of `demos/SHOPBOOK.DOC` right after opening it 100, 60 and 50 ms in Draft, and 390 and 120 ms in Layout; the slowest Page Up from
   its end 2,080, 550 and 210 ms; a letter in `demos/HANDBOOK.DOC` 30, 20 and 20 ms.
   **Borders:** a paragraph with borders that is partly beside a positioned one is as narrow as its narrowest row everywhere, and the space
   before it is outside its frame, both as in Word 5.5. **Better than Word 5.5 and the C++ version:** where the frames of two rows of a table
   touch, their lines are joined. The file stays the same.
   **Built since:** Format Tabs, Tabs on Ruler, Borders, Section, Margins, Header/Footer and Position. They give the same
   files as the C++ version. A layout changed on the very last paragraph adds an empty paragraph after it, as in Word 5.5,
   because the file can't hold it otherwise; the C++ version lost it.
   Also the lists of fonts and sizes and Printer Setup. `printer.c` reads a description once and keeps only the fonts' names;
   printing will read the letter widths when it needs them. Without the folder `printers` the built-in TTY is used, so `EP.EXE` still
   works alone. `settings.c` keeps the chosen printer in the same `ep.ini` as the C++ version and leaves its other lines alone.
   Also the simple inserts: Break, Footnote, Annotation, File, Bookmark, Page Numbers and Picture (`insert.c` changes the document,
   `insert_boxes.c` asks, `insert_commands.c` connects them to the menu). A file whose letters the document's code page
   lacks is refused. If the file uses another style sheet than the document, a message says that its styles now follow the document's.
   **Agreed difference:** Format Character of a selection that isn't all alike shows `[-]`, or an empty field, for what is mixed; the C++
   version showed the first letter's setting. In every box a mixed check box goes from `[-]` to On, Off and back to `[-]`, which
   leaves the text as it is. Word 5.5 shows `[-]` too, but then for every check box.
   Also Index Entry, Index, Heading and Table of Contents. `entries.c` finds and makes the marks, `lists.c` makes the lists, `list_boxes.c`
   asks. A list can be longer than memory: its text and the entries are in the scratch file, and an index is sorted there. As a list can
   move the pages it names, it is made again until the numbers stay the same, at most five times. **Differences from the C++ version:** if an
   old list has lost its last line, a new one is made, where the C++ version could replace the text up to the next list's end. The very last
   paragraph keeps its own look when a list is added at the end. The numbers are those of Layout view's
   sheets, whichever view is on. Beside a frame at a page's end the C++ version's index could name the next page; this one doesn't.
4. **Built:** pages, sections, columns, headers and footnotes. Draft view has page numbers, page rules and paragraphs that stay together
   (`pages.c`). View > Layout (Ctrl+L) shows the printed sheets: columns side by side, frames with text around them, headers, footers and
   page numbers in their places. The choice is remembered. `sheets.c` lays out sheets by the C++ version's rules, and `layout_view.c`
   draws them and moves the cursor. Only the last two sheets are kept, and of all others where they start; most letters typed move no
   line, and then nothing is laid out again. **Differences from the C++ version:** from page 10 on, a page number in a header keeps its
   place beside the word before it; Page Down and Page Up move by a screen, as in Draft view, and
   pass over screens without text.
5. **Built:** style sheets, with Attach, Apply, Record and Define Styles. `style_sheet.c` reads and writes them, `styles.c` keeps the
   versions that undo may need, `style_files.c` knows the files, and the boxes are in `style_commands.c`, `style_boxes.c` and `style_forms.c`.
   **Better than the C++ version:** a section whose looks come from a style can be changed directly, as paragraphs can; the C++ version
   refused. Enter carries bold and the like on to the next paragraph.
6. **Built:** the mouse, for all that the C++ version used it for, in the window and in every box. `mouse.c` has what all parts share,
   `window_mouse.c` the main window. DOS uses the mouse driver (interrupt 33h), and the wheel if the driver is CuteMouse. `mouse = off` in
   `ep.ini` leaves the mouse alone. After scrolling with the mouse the cursor stays where it was; the next key goes back to it.
   **Differences from the C++ version:** the first click or key in the status bar's list of styles isn't lost; a click beside the text counts
   as one on the nearest end of the line.
   Also Search, Find Next and Replace: `search.c` finds and replaces, `search_commands.c` has the box. A table says for each letter whether a match
   can start with it, so the 165 pages of `demos/SHOPBOOK.DOC` are searched in about 3 seconds on a slow 386; Word 5.5 takes 4 to 5.
   Replace All is one step for Undo. Each replacement is an edit of its own: 7,553 in that document take over a minute there, where Word 5.5
   stopped for lack of memory. Finding a place in a long text now begins where the last edit was. **Better than the C++ version:** replacing says if
   the new text has a letter that the document can't hold.
   **Built:** Preferences with its Colors box, and About (F1). All choices of View are remembered in `ep.ini`, under the C++ version's
   names, so both versions can share the file. It is read once at the start, and a changed choice writes it once, however many settings
   that touches: DOS may have it on a floppy disk. Lines that EP doesn't know stay as they are. The boxes, the file, the 23 color schemes
   and their arithmetic are one group that DOS loads when needed (`LOADED_14`; `-zc` puts its tables there too). Only the view's choices,
   the chosen colors and the two tables for the screen stay in memory. `color_schemes.inc` was made from the C++ version by
   `tests/cpp_colors.cpp`, and `tests/colors_reference.cpp` compares every scheme with it. On a VGA screen each scheme loads its own
   sixteen colors; a terminal shows the nearest of its 256, where the C++ version used more than sixteen at once.
   **Built:** the start-up screen, simpler than the C++ version's picture: a box with a small typewriter, as `start_screen.c`. It shows
   for three seconds if no file is named; any key ends it and does nothing else. About shows the same box, with the version.
   **Built:** Printed Line Breaks. Lines in both views break where the chosen printer will break them, and may run into the margin.
   `printer.c` keeps the letter widths while it is on, 5,632 bytes for PDF. Columns, lines beside frames, pictures and paragraphs whose
   looks come from a style keep the screen's breaks, as in the C++ version. How far the longest line runs out is known only for the lines
   seen so far, so the page can move aside when a longer one comes into view: finding it beforehand would mean reading the whole document.
   **Better than the C++ version:** after a frame ends, the lines break as printed again at once. `tests/breaks.md` tells how it is checked.
   **Asked for by the maintainer, 2026-12-25:** Preferences gets a switch to show or hide hidden text, such as the `.c.` and `.i.` marks,
   as Word 5.5 had. The C++ version always showed it. It must take the letters out of the lines, so it changes line breaks and pages.
7. **Built:** Print Preview and Save as PDF, as pieces that are loaded only when needed. `print_pages.c` puts the document on
   pages as they print, with `paper_lines.c` for lines by the printer's letter widths. A page is first listed (`page_list.c`) and then
   drawn from the list, so that the code for laying out and for drawing needn't be in memory together. `page_image.c`,
   `letter_shapes.c` and `picture_image.c` draw the dots; `graphic_preview.c`, `text_preview.c` and `pdf_command.c` are the commands.
   The dots are the same as the C++ version's, except where frames and tables were improved before (`make check` compares them).
   There is no floating point; on DOS some sums use single 386 instructions (`small_math.h`).
   **Better than the C++ version:** the preview opens before all pages are counted. Save as PDF is new: it had been left for later.
   It writes the same file on DOS and Linux. **Asked for by the maintainer, 2026-12-26:** Preferences > Preview Screen also has a
   quality. Quick, the usual one on DOS, puts letters at whole dots and draws pictures grainy; Fine draws as the C++ version does.
   It is kept as `preview_quality` in `ep.ini`, and the screen as `preview_screen`.
   On the simulated slow 386 (384 KB, 3000 cycles) a page of text takes about 4 seconds in Quick, a full page in three columns with a
   picture 8. With the preview's code, 52 KB stay free with `REPORT.DOC` open and 44 KB with `SHOPBOOK.DOC`, 15 KB less than before it;
   typing takes as long as before.
   Colors go to a VGA through the BIOS: DOSBox-X's TrueType screen doesn't notice those written to the card directly.

With this the C version can do all that the C++ version could, and became 0.6.0. Printers and Print Merge come next, also as loaded pieces.

## Aims

- A word processor that feels like the DOS word processors of the 1980s,
  Word for DOS 5.5 in particular: keyboard-driven, menus, a page-aware
  editing screen.
- It prints properly on whatever printer it's given, as word processors of
  that time had to: daisywheels, 9- and 24-pin dot-matrix printers, lasers,
  and today's printers. What is marked bold prints bold, or the nearest the
  printer can manage; page breaks fall on the perforations; a letter comes
  out ready to tear off.
- It reads and writes Word for DOS documents, so old files can be used and
  new ones open in Word for DOS.
- The same program runs on Linux, Windows and MS-DOS.

Not aims: Word for Windows `.doc` files, a mouse-driven graphical interface.

## Platforms

- `src/core` (documents, layout, files, and later printing) uses only
  standard C++20: no operating-system calls, no extra libraries.
- The screen uses curses: ncurses on Linux, PDCurses on Windows and DOS.
  Calls that only ncurses has stay inside the screen code.
- Each system shows the best it can: 256 colours, shading and real italics in
  Linux and Windows terminals. Nothing is held back because plain DOS text
  lacks it. Symbols and shades live in one table each, with a stand-in for
  screens that can do less; DOS gets its own drawing of the same design.
- Printing will go to the printer port on DOS, the print spooler on Windows
  and CUPS on Linux.
- MS-DOS means a 386 or newer. The C version is built with Open Watcom as a 16-bit
  program; the C++ version was a 32-bit one built with DJGPP. The DOS builds have run in
  DOSBox-X only, not yet on a real PC.

## Screen

For desktop and laptop computers: the smallest screen is 80 columns by 25 rows,
the standard DOS screen. Phones are not a target.

Modelled on Word for DOS 5.5:

```
 File  Edit  View  Insert  Format  Utilities  Help          menu bar
 Font:[Pica 10 cpi]  Size:[12 pt]   ◄ ↔ ► ≡   B  I  U          ribbon
┌──────────────────────── LETTER.DOC ───────────────────────┐
│Dear neighbor,                                             ↑  document
│                                                           ▒  window with
│Thank you for ...                                          ▒  scroll bars
└←▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒→┘
 Pg1 Li1 Co1             <F1=Help>              Electric Platen  status line
 Opens an existing document                                    help line
```

- Pull-down menus: Alt plus a letter opens one; Esc or F10 selects the
  menu bar, for terminals that don't pass on Alt or function keys. Commands not built yet are shown greyed out, so the
  menus already have their final shape.
- Mouse support is built: document click/drag/word selection in Draft and Layout,
  menus, ribbon, dialogs, lists and both scroll bars. Pointer hits use the drawing's
  cell bounds and Layout's existing position mapping. Keyboard access remains complete.
  Mouse is on by default and saved with the view settings; disabling it releases
  terminal capture immediately. Linux uses ncurses with button-event tracking and
  SGR coordinates; native PDCurses movement is kept behind curses.hpp. Presses are
  paired by elapsed time without delaying single clicks. Direct DOS video writes
  hide the mouse driver's pointer once; it returns when the mouse is used.
- Dialog boxes share a screen-independent key policy and one button-row renderer.
  The common keyboard rules are described in [Use](../README.md#use).
- Automatic page boundaries are solid rules labelled "page N" near the
  right end. User page breaks are solid rules labelled "page break".
  Section breaks are double rules, centred around "Section 2: 4 columns"
  (or "1 column"); a final break with nothing following says "End of section N".
  Each explicit break occupies its own line, even inside a paragraph, and
  reverses when selected. Section labels stay visible when scrolled sideways. The rule characters exist in DOS code
  page 437.
- View toggles the ruler, ribbon and status bar. Preferences groups display
  check boxes with an uncommitted draft until OK. Defaults, keys, symbols and
  the per-platform settings paths are described in [Use](../README.md#use).
  One geometry calculation assigns all reclaimed rows and columns to text;
  scroll bars share border cells. Temporary menus and messages overlay text.
  The ruler and text share horizontal page coordinates. Non-printing symbols
  replace screen cells without entering layout or changing document data.
- Settings parsing and formatting use standard C++ in the core; the UI chooses
  the file location and saves through `write_file`. Unknown lines survive for
  future settings; failed saves leave live choices active.
- Preferences > Colors edits every screen part in a nested draft with a live
  sample of the selected part below a lettered colour grid beside the part list.
  Tab visits Scheme, Part and the three buttons, opening on Part. Colour letters
  apply immediately; uppercase chooses background where the part has one.
  Bold and Underline offer s for inheritance. The list retains its selection bar.
  Core contrast warnings use standard VGA relative luminance below 3:1, plus
  green/blue pairs because terminals often draw green darker. Yellow/blue is exempt:
  VGA yellow is brown, but most terminals draw it much lighter.
  Reset restores only the current part from the
  last chosen scheme. Colors OK saves independently of Preferences cancellation.
  Preview and swatch pairs are private and fit an eight-colour terminal's 64 pairs;
  monochrome terminals show colour names. Platen is the default, with named 256-colour shades and explicit terminal fallbacks; Blue,
  Black and Black and White retain their original rendering alongside nineteen additional schemes.
  The grouped scrolling scheme list previews the whole screen and restores the draft on Cancel.
  Twelve base RGB colours per scheme derive the shades and readable inks; display uses
  nearest fixed 256-colour entries without changing the terminal palette. The latter uses the
  monochrome formatting attributes. Core data names sixteen DOS colours and the Platen shades,
  parses settings and rejects invisible foreground/background choices. Breaks
  and formatting inherit the document background. The screen checks runtime colour and pair limits; OK applies the
  palette without restarting.
Colour display uses sixteen colours when both COLORS and COLOR_PAIRS permit it.
Otherwise bright colours reduce to their base colours for display only; a collision
uses white text (black on white). Saved colours never change during this reduction.
The original eight names remain stable; yellow is not renamed brown because its
appearance depends on the screen palette. Bright black is named dark grey.
Bold and Underline inherit document text unless assigned an explicit colour.
Existing formatting kinds keep their colour when either attribute is added; when
both optional colours apply, bold wins. Terminal attributes remain attached.
DOS uses bright cyan for underline, behind the settings-path platform check. DOS bold brightens text, so an already bright
formatting colour cannot also visibly brighten for bold.
Blue uses bright green for double underline and section breaks, and bright magenta
for combinations.
Blue changes strikethrough from red to bright red and hidden from black to
dark grey. Black changes only hidden from blue to dark grey. Other defaults stay
as before, apart from the DOS underline default. Preview rules use the editor's
CP437 solid and double line characters.
On DOS with VGA, `choose_screen_colors` picks sixteen exact shades for the scheme in
use and the screen layer loads them; other DOS screens use the standard sixteen.

Speed is part of the design: a 386SX without a maths chip must keep up with typing.
Only changed rows are drawn, only the changed paragraph is laid out again, and
the program's own arithmetic uses whole numbers. Tests compare the quick layout with a
full one after random edits.

Shortcut letters use Menu letter colour and underline, retaining the item's
background. Highlighted letter defaults to bright yellow in the four original schemes
and is saved as `color_highlighted_letter`. A letter matching its background
uses the item's text colour instead. Black and White and terminals without
colour use bold and underline. Disabled items have no shortcut emphasis.
In Colors, a-p sets foreground and Shift+letter sets background wherever focus is.
R or Alt+R resets the part; Scheme and Part are reached with Tab. Alt+colour letters do nothing.

- Only the style is copied: no Microsoft names, text or artwork.

## Documents and files

The document is a list of paragraphs. Every character and paragraph also
carries its formatting exactly as Word for DOS stores it, so formatting read
from a file survives editing and saving. Character formatting can also be
changed through Format Character.

Format Paragraph edits direct paragraph alignment, left/right/first-line indents,
line spacing, space before/after, keep together and keep with next. Its reusable
form combines editable measurements with the existing drop lists and shared
dialog keys, mouse routing and buttons. It fits 80x25. The form shows inches
with an integer decimal conversion that round-trips every twip; cm and pt are
accepted too. Mixed fields start empty; untouched and cleared fields make no
request. Both touched selection endpoints count, even at offset zero. A whole
accepted form is one undo step; unchanged forms make no history entry.

Paragraph edits intern only changed property bytes, preserving unrelated bits
and tails. Their storage evidence and prefix expansion rules are recorded in
[the format coverage](reference/word-doc-format/COVERAGE.md#paragraph-editing).
Styled paragraphs without a readable attached sheet are refused atomically.
With a sheet, direct edits freeze its resolved properties and retain the style number.
The side-by-side flag is preserved but its editing and display are unfinished;
the dialog says it is unavailable. Header/Footer and Position have their own boxes.

Both views use their existing fixed-cell approximation for indents, alignment
and spacing. Keep flags mark paragraph boundaries in cached wrapped lines.
Pagination looks ahead at most one body/column height; a chain larger than that
can split, and explicit breaks override keeps. Layout avoids balancing columns
when that would separate a kept group. Editing a following paragraph or widening
a page-number field invalidates earlier keep decisions within the same bound.
Ordinary typing still rebuilds only its changed paragraph; movement and scrolling
do not inspect document text for keep properties. Actual 386 timing remains untested.

Format Tabs stages Set, Clear and Clear all on property records alone, sharing
the reusable form's extra action buttons and dependent-field refresh hooks.
Selecting a stop loads common kind/leader values; missing or differing values
are blank. Only edited fields apply, independently to each paragraph. A move
retains its complete four-byte descriptor, including flags and the alignment
character not exposed by the box. Duplicate destinations and a twentieth stop
are refused before any document mutation. OK applies the complete draft as one
Undo step, including a pending edit; Cancel discards it. The existing ruler,
tab layout and leader drawing handle the result in both views. No tab editing
work is added to typing or scrolling. Styled paragraphs require a readable attached sheet before their tabs can be edited.

Format Borders shares the form and mixed-field rules. It edits kind, style,
four effective sides, shading percentage and the eight named border/shading
colour identities established by MS 1989. Editing a box side converts it to
chosen sides while retaining the other three; an explicitly selected None or
Box overrides side edits. All changes form one history step and preserve other
PAP bits, including running heads, position flags, tabs and opaque suffixes.
The existing border geometry updates both views, including joined boxes.
Shading mixes ink into the scheme's own page colour (black ink shows as the
text colour), so more shading always stands out more, on dark pages too. It
keeps text readable and uses independent cached colour pairs, so one paragraph cannot recolour another. Smaller screens
pattern blank cells with the appearance table's CP437 shades. The screen's
colour/pattern approximation changes no file data and adds no work to ordinary
unshaded typing. Actual printer output and Word rendering remain untested.

Section geometry operations live in `src/core/section_formatting.cpp`, separate
from paragraph formatting. This file move preserves the reviewed Margins behavior.

Format Margins uses the shared form for top/bottom/left/right margins, gutter,
mirror margins and Letter/Legal/A4/custom dimensions. Mixed fields remain blank;
only edited fields apply. Section targets are their ending breaks, with the final
section held separately. The existing LastSection history restores absence of
properties on Undo; the operation prevalidates all targets and records one step.
Styled sections are refused. Dimensions derive from SEP column widths, count and
gap, and text height; columns stay equal, and the few twips left over go to the right margin. A4 rounds
210 by 297 mm to 11906 by 16838 twips. Measurements use integer arithmetic.
Both views and the ruler rewrap immediately, including text typed afterwards;
Layout keeps the page's printed width at every window size, so lines break as on paper;
a wider window only leaves more room around the page. Ordinary
typing adds no section scan. Layout paints each page at its paper's width, side margins
included, on black, and centers it; 80 columns cut a Letter page's margins short. Without
colors, or where the scheme's page is nearly black, lines mark the page's edges instead.
Top and bottom margins stay one row each unless running text needs them. Mirror
margins are stored but not shown alternating.
No demo was changed; NEWSLET would suit a margin/page-size example.

Format Section edits the documented SEP start, column count/gap, page start/style,
line-number enable/restart/interval/distance and footnote placement fields. A missing
field preserves each target section's own value; the operation is one atomic history
step using ending breaks and LastSection. Column changes repartition the previous
whole text width, retaining margins and giving leftover twips to the right margin.
No column separator field is established by the references, so none is offered.
Numbering and footnote placement are saved but not shown. Draft remains one column:
new-column starts use its next page; same-page and odd/even starts use cached policy.
The policy is measured with widths, without a new document scan during typing or
scrolling. Layout keeps the printed width and its column/start placement.
An imported terminal section's implicit empty mark is not an extra section target.
In a Word file the last section ends with a break too. Opening takes that break out of the
text, so typing at the end stays in the same section, and saving always writes it.
NEWSLET suits a column/start demo; REPORT suits numbering. Demos were not changed.

**Word for DOS (`.DOC`).** Word 1.0 to 5.5 share one layout with Microsoft
Write: a header, the text, then 128-byte pages of character and paragraph
formatting. The sources, and every place where they disagree with real Word
5.5 files, are in [reference/word-doc-format](reference/word-doc-format/README.md).
Currently kept: text, character formatting, paragraph formatting, the header's
style-sheet name, printer name, code page, DOP options and checksums, and
fAsvFormatted. The input header is not retained; saves rebuild it with version 3
and no pagination caches. Section properties and summary fields are decoded and rebuilt too.
Not kept yet: footnote links and bookmarks. Those tables contain text positions
that must be rebuilt after editing; the user is warned when a file has them.

**Plain text.** Read as UTF-8, or as DOS code page 437 when not valid UTF-8.
Written as UTF-8.

**Choosing the format.** Opening goes by the file's contents. Save keeps the
document's format. Save As recognises DOC and TXT endings and changes those
endings when the format changes. Missing endings are added on acceptance, except
when saving under the document's existing name. New documents start as Word.

User page breaks start the following text on line 1 of the next numbered page.
The break rule belongs to the page it ends and does not consume a body line.
Section breaks currently do the same; same-page sections await page formatting.
Insert > Page Break replaces selected text and ends the paragraph, keeping the
typing format. Backspace and Delete remove it as one character. ncurses does not
provide a distinct Ctrl+Enter key here, so no shortcut is assigned.
Word files keep inserted breaks. Plain text writes character 12, but opening
plain text still drops it.

Open and Save As have scrolling folders on the left and files on the right,
with all file types shown as radio choices below. Alt+N, Alt+D, Alt+F and Alt+T focus the name, folders,
files and type. Enter opens a folder or accepts a file; moving through the files
fills in the name. Open filters documents, Word, text or all files without
restricting typed names. Its filter lasts until exit. Save As lists the chosen
format. Jump targets are discovered without accessing their destinations.
The boxes grow slightly on larger screens; long names and breadcrumb paths show ellipses. Files show cached sizes and modification dates from the listed folder.

Open remembers the last folder browsed in Open or Save As, including cancelled
dialogs, for the current run only. A startup file or a typed file path also sets
that folder. Save As uses the document's folder when named, or the remembered
folder when unnamed. An unavailable remembered folder falls back to the startup
folder.

**Testing.** The tests use the 13 sample documents from Microsoft's free Word
5.5 download, which are not included in this repository
([how to get them](../tests/samples/word55/README.md)). Saving an unchanged
sample reproduces Word's text byte for byte and reads back with identical
character and paragraph formatting; section identity and properties also survive saving.
Whether Word itself opens Electric Platen's files has not been
tested.

Editing commands use Ctrl+Z (Undo), Ctrl+Y (Redo), Ctrl+X (Cut), Ctrl+C (Copy),
Ctrl+V (Paste), Ctrl+A (Select All), Ctrl+F (Search) and F3 (Find Next).
Replace is in Edit; Ctrl+H is available only on native Windows and DOS ports,
since terminals send Backspace for that key. Ctrl+N, Ctrl+O and Ctrl+S create,
open and save; Ctrl+Q exits. Menus show the active bindings at the right.

Undo keeps changed paragraphs, including their opaque formatting bytes, within
a 4 MB history budget; the newest change can always be undone.
Typing and repeated deletion are grouped;
movement and other edits start a new step. Saving keeps history and marks the
saved state; New and Open clear history. The program clipboard survives both.
Search stays within paragraphs, wraps at either end and supports case and whole
word options, including CP437 accented letters. Replace takes the first matched
character's formatting. Replace All is one undo step and never searches its own
replacement text. Search options and texts last until exit.


## Printing

### Printer descriptions

The print engine is generic. Each printer is a **printer description**: a
readable text file, written from the printer's manual. Adding a printer means
writing a file, not changing the program, as Word for DOS did with its `.PRD`
files. A description holds:

- **Identity and sources:** name, emulation, and for every code the manual
  and page it came from, marked documented, emulated or tested on paper.
- **Job start and end:** setup bytes and the final form feed.
- **Fonts:** name, pitch or width table, height, selection codes.
- **Attributes:** bold, underline, italic, double width and height,
  superscript, subscript, strikethrough: on and off codes, or missing.
- **Combinations that don't work** on that printer.
- **Characters:** which code page byte prints each character, substitutes
  (`£` as `GBP`), and characters built from two with a backspace.
- **Movement and paper:** line spacing steps, fine horizontal moves,
  backspace, form length, printable width, margins.

### The engine

- Lays out pages with the chosen font's real widths, and justifies with fine
  spacing where the printer allows.
- Falls back when a printer lacks something: bold becomes overstrike
  (character, backspace, character), underline becomes backspace and `_`,
  italic becomes underline, missing characters become their substitutes.
- **Print preview** shows the pages as pictures, with real letters, sizes and
  pictures, wherever the screen can do that. Other screens get it as text: every
  line where it will fall, attributes shown with terminal attributes.
- **Save as PDF** treats PDF as one more printer: the same pages written to a
  PDF file with the standard PDF fonts, so it works everywhere.
  It is also the way to reach modern printers.
- Every job ends with a form feed and is titled `Electric Platen`, so other
  programs sharing a printer can recognise its jobs.

### Built so far: pages and preview

`core/print_pages` turns a document into printed pages: runs of letters that look alike, and
shaded areas, placed in twips from the paper's corner. Outputs get only these, so PDF, printers
and Windows' own printing can share them. It uses Layout view's line and page breaks. Hidden text
and optional hyphens are first left out of a private copy, which can move those breaks, as on paper.
File > Print Preview draws the pages. For now:

- With the PDF printer, lines break by the real widths of Courier, Helvetica and Times at their sizes
  (`printers/pdf.epf`). TTY's letters are all a tenth of an inch wide, as on screen.
- Lines are a sixth of an inch high. Word's automatic line spacing adds whole lines above taller
  letters; other spacings are kept as they are, so large letters can touch the line above.
  Beside a frame no lines are added.
- Small capitals print at four fifths of the size: our own choice.
- The text preview narrows its columns when letters are small, so that a line fits. Words wider on screen
  than on paper push on those after them; places are exact on paper, not in the preview.
- The editor breaks lines by screen cells, so its page count can differ from the preview's, unless
  View > Printed Line Breaks is on. Then lines break by the chosen printer's letter widths, with
  one cell to a letter: long lines run into the right margin, and the sheet widens if they need it.
  In Layout, columns side by side and text in or beside frames keep the screen's breaks, because a
  longer line would cover its neighbour. It changes nothing with TTY, whose letters are all one width.
- Footnotes print where Layout shows them, at the end, not at the foot of their page.
- The graphical preview draws PCX pictures and Word's screen captures (`.SCR`, a PCX file with
  another first byte). Others, and files that can't be found, stay a box with the name, as all do in
  the text preview. More kinds of pictures are a later milestone; they should always show.
- A page number that rounding puts on a footer's line moves to the next line towards the paper's edge.
- The text preview shows strikethrough as underlining, and raised, lowered or larger letters as plain.

### The graphical preview

`core/page_image` draws the print engine's pages in dots, with one list of 232 colors, and
`core/letter_shapes` draws letters from the TrueType files in `fonts/` (Liberation, whose letters are
as wide as Courier's, Helvetica's and Times'; see its README). Both use whole numbers only, for a 486
without a math chip, and read letters from the file as they are needed. `ui/graphic_screen` shows the
result; `ui/graphic_preview` is the window. A printer's description says which shape stands for each
of its fonts. A printer with one kind of letter shows only that, as it prints.

- Terminals: Sixel, asked for when the preview opens. The page is as wide as the window, up to 150
  dots to an inch; W shows whole pages. Only strips that changed are sent again.
- tmux: works when it knows the window's size in dots. Windows' ssh reports 640 by 480 for every
  window, which would shrink the pages. Then the pictures go past tmux if `allow-passthrough` is on,
  with Windows Terminal's 10 by 20 dots to a character; otherwise the text preview says how.
- The place of letters in their line and the widths of borders are our own choices.
- DOS: `ui/dos_graphics` switches the video card to graphics and draws the title and keys into the
  picture; the text screen, its rows and colors come back afterwards. The mouse is off meanwhile.
  Modes: 640x350 and 640x480 in 16 colors, and through VESA 640x480, 800x600 and 1024x768 in 256.
  With 16 colors, six are grays for smooth letters and other colors are mixed from dots.
- Preferences > Preview Screen on DOS chooses the mode, among those the card reports; Automatic takes
  the best up to 800x600. A new mode shows a test screen and goes back by itself unless Enter is
  pressed within ten seconds, because the card can't tell what the monitor can do. `ep.ini` keeps it
  as `preview_screen = 640x480x16`.
- Each kind of card is one class behind `GraphicScreen`, inside the program. Word 5.5 had a driver
  file for each card, but VESA made one driver do for most of them. Others, such as Hercules or
  Tandy graphics, can be added there.
- Tested in DOSBox-X as an S3 SVGA and as a plain VGA, not yet on a real PC, nor on an EGA. At about
  a 486's speed, without a math chip, the first page takes some three seconds.

### Printer families planned

| Family | Examples |
|---|---|
| Plain teletype | Any printer, any text queue |
| Teletype with backspace | Daisywheels, most dot-matrix printers |
| Epson FX (9-pin) | Epson FX/RX/MX, Okidata in FX mode, Star, Panasonic |
| Epson LQ (24-pin) | Epson LQ series and compatibles |
| IBM Graphics / Proprinter | IBM printers and compatibles |
| Tandy DP | Tandy DMP series |
| Okidata Microline | Oki printers in native mode |
| Daisywheel (Diablo 630) | Diablo, Qume, NEC Spinwriter |
| HP PCL | LaserJet and compatibles |
| PostScript | PostScript lasers |
| Modern printers | Through PDF and the operating system |

The first descriptions are those that can be checked on real paper: teletype,
teletype with backspace, Tandy DP and Epson FX. The rest are written from
manuals and marked "documented, not tested" until someone prints with them.
Word 5.5's own printer files list which printers and fonts Word supported;
they are used only as a checklist, never as a source of codes.

## Fonts

- The Format Character dialog lists the fonts of the selected printer.
- The screen shows every font in the same terminal cells; the ribbon names
  the font and size. The editor still wraps in terminal cells; physical font
  widths and printer pagination belong to the printing engine.
- A description names a stand-in for font numbers its printer hasn't got. The
  print engine uses its widths; telling the user about it is still to come.
- Font identity is Word's printer-relative font code (`ftc`, 0–63), kept in
  the document unchanged. Each printer description assigns those codes to
  its fonts; the screen resolves names through the selected description.
  Selecting a printer never rewrites document formatting. Unknown numbers
  are shown as `Unknown font N`; substitution is for the printing engine.
- File > Printer Setup selects a fonts-only `.epf` description, default TTY.
  See [the description format](../printers/README.md). TTY's single nominal
  fixed-cell font is an editor convention, not a verified Word driver mapping.
  Hardware font mappings and selection codes await cited evidence.
- Shift+arrows and Shift+Home/End extend a selection (reverse video).
  Format > Character edits the selection, or sets formatting for subsequent
  typing. Unchanged dialog fields preserve mixed formatting. Ctrl+B toggles
  bold, Ctrl+T italic, Ctrl+U underline, Ctrl+D double underline and Ctrl+K
  strikethrough. Ctrl+I remains Tab. A shortcut turns its attribute off when
  the whole selection has it, otherwise on for all, keeping the selection.
  Without a selection it toggles the format for subsequent typing.
- Format Character provides bold, italic, underline, double underline,
  strikethrough, small/all capitals, hidden, superscript/subscript, font and
  half-point size. The preset baseline shifts are +3/-3 points (editor
  choices, not claims about Word's defaults); custom imported shifts survive.
  Bold and underline keep their terminal attributes. Formatting kinds select
  editable palette entries; small capitals and raised/lowered share one entry,
  and combinations have another. Small capitals
  still show as capitals; all capitals alone needs no colour. Selection stays
  reverse video. Without colour, italic falls back to underline when needed,
  strike uses underline, and small capitals, raised/lowered and hidden text
  use dim. These are fixed-cell approximations;
  the exact properties are saved in Word files. Plain text saves text only.
- Double width has no verified Word CHP mapping in the available sources or
  samples; no new bit or printer code is invented for it. Named style-sheet
  editing and physical rendering remain outside this milestone.

## Markdown

`.md` files open and save as plain text, unchanged, with syntax highlighting
on screen (headings, emphasis, code, links, lists). Printing a Markdown file
prints the formatting, not the symbols: headings bold or double width,
emphasis as the printer's bold and italic, code in a fixed-pitch font, through
the same printer descriptions and fallbacks.

## Code layout

```
src/core/     no terminal code; tested on its own
  utf8        text as Unicode code points
  codepage    DOS code pages 437 and 850
  document    paragraphs and their formatting; editing operations
  layout      word wrap, page breaks, how characters are shown
  editor      cursor, movement, editing commands, open and save
  textio      plain text, file reading and safe saving
  worddoc     Word for DOS read and write
  character   CHP field changes that preserve unrelated bits
  printer     fonts-only description reader and font labels
  settings    display preferences and plain-text settings, keeping unknown lines
src/ui/       curses screen: menus, dialogs, document window
tests/        tests (a small built-in runner; no test library needed)
printers/     printer font descriptions (printing fields to come)
```

## Roadmap

This was the C++ version's. The order of work is now in [The C version](#the-c-version).

Done:

1. Editor core: typing, movement, word wrap, page breaks, plain text.
2. Word 5.5-style screen: menus, dialogs, document window, status line.
3. Word for DOS files, with formatting kept.
4. Character formatting and fonts: selection, Format Character, terminal
   attributes, live ribbon, printer font descriptions and Printer Setup.
   Formatting colours and five character shortcut keys are also built.
   Double-width mapping remains unverified (see Fonts).

   Built since, outside this order: Draft and Layout views, the mouse, colour schemes, the DOS
   build and the whole Insert and Format menus, with page numbers, header/footer, position and styles.

Next:

5. Printing engine: the description format, fallbacks, print preview, and
   the first descriptions.
6. More printers, starting with Epson FX.
7. Markdown.
8. Save as PDF. Built, before the printers.
9. Comfort: word count and spelling.
10. Later: summary information in Word files; the Windows build.
11. Later: an installer for DOS. It asks for the folders and the usual choices, such as printer and
    screen, and writes them to `ep.ini`. EP's own files get folders of their own: style sheets, printers,
    fonts, and later language files for spelling. `ep.ini` stays plain text that can be repaired by
    hand; a line EP doesn't understand must never keep it from starting.

**Done: open and save Word 5.5 files without losing anything**, checked in
Word 5.5 with files saved unchanged and after an edit. Everything in the file is read into the document,
kept right while editing, and written from the document: the file that was
opened is never copied. What is known and still open is in
[COVERAGE.md](reference/word-doc-format/COVERAGE.md).

To do (not yet placed in the order above):

- Built: Insert > Break, one box for page, column and section breaks.
- Built: Insert > Footnote, without a box: it numbers the note and goes to its text at the end
  of the document. Numbers start again in each section, as in Word 5.5. Still to do: notes at
  the foot of their page in Layout, and marks other than numbers.
- Built: Insert > File. It pastes the other file, so notes, bookmarks and sections come along.
  Its last section takes the page layout of the place it lands in. It is a copy, not a link.
- Built: Insert > Bookmark: add, move, go to and delete. We found no description of Word's
  rules for names, so ours are cautious: letters, digits and _, starting with a letter, at most
  31 characters. Names that differ only in capitals count as the same.
- Edit > Go To, and File > Close.
- Built: Insert > Picture. It writes the link Word writes, in a centered paragraph of its own. The
  kind and shape come from the file's first bytes. A file below the document's folder gets a short
  name, so both can move together. To do: change the size of a picture that is already there.
- Built: Insert > Annotation. A note with its writer's mark, numbered with the footnotes as in
  Word. The box remembers the mark until the program closes. Deleting the number leaves the mark
  in the text, as Word does.
- Built: Insert > Index Entry, Index, Heading and Table of Contents. The marks and the finished
  lists are Word 5.5's own, so either program can update the other's. Word leaves the marks to be
  typed and hidden by hand; ours are made in a box. Beyond Word: dotted lines, and a table of
  contents can go at the cursor, where Word always adds it at the end. A new index starts a page.
  To do: the lists count pages as shown, with the hidden marks taking up room; when printing leaves
  hidden text out, lines and so pages can shift. Contents from an outline or styles.
- Built: Insert > Page Numbers, for the selected sections. Layout view shows the number on the
  paper's edge line, at the top or bottom, because there is no room to draw the margins at their
  real size. A new number is centered, as people expect today; Word starts at 7.25" from the left.
  To do: page number fields in the text show the sheet's count, not the section's own number.
- The View menu in Word's order: Layout first, then Ribbon, Ruler and Status
  Bar, then Preferences.
- Several documents open at once, with a Window menu, Close All and Save All.
- Asked for by the maintainer, 2026-12-25: citations, and the bibliography made from them, with the citation style chosen from a list.
  Word 5.5 had nothing like it, so how sources are kept in a Word 5.5 file is still to be decided.
- Asked for by the maintainer, 2026-12-25: templates to start a new document from, such as an IEEE Transactions article, report,
  book, thesis and newsletter. Our own files, made from the publishers' rules, not copies of their templates.
- Asked for by the maintainer, 2026-12-26: real tables, with rows, columns and cells. A Word 5.5 file can't hold them, so they need
  `.EPD`; saving as a Word 5.5 file would turn them into rows with tab stops and borders.
- Later: Repeat, Glossary, Outline, Footnotes, Bookmark, Index and Contents,
  Borders, Position, Styles, Thesaurus, Hyphenate, Sort, Line Draw, Renumber,
  Macros, and perhaps Print Merge. Not planned: File Management, Print Queue
  and DOS Commands.
- Shortcut key customisation (Customize), reached from Preferences and from
  the Utilities menu.
- Ctrl+I for italic where the system can tell it from Tab (Windows and DOS).
  In a terminal the two are the same key, so Ctrl+T stays.
- Tapping Alt by itself selects the menu bar, as in Word, on Windows and DOS.
  A terminal doesn't report Alt alone, so Esc and F10 do this there.
- Built: the Tab key inserts one tab character; Draft expands fields and tabs and shows hidden picture links as named boxes.
- Built: tab stops on the ruler, for the paragraph the cursor is in or the whole selection. With the
  mouse as in today's word processors: click, drag, drag off, double-click for Format > Tabs. With the
  keys: Format > Tabs on Ruler, a marker moved by the arrows, L C R D and Del. One Undo step each.
  The ruler has a cell for every tenth of an inch; Format > Tabs sets any other place.
  Stops show as line corners: `└` left, `┴` center, `┘` right; a decimal stop shows `D`.
- Built: a start-up screen: the name typed on a sheet of paper
  behind the platen, about three seconds. Any key skips it and does nothing else;
  not shown when a file is named; can be turned off in Preferences.
- After the start-up screen: date, time and page number fields show their value,
  lightly shaded (the file keeps the field); pictures show a box of the right
  size with their file name; real tabs.
- Linked spreadsheet tables: Word marks one with hidden `.L.` text, the file name
  and the cells (REPORT has `.L.SALES.XLS,a3..c7`), and keeps the last values as
  ordinary text below it. Show the link as a quiet label instead of raw text, and
  later insert a table from a spreadsheet and update it. The link is always kept.
- Two views, after the colour schemes and before the mouse. **Draft** (built): one long
  column at each section's true width, with stored borders and shading; page counts follow that long column.
  **Layout** (built, Ctrl+L): the text area, columns side by side, using stored section widths.
  Still to do there: footnotes at the foot of their page, and speed on a 386.
  A document opens in Draft; one key switches, and the choice is remembered.
- Speed on a 386, until every key is as fast as Word 5.5 or faster, timed the same way: scrolling first, then
  Enter in long documents, and a more compact way to hold text in memory. No new
  feature may make typing or scrolling slower.
- The rest of the Format menu comes before printing. Paragraph's direct controls
  are built as described above; side by side remains unfinished. Tabs and Borders
  are built. Margins editing is built, with the paper-edge preview limit above.
  Header/Footer and Position are built. Attached style sheets are shown;
  Attach, Apply, Record and Define Styles are built.
- Pictures, after printing, sharing the work done for print preview. Word 5.5
  keeps only a link in the text (`.G.`, then the file name, width, height and
  kind). Until then the picture's place shows a named box. Blocks of character
  cells are too coarse to be worth it. Word's own screen captures are PCX files
  with a different first byte.
- A Reveal Codes view, as WordPerfect had: the text with its formatting changes
  spelled out in line, such as where a font, a size or bold begins and ends.
- Page formatting: margins, headers and footers, starting from a standard
  page that is then adjusted to what the printer can do.
- Section options (Format > Section): page numbers continue or start at a
  chosen number; the section starts on the same page or a new one; number of
  columns; its own margins, header and footer, or those of the section before.
  Includes laying out columns and keeping sections when saving Word files.
- **Goal: open and save `.docx` and `.rtf`**, so that documents can go to and from today's Word
  (Microsoft 365) with the formatting, sections and notes intact. What Electric Platen can't hold is
  listed, never dropped silently. To be decided: how it is built on DOS, where memory is short.
- Electric Platen's own file format, for what Word 5.5 files can't hold. `.EPD`
  extends the Word 5.5 format: the same layout, with the additions (pictures,
  characters Word lacks) in an extra block that has its own version number.
  `.EPZ` is the same file, compressed. Saving as Word 5.5 first lists what
  would be lost. Word 5.5 stays the default format for now; `.EPD` is meant to
  take over later. To test: whether Word 5.5 opens an `.EPD` and ignores the
  extra block.

## Open questions

- Which Word 5.5 features beyond the basics are worth having: style sheets,
  multiple windows, glossary, footnotes.
- The default for a new document: a 10-pitch font with 1-inch margins,
  mapped to each printer's nearest font. Those margins aren't stored, so after saving and opening
  again the document has Word's 1.25 inches, which Word 5.5 also shows for such a file. That is how the
  C++ version did it; the C version shows Word's 1.25 inches from the start.

### Running paragraphs

Format > Header/Footer edits PAP running-head flags and SEP header/footer positions together,
as one Undo/Redo step. First page is independent of parity; subsequent pages use their printed
odd/even number. A section uses its own running paragraphs; continuous sections use the running
text of the section at the page's top. Draft preserves source order and marks H/F in the gutter.
Layout removes source rows from body capacity and repeats their original wrapped rectangles,
including formatting, borders, picture boxes and fields. Headers span the full text width across
columns. The first source occurrence remains mapped for navigation; mouse clicks on repetitions
return to that source. A source suppressed on its current page is edited in Draft.

A header lines up with the left margin, as Word's do, or with the edge of the paper. Layout has no
room for the whole left margin, so text from the edge moves out only as far as its own indent.

Sections with running sources expand the compact margins into rounded 240-twip screen rows.
Distances outside the paper are refused. Multiple matching paragraphs stack in document order;
the body reserves room when running text reaches into its margins. Very long running text
is clipped to the page and can leave room for only one body row. Hard-margin overlap policies, mirror alignment, inheritance from a preceding section and physical printer layout
are not implemented. These are display limits, not invented Word fields. A sparse source list is
updated over edited paragraphs; ordinary typing adds no document-wide scan. Pages are still
composed lazily. Actual 386 timing remains to be measured.

New running paragraphs default to all pages when only their kind is changed; existing
running paragraphs retain their own page choices in mixed selections. This is an editor default.


### Positioned paragraphs

Format > Position changes the documented PAP position words and reference-frame bits
as one Undo step. It applies to every selected body paragraph, including a linked picture
or tab-separated table text. The form uses the shared integer measurement parser and
keyboard/mouse controls. Inside and Outside have the values Word 5.5 writes; no additional object or wrapping properties are invented.

Draft keeps source order. Layout wraps the positioned source at its frame width and places
it relative to its column, text margins or paper. Sparse source identities are maintained
over the edited interval. Extra wrapping happens lazily on pages with frames; each body
slice still refers to its stored characters. Cursor movement, selection, Home/End, mouse
hits and page fields use those slices. Ordinary documents retain their existing wrapping
and navigation path. Physical margins use rounded screen rows as for running paragraphs.
The screen uses the widest free interval beside a frame, returning to full-width rows
below it. Sections use the same column and band composer with or without frames.
Adjacent paragraphs with identical positions share a frame, as NEWS's title rules do.
Completed continuous sections balance over the free rows and widths before the next
band begins. A full-column frame removes rows without changing word wrapping.
Only text beside a narrower frame is wrapped again from stored paragraph text;
its new rows can cross the old line ends, including after returning to full width. Overlapping
frames, paper-edge clipping and oversized continuations are screen policies documented
in the format coverage, not a substitute for physical printer pagination.

Ordinary Layout pages retain their rectangles after local content changes which leave
line count, break/keep boundaries and object rows unchanged. Column breaks are cached
explicitly and field-width rewraps invalidate this shortcut. Ordinary scrolling follows
rectangles already in visual order; pictures which reorder a section and running text
keep the general navigation path. Positioned pages retain their own fragment owners;
ordinary rectangles carry no shared-ownership work. After a local edit, a page that
ends at its old boundary can retain the untouched following pages when their line
and paragraph identities have not moved.

### Showing style sheets

Opening a document looks for its sheet by the stored name, counted from the
document's folder, then for the bare file name beside the document, and only then
in the current folder. Saving in another folder adjusts a relative sheet name. DOS separators and ASCII case are handled on all
hosts. Missing sheets leave the previous plain fallback and name the missing file;
a missing NORMAL.STY is quiet. Invalid sheets produce a message and leave the
fallback. This search never rewrites the document's saved name.

Display properties are cached by the document's existing format IDs, separately
from its stored properties. Each distinct format is resolved once; newly interned
formats extend the caches. Empty character runs take their paragraph style's
letters; empty paragraphs take Normal (30) when present. A one-byte character reference
takes its character style wholesale, including in a styled paragraph: combining
those styles has not been observed in Word. Unknown references retain their
existing display. Longer flagged character prefixes retain their existing
interpretation, including field semantics, because style substitution for these
records was not observed. Full direct paragraph records use their own paragraph properties
and retain their style's letters. Direct edits expand the effective properties,
retain the style number and clear fStyled. Typing and Enter keep references and
empty inherited formats. Saving, clipboard records and history use stored bytes.

Document layout and screen accessors use these cached properties. Sheet replacement
invalidates paragraph stamps once; ordinary typing, Enter, scrolling and page
reuse retain their incremental paths. With no sheet there is no style lookup,
cache population or additional document scan. There are no floating point values.
Section-style caches allocate only when a sheet is loaded. Sections resolve only
explicit fStyled references through the existing documented
SEP decoder. Word 5.5 was seen to use such a reference for the column width;
no implicit section style or overlay of direct section changes is inferred.

Windows and a real 386 have not been tested for this feature.

The shared-file changes for this first Styles checkpoint are the Document display
accessors and cache extension, Editor's startup loader and resolved Character
summary, the existing SEP decoder made reusable, and two new core source entries
in CMake. Layout, page measurement, drawing, ruler and formatting summaries now
request display properties; serialization and undo still request stored ones.
The page composer also grows its height cache through all skipped section bands:
the required sanitizer run exposed an out-of-range access in the existing NEWS
picture/running-text test. A synthetic regression covers this with and without
a sheet. Page reuse tests still perform no placement or fragment wrapping after
a stable local edit. Style tests use the existing measured core target; normal
editor paths have no new work counters.

### The Normal style sheet

A document without a sheet gets our own Normal sheet when someone applies, records or defines
a style; opening one of those boxes and leaving again changes nothing. It is built in: Normal,
Heading 1 to 3, Title, Quote, List and Emphasis. Normal itself changes nothing, so ordinary
text stays as it was. Word's names are fixed, so the last four are "Paragraph 1" and so on
with a remark; the status bar shows the remark where it fits.

The document stores only the name NORMAL.STY. When opening, a NORMAL.STY beside the document
comes first, then one beside the settings file, then the built-in one. Word documents that name
NORMAL.STY are shown the same way, so they can look different from Word's own Normal.

Save never changes a NORMAL.STY: it offers to save the styles as a new sheet. Only Save As with
that name does, after a warning. Other sheets ask before they are updated. Leaving a document
asks about the styles before the document, because a new sheet changes the name it stores.
A document whose own sheet can't be read keeps that name unless Use Normal is chosen.

### Attaching style sheets

Format > Attach Style Sheet offers Attach, Normal and Detach. Attach then uses the usual two-column
file browser with Style sheets and All files filters. A name without an ending gets
.STY. The chosen sheet is parsed and validated before the document changes. Missing
files offer OK/Cancel to create an empty sheet, saved immediately through the existing
writer. This is an editor policy; the new sheet has no Normal style. Creation leaves no unsaved sheet state.

Attachment history retains immutable parsed data and the exact header name, including
missing-sheet warnings. Undo and Redo use no file I/O and do not expand stored formats.
Only attachment commands allocate these snapshots; ordinary typing retains its existing
incremental layout path. A relative path is preferred to fit Word's 65-byte name field.
Creation persists independently of document undo, and undo does not delete the file.

### Applying styles

Apply Style lists every style's fixed Word name, key and remark, and describes the
selected formatting. Arrow keys, page keys, Home/End, Tab, Shift+Tab, Enter, Esc,
Alt+O/Alt+C and the mouse follow the shared dialog rules. Typing a key selects
its row; Enter confirms. The status bar shows the paragraph's style at a fixed place, and
a click drops the same list. It needs 78 columns. The box is drawn again only when the
style or sheet changes, not on each typed letter.

Paragraph application replaces the PAP with a reference, preserving explicit
character formatting. Heading references retain their outline level. Character
application stores a one-byte reference in selected letters, or in the next-typing
format with no selection. That insertion choice has its own Undo/Redo step and
resolved display cache; typing performs no sheet lookup. Character styles on field
characters are refused rather than guessing how to merge their special semantics.
Section application uses the documented styled/stc fields of the touched sections;
Word 5.5 shows text in the columns of a section style applied this way.
All application operations are single history steps. Saving retains references.
Attachment names now always store DOS backslashes, including on Unix hosts.

### Recording styles and saving sheets

A key is refused if another style has it, or if one of the two is a single letter that the other starts with, such as N and
NO: real Word 5.5 mixes up the styles of such a sheet (the C++ version allowed it). Sheets that have such keys still open.
Record Style offers key, kind, remark and a fixed Word name, initially the next
free known ordinary style in that kind. Kind changes refresh that offer. Existing
names require replacement confirmation. Recording captures resolved cursor letters,
paragraph properties or section properties, with direct style identities, and does
not apply a reference or change document bytes. Unknown external references cannot
be recorded by guessing their properties. Remarks are limited to 28 encodable
characters; keys to two printable ASCII characters without spaces. New keys must
be unique ignoring ASCII case. These validation and next-free policies are editor
choices, not claims of additional Word behavior.

Each sheet edit holds immutable before/after definitions in the normal undo stack.
Sheet-only changes do not dirty document bytes. Saved, working and explicitly
declined versions are kept per attachment session. Close/New, Open, Attach/Detach
and Exit check all retained dirty sessions, including ones made inactive through
history. Update writes the sheet, Save as new writes another, Don't save acknowledges that exact version, and Cancel or
any failed save leaves the editor open. Another edit or restoration of a different
unsaved version asks again. Recording itself never writes the sheet.

Saving validates and encodes first, writes the old file to .BAK, then uses the
existing atomic writer for the new sheet. Only success updates the saved baseline.
A .BAK-named input uses .BK1 to avoid overwriting its own backup. Undo across a save
can make a sheet dirty again; redo of the saved version clears that need. Save
failures retain definitions and dirty state. Loading uses the actual resolved host
path for saving, separately from the document's DOS-spelled attachment name.

Sheet history counts definition storage against the existing memory budget. Clean
sessions with no active/history owner are pruned on attachment. No session scan,
file access or sheet copy is performed while typing, entering paragraphs or scrolling.
Style changes invalidate display caches once. Undo/Redo changing a sheet also forces
screen repaint, even when stored text and reference IDs have not changed.

### Defining styles

Define Styles shows the sheet's styles over a description of the chosen one, then
offers List, Add, Change, Delete, Save, Save As and Close. Word's own style names are fixed,
so the remark is the label people choose; Change edits it with the key. Change opens
the letters, paragraph, tabs, borders, position, running text or section boxes on a
copy, and Cancel drops everything staged. Cursor takes the formatting where the
cursor stands. Deleting a style the document uses is refused rather than guessing
what Word would put in its place. Each accepted change is one undo step.
