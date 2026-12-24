# Electric Platen

A full-screen word processor for the terminal, in the style of the DOS word
processors of the 1980s. It opens and saves Microsoft Word for DOS (`.DOC`)
documents and plain text.

```
 File  Edit  View  Insert  Format  Utilities                    Help
 Style:[Normal]  Font:[Pica 10 cpi]                      Bld Ital Ul
┌─────────────────────────── LETTER.DOC ───────────────────────────┐
│Dear neighbor,                                                    ↑
│                                                                  ▒
│Thank you for the lovely evening ...                              ▒
└←▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒→┘
Pg1 Li1 Co15                <F1=Help>                Electric Platen
Esc or F10 for menus. Alt+letter opens a menu.
```

Version 0.0.10. Early days: editing, character formatting and files work; printing is next.

## Features

- Word-processor screen: menu bar with pull-down menus, document window with
  scroll bars, status line, dialog boxes.
- Word wrap and page breaks shown as you type.
- View controls for the ruler, ribbon and status bar; Preferences for screen
  details and non-printing symbols, remembered between runs.
- Shift selection, Format Character, live font/size and style indicators,
  and printer font descriptions (default TTY).
- Opens and saves Word for DOS documents (up to Word 5.5), keeping their
  character and paragraph formatting. Header names, document options, checksums,
  code page, sections, summary and the formatted-before-autosave flag are decoded and rebuilt.
  Footnotes, annotations, bookmarks and sequences keep their links through edits.
  Unsupported content is listed on opening and blocks Word saving under every name.
  Plain-text export and code-page character replacement require confirmation.
- Opens and saves plain text, in UTF-8 or DOS code pages 437 and 850.
- Works in any terminal of at least 80 columns by 25 rows, including over SSH.

## Coming

- Printing to many kinds of printers, from 1980s dot-matrix and daisywheel
  printers to modern ones, through printer description files, with a text
  print preview.
- Markdown with syntax highlighting, and saving as PDF.
- Windows and MS-DOS versions.

## Build

Needs a C++20 compiler, CMake and ncurses (wide-character version).

```
cmake -S . -B build
cmake --build build
build/ep_tests          # run the tests
```

## Use

```
build/ep                # new document
build/ep letter.doc     # open a file
build/ep --version
```

| Key | Does |
|---|---|
| Arrows, Home, End, PgUp, PgDn | Move |
| Shift+arrows, Shift+Home/End | Select text |
| Alt+letter | Open a menu (Alt+F for File) |
| Esc or F10 | Select the menu bar |
| Tab, Enter, Esc | Move, choose, cancel in dialogs |
| Ctrl+B, Ctrl+T | Toggle bold, italic |
| Ctrl+U, Ctrl+D, Ctrl+K | Toggle underline, double underline, strikethrough |
| F1 | About |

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


Dialogs share these keys: Tab and Shift+Tab wrap through enabled controls; arrows
move within choices or between buttons. Space changes the focused control or
presses its button. Enter presses the focused button, otherwise OK; Esc cancels.
Underlined letters work with Alt anywhere, or alone outside text fields and lists.
Checkbox letters also toggle; choice and field letters focus. Unused Alt letters
do nothing. In Open, letters in the file list find the next matching name, wrapping.
OK and Cancel have no letters. Colors keeps its foreground/background letters.

**Save** keeps a file's format. **Save As** offers Word document or plain text.
DOC and TXT endings select their format; changing the type changes those endings.
A name without an ending receives the chosen ending, except when keeping its existing name.
New documents start as Word documents.

