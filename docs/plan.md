# Electric Platen plan

Drafted 2026-12-20. Nothing here is decided until the maintainer (ZeroBaud) agrees; open questions are at the end. Machine-specific notes live in `local/`, which is not published.

## Goal

A word processor that feels like Word for DOS 5.5 and prints properly on whatever printer it's given, the way 1980s word processors had to: daisywheels, 9- and 24-pin dot-matrix printers, lasers and, today, any printer Linux supports. What you mark bold prints bold (or the best that printer can do), page breaks fall where the paper's perforations are, and a letter comes out ready to tear off. A Tandy DMP-133 is the first printer it's tested on.

Not goals: newer Word formats (Windows .doc, .docx), pictures, a mouse-driven interface, Windows or Mac.

## Runs on Linux, Windows and MS-DOS (ZeroBaud, 2026-12-21)

Goal: the same program runs on Linux, Windows and real MS-DOS. What that means:

- **Core stays plain C++**: document, layout, files and printing code use only the standard library. No Linux calls in `src/core`.
- **Screen through curses only**, which exists on all three: ncurses on Linux, PDCurses on Windows (console) and DOS. ncurses-only calls (`set_escdelay` and so on) go behind a small screen layer. On DOS the screen is code page 437, not Unicode, so everything drawn must exist in code page 437; the symbols for tabs and breaks were picked from it.
- **Printing**: on DOS straight to the printer port (`PRN`/`LPT1`); on Windows through the print spooler; on Linux through CUPS.
- **To check before relying on it**: whether the DOS compiler's library has `std::filesystem` (the code uses it for file names and the Open list).
- **Open question:** which DOS PCs? (a) **386 or newer** with DJGPP, a GCC that builds 32-bit DOS programs; the current C++20 code carries over. (b) **8088/286 PCs** such as a Tandy 1000 too: needs a 16-bit compiler (Open Watcom), which only supports old C++, 640 KB memory, and a much bigger rewrite.

## Look and feel: Word 5.5 (corrected 2026-12-21)

The first plan described a command menu at the bottom opened with Esc. That was Word 5.0 and earlier. A screenshot of real Word 5.5 shows the look to follow:

```
 File  Edit  View  Insert  Format  Utilities  Help          <- menu bar
 Style:[Normal]   Font:[Pica 10 cpi]          Bld Ital Ul   <- ribbon
+------------------------- LETTER.DOC ----------------------+
| Dear neighbor,                                             ^|
|                                                           #|  blue document
| Thank you for ...                                         .|  window, scroll
|                                                           v|  bars right and
+<#.........................................................>+  bottom
 Pg1 Co1                  <F1=Help>          Electric Platen  <- status bar
 Opens an existing document                                     <- help line
```

- **Menu bar** across the top with pull-down menus. Alt plus a letter opens a menu (Alt-F for File). Esc alone or F10 selects the bar, which is easier on a phone keyboard. Arrows move between menus and items, Enter chooses, Esc closes.
- **Ribbon line:** style, font and point size, and Bold, Italic and Underline lit when on (live from milestone 4).
- **Document window:** blue, with a border, the file name in the title bar, and scroll bars on the right and bottom.
- **Status bar:** page and column, `<F1=Help>`, the program name. **Help line** under it: one line describing the highlighted menu item.
- **Dialog boxes** in the middle of the screen for Open, Save As, Exit and About, with OK and Cancel. Open shows a list of files and folders.
- Colours by the terminal's 8 basic colours. Borders use the terminal's line-drawing characters.
- The look is copied; Microsoft's name, copyright text and help text are not. The title, About box and help say Electric Platen.
- Menu items for later milestones are shown greyed out, so the menus have their final shape.

## Printing: printer descriptions, not printer code (ZeroBaud, 2026-12-20)

Think of it as 1985 and this is the word processor: it has to print on whatever printer the user owns. The Tandy DMP-133 it is first tested on is one printer among many, not the design centre. Word for DOS did this with printer description files (`.PRD`): data, not program code, so a new printer meant a new file, not a new release.

