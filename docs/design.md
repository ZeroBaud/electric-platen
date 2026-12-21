# Electric Platen design

How Electric Platen works, the choices behind it, and what is planned.
For building and using it, see the [README](../README.md).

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

Not aims: later Word formats (Word for Windows `.doc`, `.docx`), pictures,
a mouse-driven graphical interface.

## Platforms

- `src/core` (documents, layout, files, and later printing) uses only
  standard C++20: no operating-system calls, no extra libraries.
- The screen uses curses: ncurses on Linux, PDCurses on Windows and DOS.
  Calls that only ncurses has stay inside the screen code.
- Everything drawn on screen exists in DOS code page 437, so the DOS screen
  can show it.
- Printing will go to the printer port on DOS, the print spooler on Windows
  and CUPS on Linux.
- Which DOS PCs is still open (see Open questions). A 386 or newer, built
  with DJGPP (GCC for 32-bit DOS), keeps the current code; 8088 and 286 PCs
  would need a 16-bit compiler and a much bigger rewrite. Either way, it must
  be confirmed that the DOS compiler's library has everything the code uses
  (`std::filesystem` in particular).

## Screen

Modelled on Word for DOS 5.5:

```
 File  Edit  View  Insert  Format  Utilities  Help          menu bar
 Style:[Normal]   Font:[Pica 10 cpi]          Bld Ital Ul   ribbon
┌──────────────────────── LETTER.DOC ───────────────────────┐
│Dear neighbor,                                             ↑  document
│                                                           ▒  window with
│Thank you for ...                                          ▒  scroll bars
└←▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒→┘
 Pg1 Li1 Co1             <F1=Help>              Electric Platen  status line
 Opens an existing document                                    help line
```

- Pull-down menus: Alt plus a letter opens one; Esc or F10 selects the
  menu bar (easier where Alt and function keys are awkward, such as a phone
  keyboard over SSH). Commands not built yet are shown greyed out, so the
  menus already have their final shape.
- Dialog boxes for Open (with a file list), Save As, Exit and About.
- Page breaks are drawn as a rule with the page number.
- Only the style is copied: no Microsoft names, text or artwork.

## Documents and files

The document is a list of paragraphs. Every character and paragraph also
carries its formatting exactly as Word for DOS stores it, so formatting read
from a file survives editing and saving even before it can be shown or
changed.

**Word for DOS (`.DOC`).** Word 1.0 to 5.5 share one layout with Microsoft
Write: a header, the text, then 128-byte pages of character and paragraph
formatting. The sources, and every place where they disagree with real Word
5.5 files, are in [reference/word-doc-format](reference/word-doc-format/README.md).
Currently kept: text, character formatting, paragraph formatting, the header's
style-sheet name, printer name and code page. Not kept yet: page setup,
summary information, footnotes and bookmarks. They contain text positions
that must be rebuilt after editing; the user is warned when a file has them.

**Plain text.** Read as UTF-8, or as DOS code page 437 when not valid UTF-8.
Written as UTF-8.

**Choosing the format.** Opening goes by the file's contents. Save keeps the
document's format. Save As suggests Word for names ending `.DOC` and plain
text otherwise, and the user can change it.

**Testing.** The tests use the 13 sample documents from Microsoft's free Word
5.5 download, which are not included in this repository
([how to get them](../tests/samples/word55/README.md)). Saving an unchanged
sample reproduces Word's text byte for byte and reads back with identical
formatting. Whether Word itself opens Electric Platen's files has not been
tested.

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
- **Print preview** is text, in the terminal: page edges, margins and
  perforations, every line where it will fall, attributes shown with terminal
  attributes, fallbacks visible. PgUp and PgDn move through pages.
- **Save as PDF** treats PDF as one more printer: the same pages written to a
  PDF file with the standard PDF fonts. Plain C++, so it works everywhere.
  It is also the way to reach modern printers.
- Every job ends with a form feed and is titled `Electric Platen`, so other
  programs sharing a printer can recognise its jobs.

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
  the font. Wrapping and page breaks use the font's real widths.
- A font the printer doesn't have is replaced by the closest one, with a
  note; print preview shows the result.
- Open question: Word for DOS stores a printer-relative font number, not a
  font name. The likely answer: each printer description numbers its fonts as
  Word did, documents keep Word's numbers, and the screen shows the name.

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
src/ui/       curses screen: menus, dialogs, document window
tests/        tests (a small built-in runner; no test library needed)
printers/     printer descriptions (to come)
```

## Roadmap

Done:

1. Editor core: typing, movement, word wrap, page breaks, plain text.
2. Word 5.5-style screen: menus, dialogs, document window, status line.
3. Word for DOS files, with formatting kept.

Next:

4. Styles and fonts: selection; bold, italic, underline and the rest, shown
   on screen; a Format Character dialog; fonts from the printer description.
5. Printing engine: the description format, fallbacks, print preview, and
   the first descriptions.
6. More printers, starting with Epson FX.
7. Markdown.
8. Save as PDF.
9. Comfort: undo, search and replace, copy and paste, word count, spelling.
10. Later: headers, footers and page numbers; paragraph formatting on screen
    (indents, centring); page setup and summary information in Word files;
    Windows and DOS builds.

## Open questions

- Which DOS PCs to support: 386 and newer only, or 8088 and 286 PCs too.
- Shortcut keys for character formatting, given that some keys don't reach
  programs over SSH or on phone keyboards.
- Which Word 5.5 features beyond the basics are worth having: style sheets,
  the ruler, multiple windows, glossary, footnotes.
- The default for a new document: a 10-pitch font with 1-inch margins,
  mapped to each printer's nearest font.
