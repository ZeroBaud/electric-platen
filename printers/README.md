# Font descriptions

Milestone 4 implements fonts only. No printer output or selection codes.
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
Unknown codes are explicitly labelled; closest-font substitution and physical
layout belong to the printing milestone.

TTY is a generic editor convention with one fixed-cell font; its mapping to
Word's TTY driver has not been verified. It needs no hardware control codes.
No hardware descriptions are provided: mappings, widths and selection codes
require cited evidence before adding them. Font metadata does not yet change
the editor's fixed-cell wrapping or pagination.

The program reads `.epf` files from `printers/` beside the executable (CMake
copies this directory at configure time), or `printers/` in the working
folder. Invalid descriptions produce a visible error when Printer Setup opens.
