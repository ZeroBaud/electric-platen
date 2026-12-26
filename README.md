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

**[Example documents](demos/README.md)** · **[What is planned](https://github.com/users/ZeroBaud/projects/5)**

> This is version 0.5.0, the last one in C++. It runs on Linux and can't print yet.
> The next version is being rewritten in C to run on a real DOS PC with 384 KB of memory. It isn't finished,
> but you can follow it on the branch [`c-version`](https://github.com/ZeroBaud/electric-platen/tree/c-version).

## What it does

- **Opens and saves Word for DOS documents** up to Word 5.5, with their formatting, footnotes, bookmarks and style sheets.
  Plain text files too. Word for Windows files don't work.
- **Looks and works like Word 5.5:** pull-down menus, a ribbon with fonts and sizes, a ruler, dialog boxes and the mouse.
- **Shows the page** in Layout view, with columns, headers and frames in place, or one plain column in Draft view.
- **Print Preview** shows the finished pages, with pictures if your terminal can show them.
- **Formats** letters, paragraphs, tabs, borders, columns, margins, headers and footers.
- **Style sheets:** use Word's own `.STY` files, or make your own.
- **Inserts** footnotes, annotations, bookmarks, page numbers, pictures, whole files, an index and a table of contents.
- **Finds and replaces** text, and undoes and redoes your changes.
- **23 color schemes**, or pick your own colors.

It can't print yet, or open more than one document at a time.

## What you need

| System | Needs |
|---|---|
| Linux | A terminal of at least 80 columns by 25 rows. It works over SSH too |
| MS-DOS | Wait for the C version: 0.5.0 needs more memory than a real PC of the time has |
| Windows | Not ready yet |

**Keep a copy of documents that matter to you.** If you saved Word files with version 0.3.0 or earlier, go back to
the originals: those versions lost the place of positioned pictures and paragraphs
([#52](https://github.com/ZeroBaud/electric-platen/issues/52)).

## Try it

There is nothing to download yet, so you build it yourself. You need a C++20 compiler, CMake 3.20 or later and
wide-character ncurses:

```
cmake -S . -B build
cmake --build build
build/ep demos/NEWSLET.DOC
```

## Use

Press **Alt** and a letter to open a menu, or **F10**. **Esc** goes back.

| Keys | Do |
|---|---|
| Shift + arrows | Select text |
| Ctrl+B, Ctrl+U, Ctrl+T | Bold, underline, italic |
| Ctrl+X, Ctrl+C, Ctrl+V | Cut, copy, paste |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+F, F3 | Search, find next |
| Ctrl+L | Switch between Draft and Layout view |
| Ctrl+O, Ctrl+S, Ctrl+Q | Open, save, exit |

Your choices in **View** and **Preferences** are kept in `~/.config/electric-platen/ep.ini`.
The [full guide to 0.5.0](https://github.com/ZeroBaud/electric-platen/blob/1bc2865f0c049981d00aab5a4896d27688925f2b/README.md#use)
explains every key and dialog box.

## Credits

Written by ZeroBaud with the help of AI coding assistants: Claude (Anthropic)
and Codex (OpenAI).

The letters in the graphical Print Preview are the [Liberation Fonts](https://github.com/liberationfonts/liberation-fonts),
under the SIL Open Font License 1.1 ([fonts/LICENSE.txt](fonts/LICENSE.txt)).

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

## For developers

How it works, and why: [docs/design.md](docs/design.md). `ctest --test-dir build --output-on-failure` runs the tests.
New work happens on the branch `c-version`, not here.
