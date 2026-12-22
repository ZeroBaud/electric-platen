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

Version 0.0.4. Early days: editing, character formatting and files work; printing is next.

## Features

- Word-processor screen: menu bar with pull-down menus, document window with
  scroll bars, status line, dialog boxes.
- Word wrap and page breaks shown as you type.
- Shift selection, Format Character, live font/size and style indicators,
  and printer font descriptions (default TTY).
- Opens and saves Word for DOS documents (up to Word 5.5), keeping their
  character and paragraph formatting.
- Opens and saves plain text, in UTF-8 or DOS code pages 437 and 850.
- Works in any terminal, including over SSH and on narrow screens.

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

**Save** keeps a file's format. **Save As** asks for Word document or plain
text: it picks Word for names ending `.DOC` and plain text otherwise, and
you can change it.

Use **Format > Character** (Alt+O, C, or Esc and the menu arrows) to format
selected text, or set the format for the next text typed. Tab moves between
fields; Left/Right or Space changes a value; Enter applies; Esc cancels.
Only fields changed in the dialog affect a selection. Formatting shortcuts
turn an attribute off if the whole selection has it, otherwise on for all.
Without a selection they affect the text typed next. Ctrl+I remains Tab.
**File > Printer Setup** chooses the font description.
Save as Word to keep formatting; plain text cannot store it. Terminal cells
approximate some attributes. On blue, italic is yellow, double underline green,
strikethrough red, small capitals and raised/lowered text cyan, and hidden
text black. Two or more of these groups use magenta. Bold and underline keep
their attributes; terminals without colour keep the attribute approximations.
See [Fonts](docs/design.md#fonts).

Automatic page boundaries are cyan solid lines labelled "page N". User page
breaks are yellow solid lines labelled "page break". Section breaks are green
double lines, with the next section's number and column count in the centre
(or "End of section N" at the end of the document). Selected breaks appear
in reverse video. Section information is read from Word files; saving writes
section breaks as page breaks, without keeping section properties.

Other special characters are shown as symbols: tab →, new line ↓, column
break ║, fields such as the date •.

User page breaks start the following text on line 1 of the next numbered page.
The break rule belongs to the page it ends and does not consume a body line.
Section breaks currently do the same; same-page sections await page formatting.
Insert > Page Break replaces selected text and ends the paragraph, keeping the
typing format. Backspace and Delete remove it as one character. ncurses does not
provide a distinct Ctrl+Enter key here, so no shortcut is assigned.
Word files keep inserted breaks. Plain text writes character 12, but opening
plain text still drops it.

Open remembers the last folder browsed in Open or Save As, including cancelled
dialogs, for the current run only. A startup file or a typed file path also sets
that folder. Save As uses the document's folder when named, or the remembered
folder when unnamed. An unavailable remembered folder falls back to the startup
folder.

## Credits

Written by ZeroBaud with the help of AI coding assistants: Claude (Anthropic)
and Codex (OpenAI).

## Licence

GNU General Public License version 3 or later ([COPYING](COPYING)), with one
added term: the "Original author: ZeroBaud" credit in the About box must be
kept ([NOTICE](NOTICE)).

Electric Platen is not made by or connected with Microsoft and contains no
Microsoft code. Some tests use Microsoft's Word 5.5 sample documents, which
are not included: see [tests/samples/word55/README.md](tests/samples/word55/README.md).

How it works and what's planned: [docs/design.md](docs/design.md).
