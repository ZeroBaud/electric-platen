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
 Esc  Menus    Ctrl+S  Save    Ctrl+F  Search
```

**[User's manual](docs/manual.md)** · **[Example documents](demos/README.md)** · **[What is planned](https://github.com/users/ZeroBaud/projects/5)**

> Version 0.6.0. It doesn't print on paper yet, but it saves the pages as PDF. Since this version it fits an ordinary DOS PC;
> the C++ program it was converted from ended with [0.5.0](https://github.com/ZeroBaud/electric-platen/tree/v0.5.0).

## What it does

- **Opens and saves Word for DOS documents** up to Word 5.5, with their formatting, footnotes, bookmarks and style sheets.
  Plain text files too.
- **Looks and works like Word 5.5:** pull-down menus, a ribbon with fonts and sizes, a ruler, dialog boxes and the mouse.
- **Shows the page as it will print** in Layout view, with columns, headers and frames in place, or one plain column in Draft view.
- **Formats** letters, paragraphs, tabs, borders, columns, margins, headers and footers.
- **Style sheets:** use Word's own `.STY` files, or make your own.
- **Inserts** footnotes, annotations, bookmarks, page numbers, pictures, whole files, an index and a table of contents.
- **Finds and replaces** text, and undoes as many steps as you like.
- **Handles long documents:** a book of 165 pages is no trouble on a PC with 384 KB of memory.
- **Shows the printed pages** in Print Preview, with real letters and pictures where the screen can, and **saves them as a PDF file.**

Still to come: printing on paper. Commands that aren't ready are grey in the menus.

## What you need

| System | Needs |
|---|---|
| MS-DOS | 384 KB of memory. A mouse is optional. Copy `EP.EXE` and you are done; the folders `printers` and `fonts` beside it add more fonts and the pictures in Print Preview |
| Linux | A terminal of at least 80 columns by 25 rows. It works over SSH too |
| Windows | Not ready yet |

On DOS it has been tried only in the DOSBox-X emulator so far, not on a real PC.
If you try it on one, please [tell us how it went](https://github.com/ZeroBaud/electric-platen/issues).

**Keep a copy of documents that matter to you.** Saving also keeps the previous version, with the ending `.BAK`.

## Try it

There is nothing to download yet, so you build it yourself. On Linux you need a C compiler, `make` and ncurses:

```
make
build/ep demos/NEWSLET.DOC
```

For DOS you also need [Open Watcom](https://github.com/open-watcom/open-watcom-v2) 2.0 in `/opt/watcom`:

```
make dos                # makes build/dos/EP.EXE
```

## First steps

Press **Alt** and a letter to open a menu, or **F10**. **Esc** goes back. The bottom line says what each command does.

| Keys | Do |
|---|---|
| Shift + arrows | Select text |
| Ctrl+B, Ctrl+U, Ctrl+T | Bold, underline, italic |
| Ctrl+X, Ctrl+C, Ctrl+V | Cut, copy, paste |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+F, F3 | Search, find next |
| Ctrl+O, Ctrl+S, Ctrl+Q | Open, save, exit |

The [manual](docs/manual.md) has the rest, from a first letter to an index.

## Credits

Written by ZeroBaud with the help of AI coding assistants: Claude (Anthropic)
and Codex (OpenAI).

The letters in Print Preview are the [Liberation Fonts](https://github.com/liberationfonts/liberation-fonts),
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

## For developers

How it works, and why: [docs/design.md](docs/design.md). `make check` runs the tests and needs Python 3.
The old C++ version is kept in `archive/cpp`.