Use **Format > Character** (Alt+O, C, or Esc and the menu arrows) to format
selected text, or set the format for the next text typed. Tab moves between
fields using the common dialog keys.
Only fields changed in the dialog affect a selection. Formatting shortcuts
turn an attribute off if the whole selection has it, otherwise on for all.
Without a selection they affect the text typed next. Ctrl+I remains Tab.
**File > Printer Setup** chooses the font description.
Save as Word to keep formatting; plain text cannot store it. Terminal cells
approximate some attributes. Preferences > Colors assigns colours to each screen
part, break line and formatting group. Twenty-three grouped schemes, including Platen (the default), Classic Blue, Black and Black and White,
provide starting choices; Reset this part restores the last chosen scheme. Black and White uses terminal
attributes for formatting. Bold and underline retain their attributes and can have optional colours.
See [Fonts](docs/design.md#fonts).

Automatic page boundaries are solid lines labelled "page N". User page
breaks are solid lines labelled "page break". Section breaks are
double lines, with the next section's number and column count in the centre
(or "End of section N" at the end of the document). Selected breaks appear
in reverse video. Section information is read and saved with its breaks, including after editing.

Other special characters are shown as symbols: tab →, new line ↓, column
break ║, fields such as the date •.

**View** toggles Ruler (R), Ribbon (B) and Status Bar (S); an asterisk marks
those shown. **Preferences** (E) groups check boxes for non-printing symbols,
menu, borders, message bar, scroll bars and status line numbers, using the common
dialog keys.
Show All checks or clears Tabs, Paragraph Marks and Spaces together. Display
symbols never affect wrapping or pagination. Hidden menus still open with Alt+letter, Esc or F10;
messages appear until the next key even with the message bar hidden.
The ruler measures the cursor section’s column width at ten cells per inch;
normal view wraps each section at that width and shows stored borders and shading.
Its page count follows one long column, rather than printed multicolumn pages;
paragraph indents and alignment appear in the text; tab stops remain planned.

Preferences save immediately as `name = on` or `name = off` in `ep.ini`, with
`#` comments and unknown lines preserved. Linux uses
`$XDG_CONFIG_HOME/electric-platen/ep.ini`, or `~/.config/electric-platen/ep.ini`;
Windows uses `%APPDATA%\Electric Platen\ep.ini`; DOS keeps it beside the program.
Missing files and invalid values use defaults: ribbon, status bar, tabs and
screen furniture on; ruler and the other non-printing symbols off.
Colors shows schemes, a scrolling part list and a lettered colour grid beside it.
The selected part stays highlighted. A titled sample shows that part and names its colours.
Tab visits Scheme, Part, OK, Cancel and Reset; the dialog opens on Part.
Arrows, page keys and Home/End move the part; Arrows browse the focused scheme list; typing an initial jumps to a name.
Schemes preview throughout the screen; Cancel restores the original colours.
Bold and Underline offer s for Same as document text. Eight-colour screens offer
A-H only; monochrome screens show names without blocks. Low contrast warns
"Hard to read" without blocking OK.
OK applies and saves colours even if Preferences is then cancelled; Cancel or Esc
discards the colour draft. Reset this part restores its last chosen scheme. Colours save as `color_ribbon = black
on cyan` or
`color_italic = yellow`. Decorations inherit the document background. Invisible
choices block OK; invalid saved values fall back to visible defaults.
The sixteen DOS colours include dark grey and seven bright colours; the original
names, including yellow, keep their saved meanings. Bright backgrounds are supported.
Display fallback on eight-colour screens preserves saved choices and repairs colour
collisions. Bold and Underline default to `same as document text`; explicit colours
keep their attributes. Existing formatting colours take priority over these two;
bold takes priority over underline when both have colours. DOS defaults underline
to bright cyan because colour text screens cannot underline (not yet run on DOS).

Shortcut letters use Menu letter colour and underline, retaining the item's
background. Highlighted letter defaults to bright yellow in the four original schemes
and is saved as `color_highlighted_letter`. A letter matching its background
uses the item's text colour instead. Black and White and terminals without
colour use bold and underline. Disabled items have no shortcut emphasis.
In Colors, a-p sets foreground and Shift+letter sets background wherever focus is.
R or Alt+R resets the part; Scheme and Part are reached with Tab. Alt+colour letters do nothing.

Save errors appear on screen and editing continues. Customize (shortcut keys)
remains planned.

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

## Credits

Written by ZeroBaud with the help of AI coding assistants: Claude (Anthropic)
and Codex (OpenAI).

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
