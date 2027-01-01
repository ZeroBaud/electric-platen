# Electric Platen design

How Electric Platen works inside, the choices behind it, and what is planned. It describes version 0.9.0.
To build it, see the [README](../README.md); to use it, the [manual](manual.md).

- [Aims](#aims)
- [Platforms](#platforms)
- [The C version](#the-c-version)
- [Screen](#screen)
- [Documents and files](#documents-and-files)
- [Spelling](#spelling)
- [Printing](#printing)
- [Differences](#differences) from Word 5.5 and the C++ version
- [Speed and memory](#speed-and-memory)
- [Checks](#checks)
- [Roadmap](#roadmap)

## Aims

- A word processor that feels like those of the 1980s, Word 5.5 for DOS in particular: menus, the keyboard first, and a
  screen that knows about pages.
- It reads and writes Word for DOS documents without losing anything. What it can't keep, it says.
- Writing, editing, saving and printing fit an ordinary 386 with 640 KB of memory, about as fast there as in Word 5.5. Older PCs have a
  version of their own ([The least PC](#the-least-pc)).
- It will print properly on whatever printer it is given, as word processors of that time had to: daisywheels, dot-matrix
  printers, lasers and today's printers.
- The same program runs on MS-DOS, Linux and Windows.

Only the style of Word 5.5 is copied: no Microsoft code, names, text or artwork.

Not aims: Word for Windows `.doc` files, and a graphical interface that needs a mouse.

## Platforms

| System | How |
|---|---|
| MS-DOS | A 386 or newer with VGA, 640 KB of memory ([The least PC](#the-least-pc)). A 16-bit program without a memory extender, built with Open Watcom |
| Linux | A terminal of at least 80 columns by 25 rows, through ncurses |
| Windows | 64-bit Windows 10 or 11, built with MinGW-w64. It has a window of its own, shares text with other programs and shows real pages in Print Preview. `make windows-package` makes the zip file for users |

- Only the files `screen_*.c`, `folder_*.c` and `graphic_*.c`, and `dos16.c` and `files_windows.c`, are made for one system. `scan.h` and
  `small_math.h` have assembly language for DOS and the same in C for the others.
- On Windows a path within the program is UTF-8, as on Linux. `files.h` replaces the usual calls for files by those of `files_windows.c`, which use
  Windows' own 16-bit letters, so a name can have any letters. Drives, both slashes and network folders (`\\server\share`) work.
- Windows can't rename an open file, so `store.c` opens each file once and closes it for that moment, as on DOS. The new file replaces the old one in
  one step.
- `ep.ini` is beside `EP.EXE`, as on DOS. Where Windows forbids that, as in Program Files, it is in `Electric Platen` in the user's own folder, which
  isn't hidden as `AppData` is. New plain text is UTF-8 with CR LF.
- On Windows EP draws its own window (`screen_windows.c`), which has a thread of its own, so it can be moved, resized and closed while the program works. The
  program draws into its own table of cells; `screen_show()` copies what changed. Frames and blocks are drawn as rectangles (`line_shapes.c`), so they
  join at any size. Letters are EP Mono; the arrows, triangles and circles it hasn't got come from fonts that are part of Windows.
- On Windows the letters follow the monitor's real dots and its scaling, also when the window moves to another monitor. A higher window has more rows. A
  wider one has more columns until the whole paper fits (`screen_paper_columns()`), and then larger letters, with never fewer than 25 rows. Ctrl+wheel
  sets their size by hand. The paper that counts is the one the cursor is on: on a wider page the letters get smaller, to 70 percent at least, and
  on the next page they grow back.
- The size set with Ctrl+wheel is kept in `ep.ini` as `letter_size`, in percent of what suits the monitor. The wheel stops at the automatic
  size, and from there on it is automatic again.
- **Clipboard** (`clipboard.c`, only on Windows): Cut and Copy also give Windows the plain text, without hidden text unless that is shown. Paste takes
  EP's own clipping, with all looks, as long as no other program has copied since; else the other program's text, with the looks of the text around it.
  Letters that the document's code page hasn't got get a plain spelling (quotes, dashes, EUR) or a ?, and then EP says so.
- Closing the window acts as Escape until no box is open, and then as Ctrl+Q. Keys typed before that come first. If Windows itself is closed, EP asks about unsaved work too.
- The smallest screen is 80 by 25, the standard DOS screen. Phones are not a target.
- Each system shows the best it can. Nothing is held back because a lesser screen lacks it; that screen gets a stand-in.
- The DOS program is tested in the DOSBox-X emulator. It has run on one real PC so far, a 486DX2/66 with 32 MB (2026-12-29).

## The C version

Up to 0.5.0 Electric Platen was a C++ program that took about 2.8 MB with a short document open. It was then converted to C, to
look and behave the same in far less memory. The C++ version is in Git under the tag `v0.5.0`.

Word 5.5 managed with 640 KB because it never loaded the document. This version works the same way.

### Memory

- Everything has to fit in 640 KB: DOS, the program, the screen, the document and undo. More memory only adds speed or convenience, as set out below.
- All memory is asked for through `memory.h`, so that it can be counted.
- There is no floating point, because many PCs of the time had no maths chip.

Some features keep much in memory, such as pages worked out ahead, and later several open documents or spelling. For them:

1. **Decide by what the PC is, once at the start,** not by looking at the free memory each time. If memory runs out all the same, the feature stops cleanly.
2. **Go slower or smaller before refusing.** Refuse only what can't work.
3. **Never limit opening, editing or saving.** A document is as safe on the least PC as on any other.
4. **Always say why** something isn't possible, such as "Not enough memory to open another document".
5. **Memory beyond 640 KB is an optional speed-up, never a requirement.** Without it everything works the same. This isn't built yet. The plan: the program finds it by itself, asks the
   PC's own driver for it (upper memory, XMS or EMS), and keeps there what it would otherwise read from the disk again. There will be no DOS extender.

These rules don't help with code that always stays in memory, or with the 64 KB for fixed data: both are the same on every PC. So a command's code is loaded only when it is needed.

### The least PC

**Since 2026-12-29 this version needs a 386 with VGA and 640 KB** (the maintainer's decision). PCs with an 8088, 8086 or 286, an older graphics card or little memory have a
version of their own, [Electric-Platen-XT](https://github.com/ZeroBaud/electric-platen-xt), in its own repository. The two needn't stay in sync.

- What is only there for lesser PCs may go, and what makes a 386 faster may take more memory. The first such change: `sheets.c`, which works out the pages,
  always stays in memory. It used to share its place with what draws them in Print Preview, and the two were loaded from the disk again for every page. In
  DOSBox-X at 25,000 cycles that took the processor 0.84 seconds a page, and 0.51 without; a real disk adds more. It costs 30 KB, and since then the
  program doesn't start with 384 KB.
- Without a 386 or a VGA card the program stops at once and says what it needs, and where to find Electric-Platen-XT for older PCs. The checks themselves
  (`dos_has_386()` and `dos_has_vga()` in `dos16.c`) run on any PC.
- Windows always has everything.
- **In a terminal** (Linux, also over SSH) what causes a substantial delay is left out, decided once at the start. Not built yet. The likely one
  is Print Preview with real pages, as Sixel pictures are a lot to send; it would then show text. To be timed, on the PC itself and over SSH, before the line is drawn.
- **What a PC can't show never touches the document.** Columns, frames, footnotes and everything else are kept, saved and printed everywhere.
- **Long work through the pages of a document shows a box (`progress.c`):** the page, a bar, the time left going by the pages already done, and a mark that
  turns each second, so that nobody takes a slow PC for a hung one. It appears after a second, and Esc stops the work within a line or so. Save as PDF uses it;
  printing should too.
- Memory can still run out. Then the rules above hold: nothing is lost, and the program says why.

### The document stays on disk

- A document (`document.c`) is a list of pieces. Each is a stretch of the opened file, or of a scratch file that takes everything
  new. An edit changes the list, never the text. So the length of a document or a paragraph hardly matters.
- A place in the text is a count of bytes from its start. Paragraphs aren't numbered.
- `store.c` reads files in pages of 512 bytes and keeps the last used ones in memory: 16 KB on DOS. The scratch file is only made
  when they no longer hold what is new.
- Room on the disk is taken before it is needed. An edit that doesn't fit is refused and changes nothing. If a disk can't be
  read, the program asks for it.
- Formats (`formats.c`) are Word's own bytes, each different one kept once.
- Footnotes, bookmarks and section ends are links to places in the text, and move with it.

A file can have about 8 MB, which is Word's own limit, and 65,535 different formats.

### Editing and undo

- All changes go through `edit.c`. Undo is a chain of records in the scratch file: what was where before. Its only limit is the disk.
- Every command is one undo step, also Replace All, or a box that changes many paragraphs.
- Cut, copy and paste bring footnotes along, and bookmarks if both their ends were cut and the document hasn't got them any more.
- A format change touches single properties inside Word's bytes and leaves the others as they are, also those the program doesn't know.

### Lines and pages

- **Footnotes** stand at the foot of the column that has their number, under a line two inches wide, in Layout and on paper. The row with a number and the
  first row of its note stay together. A long note goes on in the next column or sheet, before that one's own notes, under a line as wide as the
  column. With notes at the end of the section they flow after its last line. No list of notes is kept: `sheets.c` walks the links, and where a note goes on
  is part of where a sheet starts. Draft shows the notes at the end of the text, so its page numbers can differ.
  A number in a frame, header or footer puts its note in the column where the text flows at that point.
- Lines (`lines.c`) are worked out when they are needed and not kept, except those on the screen. In a very long paragraph they are
  counted from a place shortly before, so they may break a little differently after a jump.
- A line's page depends on all lines before it. `pages.c` keeps the count at no more than 512 points (4 KB), which lie further apart
  the longer the document is.
- Pages are counted while no key is pressed. After an edit the count goes on from there, and ends where it agrees with
  an old point. Far beyond the count, the page shows as ? until the count gets there.
- `sheets.c` lays out the sheets of paper for Layout view. Only the last few are kept, and of all others where they start.
- While no key comes, `sheets_work_ahead()` works out the printed pages too, so that Print Preview opens at once, also at the last page.
  Only where they start is kept, in the scratch file (`KeptSheets`). Edits are noted and followed together later. A key ends it at any
  time, and with little memory it isn't done at all.
- The window draws only the rows that changed.

### Parts loaded from disk

On DOS most commands are in `EP.EXE` but not in memory. Open Watcom's own loader reads a group of them when it is needed, into a place that
the groups share. The `Makefile` lists the groups: `LOADED_n` for the first place, `BESIDE_n` for a second one, for parts that work
together with some of the first.

- A private function whose address is given away may only be called while its group is loaded. So what calls it, such as `box.c` or
  `dialog.c`, always stays in memory.
- Two groups in the same place that call each other back and forth are very slow.

### Where things are

| Files in `src/` | What they do |
|---|---|
| `store` `formats` `document` `edit` | The document and its changes |
| `properties` `paragraph_extras` `sections` | Word's format bytes: letters, paragraphs, sections |
| `word_open` `word_save` `text_open` `codepage` | Reading and writing files |
| `style_*` `styles` | Style sheets |
| `lines` `pages` `sheets` `scan` | Lines and pages |
| `window` `layout_view` `page_paint` `bars` `ruler_tabs` `window_mouse` | The main window |
| `menu` `dialog` `box` `drop_list` `file_box` `form_fields` `mouse` | What menus and boxes share |
| `*_boxes` `*_commands` `format_box` `list_boxes` `preferences` | The commands and their boxes |
| `insert` `entries` `lists` `search` | What Insert and Search do |
| `settings` `view_*` `color*` | Choices kept in `ep.ini`, and colors |
| `printer` `paper_lines` `print_pages` `print_strokes` `page_list` | The pages as they print |
| `hidden_text` `hidden_view` `screen_lines` | The screen without hidden text; `screen_lines` is a second copy of `paper_lines`, so DOS can load it together with `layout_view` |
| `go_to` `go_to_pages` `word_count` | Go To and Word Count |
| `start_screen` `key_help` `manual_view` | The start screen, and the Help menu. `tools/make_help.c` makes the manual's file, `ep.hlp`, from `docs/manual.md` when the program is built: its lines are broken there and its links looked up, so that a slow PC only has to show them. The program reads the lines on the screen, and all of them only for a search. In `docs/manual.md` each `###` heading becomes a page of its own; the contents and the index there are written by hand, and `make check` tells if a heading is missing in the contents or a link leads nowhere |
| `*_preview` `page_image` `letter_shapes` `picture_*` `pdf_*` | Print Preview and PDF |
| `print_command` `text_pages` `code_pages` `output_file` | The Print box, and plain text or a printer's own codes |
| `port_dos` `port_none` | Printer ports |
| `queue_print` `queue_linux` `queue_windows` | The printers of Linux and Windows |
| `screen_*` `folder_*` `graphic_*` `files` `files_windows` `dos16` | Talking to the system |

Each file begins with a comment that says more.

## Screen

- **The look** is Word 5.5's: menu bar, ribbon, ruler, the document in a window with scroll bars, a status bar and a line of help.
  All but the document can be hidden. Commands that aren't built yet are grey in the menus.
- **Everything can be done with the keyboard.** The mouse is an addition, and can be switched off to leave it to the terminal.
- **Two views.** Draft shows one long column at the section's width. Layout shows sheets of paper with columns side by side, frames,
  headers, footers and page numbers in their places. The choice is remembered.
- **Cells.** In both views a letter takes one cell, a tenth of an inch wide and a sixth high. A larger letter doesn't show larger there, but
  the ribbon says its size. Layout keeps the printed page's width in any window.
- **The page stands in the middle.** In Layout each sheet is centered by itself, so a single wide page doesn't move the others. Draft centers the
  section that the cursor is in.
- **Printed Line Breaks**, on from the start, breaks lines where the chosen printer will, by its letter widths. Such lines may run into the margin. Columns, lines
  beside frames, pictures and paragraphs whose looks come from a style keep the screen's breaks.
- **Formatting** shows as colors and as bold, underline and italic where the screen has them. The file is never changed to suit the screen.
- **Colors.** There are 23 schemes, and every part of the screen can be changed. A VGA loads the sixteen exact colors of
  the scheme; a terminal shows the nearest of its 256. Colors on DOS go through the BIOS, because not every screen notices those written to the card
  directly. The box warns of pairs that are hard to read.
- **Choices** are kept in `ep.ini`, plain text that can be repaired by hand. Lines the program doesn't know stay as they are. The file is written
  once for a change, however many settings that touches, because it may be on a floppy disk.

## Documents and files

### Word for DOS

Word 1.0 to 5.5 share one layout with Microsoft Write: a header, the text, then pages of 128 bytes with the formatting. The
sources for it, and where real files differ from them, are in [reference/word-doc-format](reference/word-doc-format/README.md).
What is known about each part of the file is in [COVERAGE.md](reference/word-doc-format/COVERAGE.md).

- A save is written from the document, never copied from the opened file.
- If a file holds something the program can't write back, or its tables are damaged, it opens with a list of what is wrong. It can then be saved
  as plain text only, so nothing is lost without a word.
- Saving writes a temporary file beside the document, which then takes its place. The old file stays as `.BAK`.
- Word's own caches, such as the page table, are left out. Word makes them anew.

### Plain text

- A file opens by what it holds, not by its name. A new file is a Word document if its name ends in `.DOC` or it has none yet, else plain text.
- Text is read as UTF-8, or as a DOS code page if it isn't valid UTF-8. It is saved with the letters and line ends it had.
- A document has one byte for each letter, in code page 437 or 850. Text with letters that neither has shows them as ? and can't be saved.

### Style sheets

- Word's own `.STY` files are read and written. A document stores only the sheet's name.
- The sheet is looked for by that name from the document's folder, then beside the document, then in the present folder. If it is missing, the
  document shows without styles, and a message says so.
- `NORMAL.STY` is looked for beside the document, then beside `ep.ini`; else a built-in one of our own is used. A Word
  document that names `NORMAL.STY` can therefore look different here.
- Text keeps its reference to a style. Changing such a paragraph directly writes out all its properties and keeps the style's number, as Word does. That needs the sheet.
- Changes to styles are undo steps, but reach the `.STY` file only when it is saved. Save never changes `NORMAL.STY`; only Save As does, after a warning.
- Two keys may not begin alike if one is a single letter, such as `N` and `NO`: Word 5.5 mixes up the styles of such a sheet.

### Headers, frames and lists

- A header or footer is a paragraph in the text, marked with the pages it belongs to. Draft shows it where it stands, Layout on each page.
- A positioned paragraph is a frame that text runs around in Layout. Neighbours with the same position share one frame.
- Index and table of contents use Word's own hidden marks (`.i.` and `.c.`) and boundaries, so either program can renew the other's lists.
  A list can move the pages it names, so it is made again until the numbers stay the same, at most five times.
- A picture is Word's link to a file, not a copy. The views show a box with its name; Print Preview and PDF show the picture if
  it is PCX or one of Word's screen captures (`.SCR`).

## Spelling

Utilities > Spelling and F7 check from the cursor's word through the main text and notes, or just a selection.
The American English list is `words/american.lex` beside the program; its packed file format is in `src/words.h`.
`tools/make_words.c` builds it from the two source lists. Own words are UTF-8 lines appended to `ep-words.txt` beside `ep.ini`.

The document and list are read in small pieces. The keys take about 5 KB, and a 4 KB cache remembers known words.
The session owns that cache, suggestions, own words and Ignore All / Change All choices; everything is freed when the command ends.
Nothing is kept for each paragraph or for the whole document. Each replacement is its own undo step and keeps the first letter's look.
The command, walker, list reader and suggestions share one DOS loaded group; resident editing and dialogs and the drawing groups
in the second overlay place can run beside it. Menu constants leave DGROUP with `-zc`; no near pointer is used for their tables.

Suggestions can take about two seconds on a slow 386. The box appears first and a waiting key interrupts the search without being lost.
There are no red lines yet: checking is an explicit command so typing and scrolling never have to read the list or retain spelling state.

## Printing

EP can print plain text, or with the fonts of a printer whose description has its codes: to a port on DOS, to a printer of Linux or Windows, and to a file everywhere. On Linux and Windows it also
prints whole pages with real fonts on [today's printers](#todays-printers). Print Preview and Save as PDF use the same pages.

### The engine

`print_pages.c` puts the document on pages: letters, lines, shading and pictures, each with its place in twips (1,440 to an inch).
It knows nothing of screens or printers. Whatever shows or writes the page only takes these parts.

- Hidden text is left out, and lines break by the printer's letter widths. So the count of pages can differ from that on the screen, unless
  Printed Line Breaks is on. Columns and lines beside frames can differ even then.
- Lines are a sixth of an inch high. Automatic spacing adds whole lines above taller letters. Other spacings are kept, so large letters can
  touch the line above.
- Small capitals are four fifths of the size. That is our own choice.

### Print Preview

- Letters are drawn from small versions of the Liberation fonts in [`fonts/`](../fonts/README.md), which are as wide as Courier, Helvetica and Times. A printer with
  one kind of letter shows only that.
- A page is first listed (`page_list.c`), then drawn in strips (`page_image.c`), as a whole picture wouldn't fit in memory.
- **DOS:** a VGA in 640x350 or 640x480 with 16 colors, or through VESA 640x480, 800x600 or 1024x768 with 256. Automatic takes the best up to 800x600.
  A newly chosen screen shows a test first and goes back by itself, because the card can't tell what the monitor can do.
- **Linux:** Sixel pictures, if the terminal has them. In tmux it may need `allow-passthrough`; the bottom line says so.
- **Windows:** the pages are drawn in the window's own dots, between the title and the keys, and appear only when they are complete. Their largest size follows the monitor's scaling.
  What is text, such as the box that counts the pages, lies over them.
- Other screens show the pages as text, with every line where it will fall.
- Pages are counted in the background, with the number so far in the top row. End waits for the count and shows it in a box.
- Typing must keep up on a slow 386. On DOS a typed letter is put on the screen at once, and lines, pages and bars follow when no key comes for
  0.4 seconds, the line is full or another kind of key is pressed; all letters since then count as one insertion (`follow_letters()`).
  Where a letter can't be shown at once (centered lines), up to 14 are taken together while keys wait. A timer routine keeps
  64 more keys than the BIOS's 15, so that none is lost during a long redraw.
- On DOS, scrolling moves the rows that stay in view inside the video memory (`graphic_move`), and only the others are drawn. Pages
  stand at every fourth row there, so that mixed colors still fit together.
- Only the pages in view are kept, and where each page starts. When memory runs short, the letters and the picture kept for speed
  are given back (`memory_short`), and then the strips get smaller.
- Quick puts letters at whole dots and draws pictures grainy; Fine takes longer.

### Save as PDF

PDF is treated as one more printer, with the fonts every PDF reader has built in. On Linux it is also the way to today's printers.
DOS and Linux write the same file.

### Plain text for a printer

File > Print writes the pages as the simplest printers take them (`text_pages.c`), to a file or a [port](#printer-ports-on-dos): ten letters to an inch, six lines to an inch, CR and LF after each
line and a form feed after each page. Text on the paper's very last line ends with CR only, or the form feed would push out an empty sheet.

- The pages are laid out with the built-in TTY, whichever printer is chosen, because the lines must fit letters that are all as wide. So lines and pages can
  differ from those on the screen. "This page" is the page that shows the cursor's place.
- A page is put together in memory first (6 KB for Letter), as its columns, frames and headers don't come in the order of its lines.
- Letters are plain ASCII, with stand-ins such as `e` for `é`, or those of the IBM PC (code page 437). The bottom line says how many letters have a stand-in.
- Bold and underline are left out, or made with backspaces: bold is struck twice, and `_` is struck over the letter. Italic is underlined then.
- Fonts, shading and pictures are left out.
- Like a PDF, the file gets its name only when it is complete (`output_file.c`).

### A printer's own fonts

If the chosen printer's description has codes, File > Print uses them (`code_pages.c`); the box then asks nothing about letters and looks.

- The pages are laid out with that printer's letter widths. The runs of a page are kept in memory and sorted into lines, then each line is printed from left to right.
- **The document follows the printer's letters.** In a line whose letters are all equally wide, everything stands on whole letters: an indent, a column or a
  frame that falls between two goes to the nearest one. So such a line is only letters and spaces, and the font changes only where the text's does. On the
  DMP-133 each move of the head, each font and each look prints what came before by itself, and in near letter quality that takes two sweeps (seen on paper).
- Only behind letters of another width the head is sent to a place. The steps depend on the font, so the description names them for each. In a font without
  known steps the program changes to the one that `place` names, and back.
- A space keeps bold and italic on. Underline is ended for it, unless the space is underlined.
- Bold in a font without a code for it, and strikeout, are a second pass over the line after a CR. EP sends no backspaces here: on some printers a backspace takes a distance after it.
- EP follows where the head and the paper really are, so that rounding doesn't add up.
- After a stop, the rest of a code that was cut is sent first, and then the codes that end all looks.
- `tests/printer_check.c` plays the bytes on a made-up DMP-133 that knows only the tested codes, and compares each letter's place, font and looks with the page.

### Printer descriptions

Each printer is a text file, so that adding one doesn't change the program. It holds fonts, letter widths and,
for printing on paper, codes: [printers/README.md](../printers/README.md) explains the format. There are three, for PDF, a plain teletype (TTY) and the Tandy DMP-133.
Reading one as text takes a slow 386 (3,000 cycles in DOSBox-X) about a second at each start, so `make dos` also puts a ready-made copy (`.epw`, by `tools/ready_printer.c`) beside each. EP uses it only while
its sums fit the `.epf`; without it, or after someone changes the text, it reads the text.
TTY is built in too, so `EP.EXE` works alone.

A document stores Word's font numbers. The description says which font each number is, and which one stands in for those the printer hasn't got.
Choosing another printer never changes the document.

Codes are only read when a job begins. Still missing in the format: the letters' own widths on proportional fonts of printers, looks that can't be combined, and the length of the paper.

Every code cites its manual and page, and is marked documented, emulated or tested on paper. Codes are never written from memory.

### Today's printers

On Linux and Windows the Print box lists the system's printers, the usual one first, and File as the last. The choice in Printer Setup says how it prints:

| Printer Setup | What the printer gets |
|---|---|
| PDF, or another description with letter widths and no codes | Pages with fonts, shading and pictures |
| One with codes, such as the Tandy DMP-133 | The same bytes as at a port on DOS |
| TTY | Plain text, the same bytes as at a port |

- `queue_print.c` knows the pages, `queue_linux.c` and `queue_windows.c` the system. DOS has none of it: there `queue_print.h` turns the calls into constants.
- **Linux:** the programs `lpstat`, `lpoptions` and `lp` of CUPS, started without a shell. Pages go there as a PDF file, with the numbers of the wanted ones.
- **Windows:** it takes no PDF, so the pages are drawn with Courier New, Arial and Times New Roman, which are as wide as the PDF's fonts. Each letter's place comes from
  the description, not from Windows. Bytes go to the spooler as RAW.
- A queue of CUPS without a driver ("raw") would print a PDF as pages of nonsense, so the box refuses that. Codes sent to a printer that doesn't know them can't be noticed: most queues don't say.
- Copies of bytes are one job that holds them several times, as not every queue repeats them.
- That the wanted pages exist is known before anything is sent. A job is never sent a second time. "Sent to" is all that EP claims.
- The file for the queue lies where only the user can read it, and is deleted at once.
- The checks use made-up printers and made-up programs of CUPS, so they can't print on paper. `tests/queue_check.c` draws the pages for Windows on a picture.

### Planned for paper

- What a printer lacks gets a stand-in: bold is struck twice, underline becomes a backspace and `_`, italic becomes underline.
- Every job ends with a form feed and is titled `Electric Platen`, so that other programs sharing a printer can recognise it.

| Family | Examples |
|---|---|
| Plain teletype | Any printer, any text queue |
| Teletype with backspace | Daisywheels, most dot-matrix printers |
| Epson FX (9-pin) | Epson FX/RX/MX, Okidata in FX mode, Star, Panasonic |
| Epson LQ (24-pin) | Epson LQ series and compatibles |
| IBM Graphics / Proprinter | IBM printers and compatibles |
| Tandy DP | Tandy DMP series |
| Okidata Microline | Oki printers in their own mode |
| Daisywheel (Diablo 630) | Diablo, Qume, NEC Spinwriter |
| HP PCL | LaserJet and compatibles |
| PostScript | PostScript lasers |

The first will be those that can be checked on real paper: both teletypes and Tandy DP. The others are written from manuals and marked as not
tested until someone prints with them. The [roadmap](#roadmap) has the order.

### Printer ports on DOS

The steps below are built. The printer draws its own letters, so there is far less to work out than for a PDF.

**In the Print box**

- Where to: LPT1 to LPT3, COM1 to COM4, or a file. Only ports that the PC has are offered. Then all pages, this page or from one to another, and the
  number of copies.
- For a COM port also its speed, data bits, parity, stop bits, and how the printer says "wait": by its cable (hardware) or by XON/XOFF. All must be the
  same as on the printer, whose manual or switches tell.
- `ep.ini` remembers the port (`print_to`), the letters and how bold and underline are made, but not the pages and copies.
- Printer Setup stays where the kind of printer is chosen; the port is a separate choice.

**How the bytes get there**

- The print engine and the printer's description make the bytes. `port_dos.c` only sends them, so everything before it can be checked with files.
- Parallel (`port_dos.c`): through the BIOS (INT 17h; the file names its sources), which also tells whether the printer is on, has paper and is ready. That works on every PC, and with programs that send a
  port elsewhere.
- Serial (`port_dos.c` too): by the chip itself, as the BIOS can't hear a printer say "wait" while it sends. EP uses no interrupts. It looks before
  each byte, and if several came from the printer meanwhile, the chip keeps the newest, which is the one that counts; a 16550's buffer is off for that.
- By cable, both DSR and CTS must be on. If a port's interrupts are on, another program such as a mouse driver listens to it: EP asks first, and
  puts everything back afterwards. An XOFF is remembered beyond the job, because the printer may still be full.
- The settings (`serial_box.c`) are asked for at a port's first print, and kept in `ep.ini` for each port (`com1` to `com4`).
- The page is worked out in pieces and sent as it goes. Nothing needs a copy of the job on the disk, which can be a nearly full floppy.

**When something goes wrong**

- EP looks at the printer before the first byte. If it is off, out of paper or not ready, a box says which, with Try Again and Cancel. Nothing was sent
  yet, so trying again is safe.
- If it stops in the middle, EP waits, says so in the progress box, and goes on from the same byte when the printer is ready. EP never
  sends anything twice by itself: part of it may be on paper already.
- A serial printer that says nothing can't be told from one that is switched off. The box then says only what EP knows.
- The box from `progress.c` shows the page and the time left. Esc stops the job. The printer still prints what it holds, so EP says that the page may
  be incomplete, and offers to push out the paper with a form feed.
- "Sent to LPT1" is all that EP claims at the end, not "Printed".

**In this order**

1. The Print box and plain text to a file, on all systems. Built.
2. The parallel port, with plain text and with backspace for bold and underline. Built; tried in an emulator, not on paper.
3. The serial port, by cable or XON/XOFF. Built; tried in an emulator with a made-up slow printer, not on a real PC or on paper.
4. The printer's own codes, beginning with the Tandy DMP-133. Built.

**How it is tested:** the bytes with files on every system, the ports in DOSBox-X, which can write what arrives there to a file.
The maintainer runs all prints on real printers. The BIOS calls and the serial chip's registers are looked up in a cited reference when they are built.

**Left out:** printing in the background while someone types. It would slow the typing.

## Differences

The program began as a close copy of the way Word 5.5 looks and works. It keeps that look, but new parts do what makes sense to today's
users. These differences are meant.

**Better than both, or new**

- Where the frames of two rows of a table touch, their lines are joined. The file stays the same.
- Save as PDF.
- Undo has no limit but the disk.

**Unlike Word 5.5**

- The look follows Word, but the keys are today's: Ctrl+S, Ctrl+C, Ctrl+Z and so on. Ctrl+T is italic, because a terminal can't tell Ctrl+I from Tab.
- A new page number is centered; Word puts it 7.25 inches from the left.
- A new header or footer is for all pages; Word leaves out the first.
- Index and contents marks are made in boxes; in Word they are typed and hidden by hand. A table of contents can go at the cursor.
- A mixed check box goes from `[-]` to On, Off and back to `[-]`; in Word every check box has `[-]`.

**Unlike the C++ version**

- Page Down and Page Up move the whole page and keep two rows, as in Word.
- Going far ahead shows the place at once; the C++ version counted all pages first.
- Print Preview opens before all pages are counted.
- Plain text keeps its letters and line ends; the C++ version always wrote UTF-8 with LF.
- Boxes show `[-]` or an empty field for what is mixed in a selection; the C++ version showed the first letter's setting.
- A layout for the very last paragraph adds an empty paragraph after it, as in Word, because the file can't hold it otherwise.
- A section whose looks come from a style can be changed directly.
- A new document has Word's margins of 1.25 inches from the start; the C++ version showed 1 inch until it was saved and opened again.
- An index gives the right page beside a frame at a page's end, where the C++ version's could name the next.
- The start-up screen is a simple box with a typewriter.

## Speed and memory

A slow 386 must keep up with typing. No new feature may make typing or scrolling slower. "Fast enough" means as fast as Word 5.5, timed in the same way.

Measured in DOSBox-X as a slow 386 (3,000 cycles), when the program still ran with 384 KB:

| What | Electric Platen | Word 5.5 |
|---|---|---|
| A letter, title page of `SHOPBOOK.DOC` (165 pages), Draft | 60 ms | 50 ms |
| The same in Layout | 120 ms | |
| A letter in `HANDBOOK.DOC` | 20 ms | 20 ms |
| Enter | 80 ms | 30 ms |
| The slowest Page Up, from the end of `SHOPBOOK.DOC` | 550 ms | 210 ms |
| Searching all of `SHOPBOOK.DOC` | 3 s | 4 to 5 s |
| Print Preview, a page of text, Quick | 4 s | |
| Print Preview, a full page with a picture, Quick | 8 s | |

The documents named here are in `tests/samples/old-demos`.

Memory left free: 52 KB with `REPORT.DOC` open, 44 KB with `SHOPBOOK.DOC`.

## Checks

- `make check` makes random edits and undoes them, also on a full disk, presses random keys on a made-up screen, and opens damaged files.
  Pages and sheets counted after an edit are compared with those made from nothing.
- `tests/saved.txt` has a sum for each saved sample. A changed sum means that saving changed. The first ones were made
  from files that had been checked in Word 5.5 itself.
- `tests/looks.txt` does the same for how documents look: where lines start, what stands where on each page, and the pages as drawn, dot for
  dot. It also covers the color schemes. The first sums were made when the last comparison with the C++ version had passed.
- Some checks need Microsoft's sample documents, which
  [aren't in the repository](../tests/samples/word55/README.md).
- `make check-windows` does the same with the Windows version, in Wine, and compares with the same sums: files saved on Windows and Linux are the same,
  byte for byte. `files_check.c` tries names, folders and replacing there.
- `make measure` builds a DOS program that measures memory and time.
- GitHub runs `make check` on Linux for every pull request and every push to `main`
  ([how](../CONTRIBUTING.md#the-automatic-check)).

## Roadmap

The order isn't settled. The largest open part is printing on paper. Numbers are
[issues on GitHub](https://github.com/ZeroBaud/electric-platen/issues), which have the current state.

**Printing and pages**

- Printing on paper ([#31](https://github.com/ZeroBaud/electric-platen/issues/31)), in this order:
  1. The Print box, and plain text for almost any older printer: to a file, a [printer port](#printer-ports-on-dos) or a print queue.
     The File menu keeps the choice of a printer, because it decides which fonts there are. The Print box uses the same choice.
     If the document uses fonts that a newly chosen printer hasn't got, a box names them and offers three ways:
     - **Cancel:** the old printer stays.
     - **Keep the fonts:** the document doesn't change, and the pages use substitutes. The font list says so, such as "Times (prints as Courier)".
     - **Choose other fonts:** the user picks a font of the new printer for each missing one.

     After the last two, lines and pages are laid out anew. Choosing other fonts changes the text of the document, as one step for Undo, but not
     its style sheet, which other documents may use. The substitute is already filled in for each font.

     Opening a document with fonts that the present printer hasn't got shows a warning box too, not only a line at the bottom. Its buttons are
     Keep Fonts, Choose Others and Change Printer. So that it stays rare, new users already start with the PDF printer, which has Courier, Helvetica and
     Times, and no longer with TTY. A printer that was chosen before stays.
     Save as PDF doesn't ask: it uses the PDF fonts only while it saves.
  2. Tandy DMP-133, with codes that were tested on paper. Built.
  3. [Today's printers](#todays-printers) on Linux and Windows. Built; not tried on paper yet.
  4. Epson FX, marked as not tested on paper until someone prints with it.
  5. Later: pictures on dot-matrix printers, LaserJet, PostScript, and Print Merge.
- Footnotes with marks other than numbers.
- Pictures ([#30](https://github.com/ZeroBaud/electric-platen/issues/30)): more kinds, and changing the size of one already there.
- Settings that are kept in the file but don't show yet: line numbers, mirror margins and side-by-side paragraphs.
- Index and contents count pages as Layout shows them, following the Hidden Text preference, so the numbers can differ from the printed pages.

**Editing**

- Several documents open at once, and Close ([#26](https://github.com/ZeroBaud/electric-platen/issues/26)).
- Reveal Codes, as WordPerfect had ([#23](https://github.com/ZeroBaud/electric-platen/issues/23)).
- Shortcut keys that can be changed ([#24](https://github.com/ZeroBaud/electric-platen/issues/24)).
- Templates for new documents ([#62](https://github.com/ZeroBaud/electric-platen/issues/62)): our own files, made from publishers' rules, not copies of their templates.
- Citations and a bibliography ([#61](https://github.com/ZeroBaud/electric-platen/issues/61)). How a Word 5.5 file keeps the sources is still to be decided.
- Linked spreadsheet tables ([#22](https://github.com/ZeroBaud/electric-platen/issues/22)). The link and the last values are kept already.
- A box for the document's summary information.
- Later, perhaps: Repeat, Glossary, Outline, Thesaurus, Hyphenate, Sort, Line Draw, Renumber and Macros. Not planned: File Management, Print Queue
  and DOS Commands.

**Files**

- A file format of our own ([#20](https://github.com/ZeroBaud/electric-platen/issues/20)) for what Word 5.5 files can't hold. `.EPD` is Word's layout with an extra
  block that has its own version number; `.EPZ` is the same, compressed. Saving as Word 5.5 will first list what would be lost. To be tested: whether Word 5.5 opens an
  `.EPD` and ignores the block.
- Real tables ([#68](https://github.com/ZeroBaud/electric-platen/issues/68)), which need `.EPD`.
- `.docx` and `.rtf` ([#21](https://github.com/ZeroBaud/electric-platen/issues/21)), to exchange documents with today's Word. How to do this in little memory is still to be decided.
- Markdown: `.md` files open and save unchanged, with their headings and emphasis colored on the screen and formatted on paper.

**Systems**

- More real DOS PCs; the first was a 486DX2/66 ([#17](https://github.com/ZeroBaud/electric-platen/issues/17)).
- Speed: as fast as Word 5.5 on every key ([#28](https://github.com/ZeroBaud/electric-platen/issues/28)).
- An installer for DOS that asks for the folders, printer and screen, and writes them to `ep.ini`.