Electric Platen works the same way. The print engine is generic. Each printer is a **printer description file**: plain readable text, our own format, one file per printer or per family. Adding a printer means writing a file from its manual, with no programming and no rebuild.

### What a printer description holds

- **Identity:** name, maker, emulation, where the codes came from (manual, page) and how sure we are: documented, emulated or tested on paper.
- **Setup and teardown:** bytes at job start (select mode, reset, line spacing) and job end (form feed).
- **Fonts:** each with a name, pitch (characters per inch) or a **width table** for proportional fonts, height, and the codes to select it.
- **Attributes:** bold, underline, italic, double-width, double-height, superscript, subscript, strike-through. Each has on and off codes, or a note that it's missing.
- **Combinations that don't work,** for example bold with condensed on some printers.
- **Character translation:** how characters outside plain ASCII print. Use the printer's code page byte, use a substitute (`£` → `GBP`), or build it from two characters with a backspace.
- **Movement:** line spacing in fine steps, small horizontal moves if the printer has them (for justification), backspace, form feed and form length.
- **Paper:** form length, printable width, top and bottom margins, continuous or single sheets.

### What the engine does with it

- **Lays out pages** with the selected font's real widths: proportional text, justification through microspacing when the printer can, or extra spaces when it can't.
- **Falls back** when a printer lacks something, as period software did:
  - bold becomes overstrike (print the character, backspace, print it again);
  - underline becomes backspace and `_`;
  - italic becomes underline;
  - a missing character becomes its substitute.
- **Shows what will happen:** print preview lays the page out from the same description, fallbacks included (text only, see below).

### Word 5.5's own printer files (found 2026-12-20)

Microsoft's free Word 5.5 download contains about 300 compressed files. They include 198 printer files (`.PRD`, some printers have several): `TTY`, `TTYBS` (backspace), `TTYFF`, `TTYWHEEL`, `EPSONFX`, `EPSONEX`, the IBM printers, HP LaserJets, PostScript, daisywheels and the Tandy DMP series (`DMP130`, which covers the DMP-133, plus `DMP200`, `DMP430` and others). The `DMP130` file names its fonts Pica, Elite and NLQ, each also in a double-width form, and graphics at 60 and 120 dpi. It also contains `MAKEPRD`, Microsoft's tool for building them.

No public description of the `.PRD` byte layout has been found. These files are reference only: a guide to which printers and fonts Word supported, and a check against our own descriptions. Their codes are not copied without checking against the printer's manual. An importer stays a research item.

### Printers to cover (families, as Word did)

Each needs its manual as the source before codes are written down. The family list is planning, not codes from memory.

| Family | Examples | Why |
| --- | --- | --- |
| Plain teletype (TTY) | Any printer, any text queue | Always works, no styles |
| TTY with backspace | Daisywheels, most dot-matrix printers | Bold and underline by overstriking |
| Epson FX (9-pin) | Epson FX/RX/MX, Oki ML320/321 in FX mode, Star, Panasonic | The most common dot-matrix standard |
| Epson LQ (24-pin) | Epson LQ series, many 24-pin printers | Better NLQ, more fonts |
| IBM Graphics / Proprinter | IBM printers, many clones and emulation modes | The other big standard |
| Tandy DP | Tandy DMP series | First test printer; codes proven on paper |
| Okidata Microline standard | Oki printers in native mode | Oki's own codes |
| Daisywheel (Diablo 630) | Diablo, Qume, NEC Spinwriter and compatibles | Letter quality, proportional wheels, microspacing |
| HP PCL | LaserJet and compatibles | Lasers, real fonts |
| PostScript | PostScript lasers | Lasers, scalable fonts |
| Linux (CUPS) | Any modern printer | The page is drawn as a PDF and Linux's own driver prints it |

