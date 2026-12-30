# Font descriptions

Fonts and letter widths only, so far. No printer output or selection codes.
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
Word's TTY driver has not been verified. It needs no hardware control codes.
No hardware descriptions are provided: mappings, widths and selection codes
require cited evidence before adding them. Font widths change printing and its
preview, not the editor's fixed-cell wrapping.

The program reads `.epf` files from `printers/` beside the program (`make`
copies them there), or `printers/` in the working
folder. Invalid descriptions produce a visible error when Printer Setup opens,
or, for letter widths, once they are needed.

`make dos` also makes an `.epw` file from each: the same in a form that a slow PC
reads quickly. Copy both. After you change an `.epf`, the program notices that the
`.epw` no longer fits and reads the text.
