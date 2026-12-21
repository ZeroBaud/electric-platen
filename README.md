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

Version 0.0.2. Early days: editing and files work; printing is next.

## Features

- Word-processor screen: menu bar with pull-down menus, document window with
  scroll bars, status line, dialog boxes.
- Word wrap and page breaks shown as you type.
- Opens and saves Word for DOS documents (up to Word 5.5), keeping their
  character and paragraph formatting.
- Opens and saves plain text, in UTF-8 or DOS code pages 437 and 850.
- Works in any terminal, including over SSH and on narrow screens.

## Coming

- Bold, italic, underline and fonts, shown on screen.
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
| Alt+letter | Open a menu (Alt+F for File) |
| Esc or F10 | Select the menu bar |
| Tab, Enter, Esc | Move, choose, cancel in dialogs |
| F1 | About |

**Save** keeps a file's format. **Save As** asks for Word document or plain
text: it picks Word for names ending `.DOC` and plain text otherwise, and
you can change it.

Word's special characters are shown as symbols: tab →, new line ↓, page
break ≡, column break ║, fields such as the date •.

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