First to write, because they can be checked on real paper here: TTY, TTY with backspace, Tandy DP (DMP-133) and Epson FX (the Oki once it passes its tests). The rest are written from manuals and marked "documented, not tested" until someone prints with them.

### Print preview: text, not graphics (ZeroBaud, 2026-12-20)

Print preview runs in the terminal, in text. No graphics and no PDF. It shows each page as the printer will lay it out:
- the page edges, margins and the perforation;
- every line where it will fall, with bold, underline and italic shown as terminal bold, underline and italic or reverse;
- fallbacks made visible, e.g. a character the printer lacks shown as its substitute;
- a line per page in the status line: page number, font, lines used.

PgUp and PgDn move through pages. A wide or condensed line that doesn't fit the screen scrolls sideways.

## Fonts (ZeroBaud, 2026-12-20)

The Format Character menu lists the fonts in the selected printer's description, as Word for DOS did: Courier 10, Pica, Elite, Prestige Elite 12, Letter Gothic, condensed, proportional NLQ, and so on, whatever that printer has.

- The screen shows every font in the same terminal cells. The status line shows the font name. Line wrap and page breaks use the font's real widths.
- If a document names a font the printer doesn't have (a file from another machine), the engine picks the closest by pitch and style and says so in the status line. Print preview shows the result.
- Fonts are stored in the document by name and size, the way Word did. Changing printers re-lays the document without changing it.

## Sharing a printer with other programs

Every job ends with a form feed, so the paper is left at the top of a form. A program that shares the printer (a print server, a logger) can recognise Electric Platen jobs by their title, `Electric Platen`, and skip its own form feed after them.

## File format: Word for DOS (ZeroBaud, 2026-12-20)

Documents are saved and opened as **Word for DOS `.DOC` files**, so they also open in real Word 5.x and old DOS files open here.

- Sources (2026-12-21, in `docs/reference/word-doc-format` with checksums): Microsoft's Write chapter in the Windows 3.1 Programmer's Reference (Word for DOS shares its layout), Old File Viewer's Word for DOS page, and libwps for control characters. The transcription of Microsoft's 1989 "Word 5.0 Binary File Format" document is no longer online. Where the sources and Word's own files disagree is recorded in that folder's README.
- Word 5.5 has its own entry in the UK National Archives' PRONOM format registry, separate from 5.0. Differences from 5.0 are to be checked.
- The format stores text plus character formatting (font, size, bold and so on) and paragraph formatting in tables after the text. Electric Platen maps those to the selected printer's fonts and styles.
- Testing: Microsoft's free Word 5.5 download (downloaded 2026-12-20, not run in DOSBox) includes 13 sample documents made by Word itself, such as `LETTER`, `MEMO`, `NEWS`, `REPORT`, `OCTOBER` and `PRINTERS`, plus style sheets (`.STY`). They are the first test files: Electric Platen must open them and save files with the same structure. Whether Word itself can open Electric Platen's files can only be checked by running Word, which isn't planned.
- Anything Electric Platen can't represent (style sheets, footnotes, windows) is kept as it was in the file where possible, not dropped.
- Import and export plain text too.

## Structure

