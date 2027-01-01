# Add your own printer

Electric Platen can print with the fonts of your printer once it knows the printer's codes. They are in a text file, one for each printer. You can
write such a file without programming. This guide goes through it with the [Tandy DMP-133](../printers/dmp133.epf) as the example.

It works for printers that take codes and draw the letters themselves: dot-matrix printers and daisywheels, and many lasers and
inkjets of the time. It doesn't work for printers that only understand their Windows driver.

**You need:**

- the printer, and its manual with the list of control codes
- a text editor, such as Notepad, and a ruler
- for the test page: Python 3, on Windows or Linux, and the [source code](https://github.com/ZeroBaud/electric-platen) of Electric Platen

## 1. Make a copy

Copy `printers/dmp133.epf` to a new file in the same folder, such as `printers/fx80.epf`. Use at most eight letters and digits, so
that DOS can read it. Then change the `name` line. That name appears in File > Printer Setup.

```
name "Epson FX-80"
```

Remove all rows below it. You add your own ones in the next steps. A `#` begins a remark.

## 2. Write down the fonts

Give each font of the printer a number, starting with 0, and a row:

```
font 0 "Pica" 10 24
font 1 "Elite" 12 20
```

After the name come the letters per inch and the size in half points: 24 is 12 points. Dot-matrix letters of all widths are often
equally high, so the size is only a label.

Use only fonts whose letters all have the same width. Leave proportional ones out, unless your manual has a table of their widths.

## 3. Find the codes in the manual

Manuals write the same code in several ways. In the file, every byte is a decimal number:

| In the manual | In the file |
|---|---|
| `ESC 4` | `27 52`, because the *character* 4 has the number 52 |
| `ESC E` | `27 69` |
| `CHR$(27);CHR$(15)` | `27 15` |
| `1B 45` (hexadecimal) | `27 69` |
| `SI` | `15` |

The first line is where most mistakes happen: check whether the manual means the character 4 or the number 4. Many manuals show both.

Look for these, and add a row for each one you find. [Printer descriptions](../printers/README.md#codes) explains every row.

| Look for | Row | Needed? |
|---|---|---|
| Reset, and what puts the printer into a known state | `begin` | Yes |
| Choosing each font | `select` | Yes, for every font |
| Putting everything back at the end | `finish` | |
| Bold, italic, underline, superscript, subscript: on and off | `look` | |
| Moving the head to a place on the line ("absolute dot position") | `place`: put `high` and `low` in the order that the manual says | |
| Line spacing in small steps | `line-height` | |
| The letters above 127 | `letters` | |
| How long a line can be | `line-width` | |

- **Leave out what you can't find.** The program manages without it: it moves the head with spaces, for example.
- **Never guess a code,** and don't take one from another printer because it looks similar.
- **Write down where it is from:** the manual's name at the top, and the page beside each code.
- **Let `begin` start with 13.** It brings the head to the left edge if the job before was cut off within a line.
- **End what a font switches on.** If one font is double width, the `select` rows of the others must switch it off.
- **CR must only move the head back, and LF must feed one line.** If text comes out with empty lines between, the printer adds
  a line feed to each CR. There is usually a switch or a code for that. Also switch off the automatic skip at the fold.

A small file that works looks like this. The numbers are only an example, not those of a real printer:

```
# Example printer. Codes: "Owner's Manual", 1985; the page follows each code. Not tested on paper.
ep-printer-fonts 1
name "Example"
font 0 "Pica" 10 24
font 1 "Elite" 12 20
begin 13 27 1             # p. 10
finish 27 1               # p. 10
select 0 27 2             # p. 21
select 1 27 3             # p. 21
look bold 27 4 end 27 5   # p. 24
```

## 4. Print the test page

This makes a file with the test from your description, two to four sheets. It prints nothing by itself:

```
python3 tools/printer_test_page.py printers/fx80.epf test.prn
```

On Windows the command is usually `py` instead of `python3`. If a row of your file is wrong, it says which line.

Set the paper so that the fold, or the top edge of the sheet, is at the print head, and switch the printer on. Then send the file
**unchanged:**

- **DOS:** `COPY /B TEST.PRN LPT1`
- **Linux:** `lp -d PRINTER -o raw test.prn`, with your printer's name from `lpstat -p`
- **Windows,** for a printer that is shared: `copy /b test.prn \\COMPUTER\PRINTER`

Stay beside the printer. If it prints nonsense or feeds paper without end, switch it off. A wrong code can't be mended by sending
the file again: find the row first. To find it, remove rows until the page comes out right, then put them back one by one.

## 5. Measure, and correct the file

| On the page | What to do |
|---|---|
| **Line 1** begins some way from the edges of the paper | Measure to the left and the top edge. Put both into `paper-start`, in 1440ths of an inch: half an inch is 720 |
| **A. Widths:** the marks aren't 1 inch apart | Correct the letters per inch in the `font` row. A printer's "17" is often 17.14; write 17 |
| **B. Looks:** a font ignores bold | Add `twice` with the number of the font. The next test then has a line that is printed twice: see whether it looks bold |
| **B. Looks:** the last word isn't plain | The bytes behind `end` are wrong for one of the looks |
| **C. Moving the head:** a font has several rows, each with another step | Find the row whose numbers are under those of the ruler. Add its step as `place-step`. If no row fits, leave it out |
| **D. Line height:** the lines aren't as far apart as they say | Correct the first number of `line-height`: the steps to an inch |
| **E. Letters:** some are missing or wrong | Correct the first and last number of `letters`, or the code page |
| **The last sheet** begins higher or lower than the first | The length of the paper is wrong: look for the code "page length" and add it to `begin` |

Make the test again after each change, until it comes out right.

## 6. Try it in Electric Platen

1. Copy your `.epf` file into the folder `printers` beside the program.
2. Choose File > Printer Setup and your printer. If the file has a mistake, the program says so here.
3. Open `CHARACTR.DOC` from the folder `demos`: it has most looks on one page. Print it.
4. Then print `NEWSLET.DOC`. Its columns show whether the head goes to the right places.

On Windows and Linux, print to a file and send that as in step 4 above.

## 7. Share it

Others with the same printer will be glad. Send a pull request, or attach the file to an
[issue](https://github.com/ZeroBaud/electric-platen/issues) if you don't use Git. Please say:

- the exact name of the printer, and how its switches were set
- the manual: its name, year, and where you found it. A link is best. Please don't attach the manual itself
- which parts came out right on paper, and which ones you haven't tried. "Not tested" is fine, as long as the file says so
- a photo of the test page, if you can

By sending it you agree that it is published under the [license](../NOTICE) of Electric Platen.
