# Electric Platen

A full-screen word processor in the style of Word 5.5 for DOS. It opens and
saves Word for DOS (`.DOC`) documents and plain text.

Draft view, shortened and without colours:

```
  File   Edit   View   Insert   Format   Utilities                        Help
  Font   Fixed 10 cpi ▼   Size   12 pt    ▼                        B   I   U
                                   LETTER.DOC
▏      Dear neighbor,                                                          ↑
▏                                                                              █
▏      Thank you for the lovely evening ...                                    █
                         [text area shortened here]
▏                                                                              ↓
▏
 Page 1 of 1   │ Line 1   Col 1                                            TTY
 Esc  Menus    F1  About    Ctrl+S  Save    Ctrl+F  Search
```

Version 0.5.0. Editing, Word files and Print Preview work; printing does not yet.
See [where it stands](#where-it-stands).

**Electric Platen is being converted to C**, because version 0.5.0, in C++, needs too much
memory for a real DOS PC. The [C version](#the-c-version) runs on one with 384 KB. It will be version 0.6.0
when it can do all that 0.5.0 can. Until then 0.5.0 is the one to use, though it is no longer developed.

| Branch | Holds |
|---|---|
| `main` | Version 0.5.0, in C++ |
| `c-version` | The C version, with every finished step; the C++ code is in [`archive/cpp`](archive/cpp) |

## Features

These are version 0.5.0's. [The C version](#the-c-version) says which it has so far.

- Pull-down menus, a font and size ribbon, scroll bars and dialog boxes.
- Word wrap, page, column and section breaks, selection, undo and redo, cut, copy and paste,
  search and replace.
- Draft and Layout views, switched with Ctrl+L. Draft is one long column at
  the section's width. Layout shows the page as it prints, with columns side
  by side. Both views are editable; the choice is remembered.
- Character formatting, including bold, italic, underline, capitals and
  raised or lowered text. The screen uses fixed-size cells to approximate it.
- Styles work without setting anything up: a document without a style sheet uses the built-in
  Normal one. Saving changed styles makes a new sheet; Normal stays as it is unless you save
  over `NORMAL.STY` yourself.
- **Format > Attach Style Sheet** selects a `.STY` in the file browser or detaches it.
  A missing file offers to create an empty sheet. Attachment changes undo in one step.
- **Format > Record Style** captures the cursor's resolved formatting in a new or
  existing style. Sheet changes have undo/redo and are kept in memory until saved;
  Close, Open, attachment changes and Exit ask about unsaved sheets.
- **Format > Apply Style** lists names, keys, remarks and formatting descriptions.
  Type a style key to select it, then Enter to apply it. The status bar shows
  the paragraph's style; click it for a list.
- **File > Print Preview** shows the finished pages on paper. Printing itself is not built yet.
  Choose PDF in **File > Printer Setup** to see lines break by the real letter widths of Courier,
  Helvetica and Times. Terminals that can show pictures (Sixel; Windows Terminal 1.22 or later is
  one) show the pages as they will look, with PCX pictures and Word's screen captures. Others show text.
  Over ssh from Windows, tmux needs `tmux set -g allow-passthrough on`.
  On DOS the preview uses the video card's graphics (EGA, VGA or SVGA with VESA); **View > Preferences >
  Preview Screen** chooses the resolution and colors.
- **View > Printed Line Breaks** breaks lines in the editor where the chosen printer will. Long
  lines then run into the margin.
- The ribbon shows the alignment (◄ left, ↔ center, ► right, ≡ justified); click to change it.
- **Format > Define Styles** lists the sheet's styles and adds, changes, deletes and saves them.
  A style that is in use can't be deleted.
- Shows attached Word style sheets, including paragraph and character styles, while
  keeping the document's stored style references. Finds DOS names beside the document.
- Shows stored paragraph indents, alignment, spacing, borders and shading.
  Tab inserts a real tab; stored tab stops are used and shown on the ruler.
- **Tab stops on the ruler** (View > Ruler): click to set one, drag to move it, drag it off the ruler
  to remove it, double-click for Format > Tabs. **Format > Tabs on Ruler** does the same with the keys.
- Changes paragraph alignment, indents, spacing, page breaks, tab stops, borders and shading.
- **Format > Header/Footer** makes selected paragraphs running text, chooses first/odd/even
  pages and sets their distance from the page edge. Layout repeats them above and below the body.
- **Format > Position** places any body paragraph in a frame, with text flowing around it in Layout.
- Changes section columns, starts, numbering settings and footnote placement.
- Changes page size and margins, for the whole document or one section.
- **Insert > Page Numbers** numbers the pages at the top or bottom, in five styles, for the whole
  document or one section. Layout view shows them.
- **Insert > Picture** puts a link to a picture file in the text, as Word 5.5 does. The page
  shows a box of its size and name; the picture itself is not drawn yet.
- Footnotes, numbered by themselves: **Insert > Footnote** adds a number and goes to the
  note, and **Insert > Leave Footnote** goes back. Double-clicking a number does too.
- **Insert > Annotation** adds a numbered remark with your initials, and the date and time if you like.
- **Insert > Index** and **Table of Contents** collect the words marked with **Index Entry** and
  the paragraphs marked with **Heading**, with their page numbers. Run them again to update.
- **Insert > File** puts a whole document into the one you are writing, with its formatting,
  footnotes and sections. The last part takes the margins of the place it lands in.
- **Insert > Bookmark** names a place or some words, lists the bookmarks in the document,
  and goes back to them.
- Date, page and time fields show their values. A linked picture gets a box
  with its name; the picture itself is not shown yet.
- Opens and saves Word for DOS files up to Word 5.5, keeping character and
  paragraph formatting, sections, notes, bookmarks and document information.
  These are not Word for Windows `.doc` files.
- Reads plain text as UTF-8, or CP437 if it is not valid UTF-8. Version 0.5.0 saves it as UTF-8; the C version
  keeps the letters and line ends the file had.
- A skippable start-up screen, display preferences and 23 colour schemes.

Linux runs in a terminal, including over SSH. Use at least 80 columns by 25 rows.
Version 0.5.0 runs on MS-DOS on a 386 or better with VGA and the CWSDPMI memory
extender beside the program. DOS support is early: tried only in DOSBox-X,
never on a real PC. There is no ready-made DOS program to download.
Windows has not been built or tried yet.

## Try it

The [`demos`](demos/README.md) folder has documents that show these features, such as
a newsletter in columns and a report with footnotes.

## Where it stands

As of December 25, 2026. This is version 0.5.0, in C++, which is no longer developed. For the other one see
[the C version](#the-c-version).

| Part | State |
|---|---|
| Editing, search, undo, mouse, colour schemes | Working |
| Word for DOS files, opened and saved | Working; checked against Word 5.5 itself |
| Insert menu | Finished, in 0.3.0 |
| Format menu | Finished, in 0.4.0 |
| Print Preview | Finished, in 0.5.0 |
| Printing | Not built; planned for the C version |
| Linux | The main system: built and tested there |
| MS-DOS | Runs in DOSBox-X at 386 speed; never tried on a real PC |
| Windows | Not built or tried yet |

**If you saved Word files with 0.3.0 or earlier:** those versions lost where positioned
pictures and paragraphs stand on the page ([#52](https://github.com/ZeroBaud/electric-platen/issues/52)).
0.3.1 keeps them. Go back to the original of such a file.

These do not work yet:

- Printing.
- Showing pictures while editing: a named box stands in their place.
- Footnotes at the foot of their page in Layout.
- Linked spreadsheets.
- More than one document open at a time.

On a 386, some keys are still slower than in Word 5.5, mostly in long documents and in Layout view.

### The C version

It is in the folder [`src`](src). On DOS it is an ordinary 16-bit program, as Word 5.5 was: `EP.EXE` needs
nothing beside it. The document stays on disk and only the parts in use are in memory, so its
length hardly matters: a document of 70,000 paragraphs opens, can be edited and is saved on a PC with 384 KB. It has
run in DOSBox-X only, not yet on a real PC.

| Part | State |
|---|---|
| Word for DOS and plain text files, opened and saved | Built; checked against Word 5.5 |
| Typing, selecting, undo and redo, cut, copy and paste | Built |
| File, Insert and Format menus, style sheets | Built, but not Print and Print Preview |
| Draft view with page breaks and page numbers | Built |
| Start-up screen | Built |
| Mouse | Built; on DOS it needs a mouse driver |
| Search and replace | Next |
| Help, About, Preferences, colour schemes, Printed Line Breaks | After that |
| Layout view | To do |
| Print Preview, printing and PDF | To do |

What the menus show in grey isn't built. The [issues](https://github.com/ZeroBaud/electric-platen/issues/60) follow the work.

File > Printer Setup chooses whose fonts the lists show, if the folder `printers` is beside the program. Its choice is kept in `ep.ini`,
on DOS beside the program and on Linux in `~/.config/electric-platen`. Two lines there can be written by hand for now:
`mouse = off` and `splash_screen = off`. Saving keeps the file as it was before under the same name with `.BAK`.

While it runs, a temporary file `EPTMPnnn.TMP` may stand in the folder that `TEMP` names, or else in the current one.
If the computer stops in the middle, it can be deleted.

`build/ep NAME.DOC` opens that file, or starts a new one if there is none; without a name it starts an empty document. F10, Escape or
Alt and a letter opens the menus. Shift with the cursor keys selects text, Ctrl+A all of it.
Ctrl+X, Ctrl+C and Ctrl+V cut, copy and paste. Ctrl+B is bold, Ctrl+U underline,
Ctrl+N starts a new document, Ctrl+O opens one, Ctrl+S saves, Ctrl+Q leaves, Ctrl+Z and Ctrl+Y undo and redo.
F2 and F4 drop the lists of fonts and sizes. The mouse works as [described below](#use), but can't be switched off in a menu yet.

The steps to come are in the [design](docs/design.md#the-c-version).

## Build

The C version needs a C compiler, make and wide-character ncurses on Linux. For DOS it needs
[Open Watcom](https://github.com/open-watcom/open-watcom-v2) 2.0 in `/opt/watcom`, or where `WATCOM` says:

```
make                    # Linux: build/ep
make dos                # DOS: build/dos/EP.EXE
make check              # all checks; needs Python 3
build/ep demos/NEWSLET.DOC
```

To build version 0.5.0, check out its tag; the README there says how.

## Use

This is about version 0.5.0, in C++. The keys of the C version are [above](#the-c-version).

```
build/ep                # new document
build/ep letter.doc     # open a file
build/ep --version
```

Any key skips the start-up screen. Opening a file skips it too.
Turn it off with **View > Preferences > Show splash screen**.

| Key | Does |
|---|---|
| Arrows, Home, End, PgUp, PgDn | Move |
| Shift+arrows, Shift+Home/End | Select text |
| Alt+letter | Open a menu (Alt+F for File) |
| Esc or F10; Alt alone on DOS | Select the menu bar |
| Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Q | New, Open, Save, Exit |
| Ctrl+Z, Ctrl+Y | Undo, Redo |
| Ctrl+X, Ctrl+C, Ctrl+V, Ctrl+A | Cut, Copy, Paste, Select All |
| Ctrl+F, F3 | Search, Find Next |
| F2, F4 | Drop the list of fonts or sizes; a size can also be typed |
| Ctrl+H (DOS) | Replace; use Edit > Replace in a terminal |
| Ctrl+L | Switch Draft and Layout |
| Ctrl+B, Ctrl+T | Toggle bold, italic |
| Ctrl+I (DOS) | Toggle italic; in a terminal this is Tab |
| Ctrl+U, Ctrl+D, Ctrl+K | Toggle underline, double underline, strikethrough |
| F1 | About |

The mouse places the cursor with a click, selects by dragging, selects a word
with a double-click, and scrolls with the wheel. Shift+click extends a selection
when the terminal passes it through. Menus, ribbon controls, dialog controls,
file lists and scroll bars also accept the mouse. The red title-row x closes the
document, asking about unsaved changes, and starts an empty one.
**View > Preferences > Mouse** switches capture off immediately and is remembered.
Use Shift+drag for the terminal's own copying (or turn Mouse off).

Menus show the active shortcuts; grey commands are not available yet.
In dialog boxes, Tab and Shift+Tab move between controls, Space changes a
choice, Enter accepts and Esc cancels. Enter presses the focused button, or
OK when a field has the focus. Alt with an underlined letter selects a control.

**Save** keeps the file's format. **Save As** offers Word document or plain text;
DOC and TXT endings select the format. New documents start as Word documents.
Save as Word to keep formatting. The program asks before exporting a Word
file as plain text or replacing characters its code page cannot hold.
Content it cannot save safely is listed on opening and blocks Word saving.

Use **Format > Character** (Alt+O, C) to format selected text or the next text
you type. Only fields you change affect the selection.
**Format > Paragraph** (Alt+O, P) sets alignment, indents, spacing and what stays
together on a page, for every paragraph the selection touches. Sizes can be typed in
inches, `cm`, `pt` or `lines`. A field that is empty differs between the paragraphs, and
stays as it is unless you fill it in. When the named style sheet is available, direct changes keep the style number
and store the complete effective formatting. Missing sheets use the existing fallback.
**Format > Tabs** (Alt+O, T) sets, moves and clears tab stops: left, center, right or on
the decimal point, with dots, dashes or a line in the gap.
**Format > Borders** (Alt+O, B) draws a box or single sides around paragraphs, and shades them.
**Format > Margins** (Alt+O, M) sets the paper (Letter, Legal, A4 or your own size) and the
margins of every section the selection touches.
**Format > Header/Footer** (Alt+O, H) makes every touched paragraph Body text, Header or Footer.
Choose First, Odd and Even pages independently, and whether it lines up with the left margin or the
edge of the paper. Distance is from the top for a header and from
the bottom for a footer; it belongs to the section. Draft marks the sources with H/F in the window gutter when borders are shown.
Layout repeats them at rounded screen-cell positions, outside the body flow; use Draft to edit a
source hidden by its current page choice. Headers span all columns.
**Format > Position** (Alt+O, O) sets horizontal and vertical place and their reference frames,
paragraph width and distance from text. Choose a named place or type inches, cm or pt.
Mixed blanks preserve each paragraph's own setting. In line returns it to body flow.
Layout shows fixed-cell frames and flows text around their rectangles; Draft keeps source order.
Inside and Outside change sides between odd and even pages. See the
[format coverage](docs/reference/word-doc-format/COVERAGE.md#format-position) for screen limits.
**Format > Section** sets columns and spacing, where sections start, numbering and footnote placement.
Numbering settings and footnote placement are saved but not shown on screen yet.
**File > Printer Setup** chooses a font description, not a working printer.
See [Fonts](docs/design.md#fonts).

**View** switches Layout, Ruler, Ribbon and Status Bar. **Preferences** controls
non-printing symbols, screen borders, menus, scroll bars and the start-up screen.
Showing tabs, spaces and paragraph marks does not change the document.

In **Preferences > Colors**, choose one of 23 schemes, or change individual
screen parts. Platen is the default; Classic Blue, Black and Black and White
are among the other choices. Changes preview on the screen; Cancel restores
the previous colours. Reset this part restores that part from the chosen scheme.
Colors saves with its own OK, even if you then cancel Preferences.
On DOS VGA, each scheme loads its own 16 colours; the old colours return on exit.

Display choices are saved in `ep.ini`: on Linux in
`$XDG_CONFIG_HOME/electric-platen/ep.ini`, or `~/.config/electric-platen/ep.ini`;
on DOS beside the program. Draft is the default view. The ribbon, status bar
and tab marks start on; the ruler, spaces and paragraph marks start off.
The printer chosen in File > Printer Setup is remembered there too.

## Credits

Written by ZeroBaud with the help of AI coding assistants: Claude (Anthropic)
and Codex (OpenAI).

The letters in the graphical Print Preview are the [Liberation Fonts](https://github.com/liberationfonts/liberation-fonts),
under the SIL Open Font License 1.1 ([fonts/LICENSE.txt](fonts/LICENSE.txt)).

The MS-DOS program is built with [Open Watcom](https://github.com/open-watcom/open-watcom-v2) and contains
parts of its run-time library, copyright Open Watcom Contributors and Sybase, Inc., under the Sybase Open Watcom Public
License 1.0. Their source code is available there under that license. `NOTICE` has the details and must go along with `EP.EXE`.

Published palettes (intermediate shades are our own):

- [Dracula](https://github.com/dracula/dracula-theme): MIT.
- [Nord](https://github.com/nordtheme/nord): MIT.
- [Catppuccin](https://github.com/catppuccin/palette): MIT.
- [Gruvbox](https://github.com/morhetz/gruvbox): MIT.
- [One Dark (Atom)](https://github.com/atom/one-dark-syntax): MIT.
- [Solarized](https://github.com/altercation/solarized): MIT.
- [Tokyo Night](https://github.com/folke/tokyonight.nvim): Apache-2.0.

The app-inspired schemes are our own designs.

## Licence

GNU General Public License version 3 or later ([COPYING](COPYING)), with one
added term: the "Original author: ZeroBaud" credit in the About box must be
kept ([NOTICE](NOTICE)).

Electric Platen is not made by or connected with Microsoft and contains no
Microsoft code. Some tests use Microsoft's Word 5.5 sample documents, which
are not included: see [tests/samples/word55/README.md](tests/samples/word55/README.md).

How it works and what's planned: [docs/design.md](docs/design.md).