C++20, ncurses, CMake (ZeroBaud, 2026-12-21: chosen over C# and Python). Must also build for Windows and MS-DOS (see above).

```
electric-platen/
  src/core/       no terminal code, tested on its own
    utf8          text as code points; stray bytes read as Latin-1
    document      paragraphs; insert, split, join
    layout        word wrap, page breaks (PageSetup)
    editor        cursor, movement, editing commands, files
    textio        plain text import and export, file reading and safe saving
    codepage      DOS code pages 437 and 850
    worddoc       Word for DOS .DOC read and write
  src/ui/         ncurses: text area, page-break lines, Esc menu, status line
  tests/          core tests (small built-in runner, no test library needed)
  tests/samples/  Word 5.5's sample documents, with where they came from
  printers/       printer description files (milestone 4)
```

Still to come: Word for DOS .DOC read and write (milestone 2), styles and fonts (3), the print engine (4).

## Milestones

1. **Editor core:** type, move, delete, word wrap, page-break lines. Plain text import and export. **Built 2026-12-21:** 21 core tests pass; checked in a real terminal at 80 and 40 columns. Page set-up is fixed for now (65 columns, 54 lines a page: 1-inch margins on an 11-inch form).
2. **Word 5.5 look (added 2026-12-21):** menu bar and pull-down menus, ribbon, blue document window with title and scroll bars, status and help lines, dialog boxes (Open with a file list, Save As, Exit, About). **Built 2026-12-21:** checked in a real terminal at 80 and 44 columns (menus, Alt and F10, Open, Save As, save on Exit, colours). Below about 50 columns Help falls off the menu bar but Alt+H still reaches it.
3. **Word for DOS files:** read and write .DOC (text and character formatting first). Word's own sample files as the test set. **Built 2026-12-21:** opens all 8 Word samples and the 5 plain-text ones; text, character and paragraph formatting are kept through editing and saving (saved text matches Word's byte for byte); DOS code pages 437 and 850; Save As has a Word document / Plain text choice that follows the name (.DOC is Word, anything else plain text) and can be overridden (ZeroBaud, 2026-12-21); 15 new tests, also run under memory checkers with 1,000+ damaged files. Not yet: page setup, summary info, footnotes and bookmarks (dropped on save, with a message), drawing bold, indents and so on (milestone 4).
4. **Styles and fonts:** bold, underline, italic, double-width; the selected printer's font list in Format Character; the ribbon shows them.
5. **Printing engine:** the description format, fallbacks, text print preview, and the first descriptions: TTY, TTY with backspace, Tandy DP. Jobs end with a form feed and carry the title `Electric Platen`. The first real print is the maintainer's to run.
6. **More printers:** Epson FX (tested on the Oki), Linux/CUPS for modern printers, then the other families from their manuals.
7. **Markdown (added 2026-12-21, ZeroBaud):** `.md` files open and save as plain text, unchanged, with syntax highlighting on screen (headings, bold and italic markers, code, links, lists) in colours that also work on DOS. Printing a Markdown file prints the formatting, not the symbols: headings bold or double-width, emphasis as the printer's bold and italic, code in a fixed-pitch font, all through the printer descriptions and their fallbacks.
8. **Save as PDF (added 2026-12-21, ZeroBaud):** PDF as one more printer: the same engine lays out the pages and writes them to a PDF file instead of a printer. Plain C++ with the standard PDF fonts (Courier, Helvetica, Times), so it works on DOS and Windows too, for Word documents and Markdown alike. Also the route to modern printers through CUPS.
9. **Comfort:** undo, search and replace, copy and paste of blocks, word count, spell check.
10. **Later:** headers, footers and page numbers, on-screen page view, paragraph formatting from .DOC files (indents, centring).

Each milestone ends with tests passing and the maintainer trying it.

## Open questions

1. **Name.** Settled 2026-12-21 (ZeroBaud): **Electric Platen**, command `ep` (`EP.EXE` on DOS). Was the working name "dotwriter". A nod to Electric Pencil (1976), the first home-computer word processor; the platen is the typewriter roller. Web and GitHub searched for clashes: none found (not a trademark search).
2. **Keys.** Word 5.5's menus plus Ctrl keys for styles? Some keys are hard over SSH from a phone or tablet (Alt, F-keys), so every command is also reachable from the menu bar with Esc.
3. **Word 5.5 features you remember** and want: style sheets, the ruler, windows, glossary, footnotes?
4. **New-document default:** a 10-pitch (Pica or Courier) font with 1-inch margins, mapped to each printer's nearest font? Word for DOS's own defaults still need checking.
5. **Hosting:** open source on GitHub (ZeroBaud), GPL-3.0-or-later with an About-box attribution term (see NOTICE).
