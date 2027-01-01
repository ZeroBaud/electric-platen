# Printer descriptions

Fonts and letter widths, and for some printers the [codes](#codes) that print with them.
To make one for your own printer, follow the guide [Add your own printer](../docs/add-a-printer.md).
One `.epf` text file per printer, with `#` comments:

```
ep-printer-fonts 1
name "TTY"
font 0 "Fixed 10 cpi" 10 24
```

A font row is Word's printer-relative font code (0–63), quoted display name,
nominal pitch in characters per inch, and nominal size in half points (1–255).
Names use printable ASCII. Codes must be unique within a description.
The dialog lists these fonts and stores their codes in CHP, preserving codes
unknown to the current printer. Changing printers never rewrites a document.
Unknown codes are explicitly labelled.

Fonts whose letters have widths of their own have pitch 0 and these rows, all
after the font's own row. Widths are in thousandths of the font's size:

```
font 16 "Times" 0 24
shape 16 serif
use 16 for 17 31
every-letter 0 600
widths 16 bold 65 722 667 722
```

- `use`: this font also prints for the numbers from the first to the last,
  except those with a font of their own.
- `shape`: how the preview draws the font: `mono` (the default), `sans` or `serif`.
- `every-letter`: one width for all letters of a font.
- `widths`: font, style (`regular`, `bold`, `italic` or `bold-italic`), the
  Unicode number of the first letter, then the widths of it and those after it.

`pdf.epf` has the fonts every PDF reader has built in, with Adobe's published
widths. Its header says where each fact comes from and what is our own reading.

TTY is a generic editor convention with one fixed-cell font; its mapping to
Word's TTY driver has not been verified. It needs no hardware control codes. Font widths change printing and its
preview, not the editor's fixed-cell wrapping.

The program reads `.epf` files from `printers/` beside the program (`make`
copies them there), or `printers/` in the working
folder. Invalid descriptions produce a visible error when Printer Setup opens,
or, for letter widths, once they are needed.

`make dos` also makes an `.epw` file from each: the same in a form that a slow PC
reads quickly. Copy both. After you change an `.epf`, the program notices that the
`.epw` no longer fits and reads the text.

## Codes

A printer with these rows prints with its own fonts. Bytes are decimal numbers from 0 to 255, at most 16 in a row. Every code must cite its manual and page in a
comment, and say whether it was tested on paper. Never write one from memory.

```
letters 437 160 254
begin 27 21 27 72 0
finish 27 19
select 0 27 15 27 19
look bold 27 31 end 27 32
twice 2
place 0 60 27 16 high low
place-step 3 120
line-height 144 27 64 low
paper-start 720 0
line-width 11520
```

- `begin` and `finish`: at the start and the end of a job. `begin` and a `select` for every font are what a printer must have to print this way; all
  other rows can be missing, and what is missing gets a stand-in.
- `select`: chooses a font. It also ends whatever the font before it had left on.
- `letters`: the code page, and which of its bytes above 127 the printer prints. Without it only plain ASCII is sent.
- `look`: `bold`, `italic`, `underline`, `raised` or `lowered`: the bytes that begin it, `end`, and those that end it.
- `twice`: a font that has no bold of its own. Its bold letters are printed twice, the second time after a CR.
- `place`: moves the head to a place on the line. First the font that must be on for it and how many of its steps make an inch, then the bytes; `high` and
  `low` stand for the two bytes of the place. Without it spaces do it.
- `place-step`: another font that can stay on while `place` moves the head, and how many steps make an inch then. Without it the program must change to the
  font of `place` and back for each move, which is slow.
- `line-height`: sets how far the line feeds after it go. First its steps to an inch, then the bytes, with `low` for the height. Without it lines
  are only at sixths of an inch.
- `paper-start`: how far right of the paper's left edge and below its top the printer begins, in 1440ths of an inch.
- `line-width`: the longest line it prints, in 1440ths of an inch. What would go beyond is left out.
