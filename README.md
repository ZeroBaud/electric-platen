# Electric Platen

A full-screen word processor in the style of Word 5.5 for DOS. It opens and
saves Word for DOS (`.DOC`) documents and plain text.

![The screen: a newsletter in three columns, in Layout view](docs/pictures/layout.png)

**[User's manual](docs/manual.md)** · **[Example documents](demos)** · **[Changes](CHANGELOG.md)** · **[What is planned](https://github.com/users/ZeroBaud/projects/5)**

> Version 0.9.0. On DOS it prints with the printer's own fonts on a Tandy DMP-133, and plain text on others. On Linux and Windows it prints on today's printers too. It saves the pages as PDF everywhere.

## What it does

Do you have old Word for DOS files? Electric Platen opens, edits and saves Word 5.5 for DOS `.DOC` documents on Linux and on DOS.

- **Opens and saves Word for DOS documents** up to Word 5.5, with their formatting, footnotes, bookmarks and style sheets.
  Plain text files too.
- **Looks and works like Word 5.5:** pull-down menus, a ribbon with fonts and sizes, a ruler, dialog boxes and the mouse.
- **Shows the page as it will print** in Layout view, with columns, headers and frames in place, or one plain column in Draft view.
- **Formats** letters, paragraphs, tabs, borders, columns, margins, headers and footers.
- **Style sheets:** use Word's own `.STY` files, or make your own.
- **Inserts** footnotes, annotations, bookmarks, page numbers, pictures, whole files, an index and a table of contents.
- **Finds and replaces** text, and undoes as many steps as you like.
- **Checks your spelling** in American English and offers corrections. You can add words of your own.
- **Handles long documents:** a book of 165 pages is no trouble on an old 386 with 640 KB of memory.
- **Shows the printed pages** in Print Preview, with real letters and pictures where the screen can, and **saves them as a PDF file.**
- **Prints with the printer's own fonts** on a Tandy DMP-133, the first printer it knows. You can [add your own](docs/add-a-printer.md).
- **Prints on today's printers** on Linux and Windows, with fonts, shading and pictures.
- **Prints plain text,** which almost any older printer takes: to a parallel or serial port on DOS, to a printer of Linux or Windows, or to a file.

![The same newsletter in Print Preview, with its picture](docs/pictures/preview.png)

Still to come: the fonts of more older printers. Commands that aren't ready are grey in the menus.

## What you need

| System | Needs |
|---|---|
| MS-DOS | A 386 or newer with a VGA card and 640 KB of memory. A mouse is optional. `EP.EXE` works by itself; beside it, the folders `printers` and `fonts` add more fonts and the pictures in Print Preview, `words` is the word list for Spelling, and `ep.hlp` is the manual in the Help menu |
| Linux | A terminal of at least 80 columns by 25 rows. It works over SSH too. Print Preview shows real pages only in [some terminals](docs/manual.md#real-pages-in-a-linux-terminal), such as foot; others show them as text |
| Windows | 64-bit Windows 10 or 11. It has a window of its own, and Print Preview shows real pages |

### On old PCs

![The File menu on a VGA card, in color](docs/pictures/vga.png)

A PC with an 8088, 8086 or 286, or with a CGA, EGA, MDA or Hercules card, is too small for this version. For those there is
**[Electric-Platen-XT](https://github.com/ZeroBaud/electric-platen-xt)**, a version of its own.

On DOS it is tested in the DOSBox-X emulator, and it runs on one real PC so far, a 486DX2/66.
If you try it on another, please [tell us how it went](https://github.com/ZeroBaud/electric-platen/discussions).

**Keep a copy of documents that matter to you.** Saving also keeps the previous version, with the ending `.BAK`.

## Get it

Download it from the [releases page](https://github.com/ZeroBaud/electric-platen/releases/latest):

- **DOS:** the file that ends in `-dos.zip`. Unpack it into a folder such as `C:\EP` and type `EP`.
- **Linux:** unpack the file for your computer anywhere and type `./ep` in its folder.

  | Computer | The file that ends in |
  |---|---|
  | PC (Intel or AMD, 64-bit) | `-linux-x86_64.tar.gz` |
  | Raspberry Pi 3 or later with a 64-bit system, other 64-bit ARM | `-linux-aarch64.tar.gz` |
  | Raspberry Pi 2 or later with a 32-bit system | `-linux-armhf.tar.gz` |

  On a Raspberry Pi, `getconf LONG_BIT` says whether the system has 64 or 32 bits. For a Pi 1 or the first Zero, build it yourself.

- **Windows:** the file that ends in `-windows.zip`. Unpack the whole file into a folder of your own, such as Documents, and start `EP.EXE` there.
  Windows may warn that it doesn't know the publisher, as the program isn't signed: choose "More info", then "Run anyway".

There is nothing to install. The manual and the example documents are included.

## Build it yourself

On Linux you need a C compiler, `make` and ncurses:

```
make
build/bin/linux/ep demos/NEWSLET.DOC
```

For DOS you also need [Open Watcom](https://github.com/open-watcom/open-watcom-v2) 2.0 in `/opt/watcom`:

```
make dos                # makes build/bin/dos/EP.EXE
```

For Windows you need MinGW-w64 (on Debian and Ubuntu the package `gcc-mingw-w64-x86-64`) and Python 3:

```
make windows            # makes build/bin/windows/EP.EXE
make windows-package    # makes the zip file in build/packages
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

**Help > Manual**, or the [manual](docs/manual.md) here, has the rest, from a first letter to an index.

## Questions and bugs

Questions, ideas, or just to say how it runs on your PC: [Discussions](https://github.com/ZeroBaud/electric-platen/discussions).
Bugs: [Issues](https://github.com/ZeroBaud/electric-platen/issues).

## Credits

Written by ZeroBaud with the help of AI coding assistants: Claude (Anthropic)
and Codex (OpenAI).

The letters in Print Preview are small versions of the [Liberation Fonts](https://github.com/liberationfonts/liberation-fonts),
under the SIL Open Font License 1.1 ([fonts/LICENSE.txt](fonts/LICENSE.txt)).

The Windows program is built with [MinGW-w64](https://www.mingw-w64.org) and contains parts of its run-time library; `NOTICE` has its license.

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

## License

GNU General Public License version 3 or later ([COPYING](COPYING)), with one
added term: the "Original author: ZeroBaud" credit in the About box must be
kept ([NOTICE](NOTICE)).

Electric Platen is not made by or connected with Microsoft and contains no
Microsoft code. Some tests use Microsoft's Word 5.5 sample documents, which
are not included: see [tests/samples/word55/README.md](tests/samples/word55/README.md).

## Contributing

Bug reports and tests on real DOS PCs are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md).
[docs/design.md](docs/design.md) explains how the program works, and why. [AGENTS.md](AGENTS.md) has the rules for AI coding assistants.
