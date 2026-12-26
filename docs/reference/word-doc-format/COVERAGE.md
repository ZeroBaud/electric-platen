# Word 5.5 files: what we know and what we do with it

What each part of a Word for DOS file means, how we know, and what Electric Platen does with it.
Where the sources come from, and the census of Microsoft's samples, is in the [README](README.md).

- [How we know](#how-we-know)
- [Where Word 5.5 differs from MS 1989](#where-word-55-differs-from-ms-1989)
- [Every part of the file](#every-part-of-the-file)
- [Opening and saving](#opening-and-saving)
- [Paragraphs](#paragraphs): alignment, spacing, tabs, borders, headers, position
- [Sections](#sections): margins, columns, page numbers
- [Notes, bookmarks, lists and pictures](#notes-bookmarks-lists-and-pictures)
- [Styles](#styles)
- [What was checked in Word 5.5 itself](#what-was-checked-in-word-55-itself)
- [Still open](#still-open)

## How we know

The main source is Microsoft, *Word 5.0 (PC) Binary File Format*, May 19, 1989, called **MS 1989** below. **Write** is chapter 8 of the Windows 3.1
Programmer's Reference, and **OFV** is Old File Viewer's page. Word 5.5's own files outrank all of them.

The files are Microsoft's eight binary samples (CHARTEST, LETTER, MEMO, NEWS, OCTOBER, REPORT, TYPOS, WINNERS;
[checksums](../../../tests/samples/word55/SHA256SUMS)) and others that the maintainer made in Word 5.5, most with one
feature each (such as BOOK, CLAUDE, DELETE, MARGIN, MIXED, NUM, SECT1 and SECT5; MARGIN's sha256 is
`e1bf27633d0d9a340d6df2d8d42bb80a5da0694b4cb53ead85a3ff6e89ae6bfc`). None of them are in the repository.

Terms: CHP, PAP and SEP are the properties of letters, paragraphs and sections. Their offsets below leave out the length byte that stands before
them in the file. A twip is 1/1440 inch. Numbers such as `3C` in code letters are hexadecimal.

## Where Word 5.5 differs from MS 1989

| What | MS 1989 | Word 5.5 writes |
|---|---|---|
| Magic word | 0x6031 | 0xBE31 |
| Version byte 0x74 | 3 other programs, 4 Word 5.0 | 7 |
| First page number of a section, "continue" | 0 | 0xFFFF; a chosen number is stored as is |
| Small capitals (chp.csm) | 2 | 3 |
| Last CP of the bookmark tables | cpMac | cpMac + 1 |
| Position "outside" | -83, as for "inside" | -84 |
| Length of a paragraph record with a position | | 102, but 108 bytes are written and read: see [Position](#position) |
| Last byte of the section properties | bits 0 and 1: header, footer may overlap text; rest reserved | bit 0 confirmed; bit 2: page number at bottom, not top; bits 3-4: its alignment, 3 left margin, 2 center, 1 right margin, 0 from left edge |
| Summary bytes 18, 19 (after the nine offsets) | the text starts there | century of the revision and the creation date: 0 = 19xx, 1 = 20xx (MIXED) |

## Every part of the file

| Part | Header | Proven by |
|---|---|---|
| Text | 0x0E | all |
| Character formatting | after the text | all |
| Paragraph formatting | 0x12 | all |
| Footnotes (fntb): references and texts | 0x14 | CLAUDE |
| Bookmarks and sequences | 0x16 to 0x78 | BOOK (three bookmarks); sequences: no sample |
| Section properties and table | 0x18 | NEWS, OCTOBER, WINNERS, SECT1, SECT5, MARGIN, NUM |
| Summary | 0x1C | all |
| Style sheet name, printer name | 0x1E, 0x62 | CLAUDE, OCTOBER, CHARTEST, LETTER |
| Document options (dop): revision marks, widow control, hidden text, outline, printer checksum, default tab width, style sheet checksum | 0x6C-0x73 | all; revision marks: CLAUDE, DELETE |
| Code page | 0x7E | all |
| Page table, running head table | 0x76, 0x7C | Word's own caches. MS 1989: others must not create them; drop them after an edit |
| Paragraph heights | paragraph pages | Word's own cache. Written as six zero bytes each, as Word does before it has worked them out |

- **Revision marks:** added text has chp.fNew (byte 3, 0x08). Deleted text stays in the file with strikethrough (0x02).
- **Files that aren't normal documents:** glossaries (dty 1), style sheets (2), printer files (3) and autosaved documents (byte 0x75 bit 1).

## Opening and saving

A save is written from the contents of the document, never copied from the opened file. Nothing is dropped without saying so.

**Refused, with the kind of file named:** glossaries, style sheets, printer files, Windows Write files, autosaves (their text is in
pieces), and files whose text is incomplete.

**Opened, but not saved as Word again:** files with a damaged table of sections, footnotes, bookmarks or formatting, a damaged summary, an unknown code page, or
unknown parts. The text can still be read, and saved as plain text.

**Left out or made anew on purpose:**

- The page table, the running head table and the paragraph heights, which are Word's caches.
- Counts and pointers, and the text length in the summary.
- The allocation counts of the section and footnote tables and the section descriptors' `fn`, which MS 1989 calls meaningless on disk.
- What stands between and behind the parts: fill bytes and leftovers.

**The version byte.** MS 1989 asks other programs to write version 3, so that Word ignores the paragraph heights they leave out. Word 5.5
then also ignores what is new in 5.5: it showed our centered number at the bottom as "from top 10.25 in, from left edge 7.25 in". With version 7 the same
file was read as meant. So we write 7, together with a table of heights that holds only zeros, as in Word's own new file.

## Paragraphs

A changed property leaves all other bytes and bits as they were. A record that is shorter than the changed property grows just far enough. An unchanged one
keeps its length.

| Property | Storage | Source and samples |
|---|---|---|
| Alignment | byte 1, low two bits | MS 1989; MEMO, REPORT |
| Keep together / with next | byte 1, masks 04 / 08 | MS 1989; NEWS and REPORT have 04, no sample has 08 |
| Side by side | byte 1, mask 10 | MS 1989, no sample. Kept, but neither shown nor changed |
| Header or footer lines up with the left margin | byte 1, mask 20 | Word 5.5's box and files |
| Right / left / first-line indent | words 4 / 6 / 8 | MS 1989; REPORT. The first-line word has a sign |
| Line spacing | word 10 | MS 1989: twips, FFB0 means Auto; MEMO and WINNERS have 00F0, NEWS and REPORT also FFB0 |
| Space before / after | words 12 / 14 | MS 1989; NEWS |
| Header and footer flags, border | bytes 16, 17 | below |
| Shading, position reference | bytes 18, 19 | below |
| Distance from text | word 20 | below |
| Tab stops | from byte 22 | below |
| Position | words 102, 104, 106 | below |

**A paragraph without a style** gets the identity `3C` and the character variant `1E`, 240 twips line spacing and zeros. Write's default for byte 0 is `3D`, which
has the bit for "styled" set, so it isn't used. Identity and variant that are there already are kept.

### Tab stops

The table at byte 22 has at most nineteen stops and a zero position behind them (MS 1989, `itbdMax=20`). Each has four bytes (Write pp. 112-113): the position as a word
without sign, a byte for the kind, and the alignment character. OFV gives the kinds left, center, right and decimal, and in bits 3-4 the leaders none, dots, hyphens and
underline. WINNERS has six or seven stops in a paragraph.

A moved stop keeps all four bytes. Two stops at one place, a twentieth stop and damaged tables are refused.

### Borders and shading

From MS 1989; NEWS has real borders, sides, styles and shading.

| Where | What |
|---|---|
| byte 16, bits 4-5 | none, box, or chosen sides |
| byte 16, bits 6-7 | single, bold, double, thick |
| byte 17, low four bits | left, right, above, below |
| byte 17, bits 4-6 | border color; bit 7 is kept |
| byte 18, low seven bits | shading, 0 to 100 percent |
| byte 19, bits 4-6 | shading color |

The colors are black, red, green, blue, violet, magenta, yellow and white. OFV takes number 6 for cyan, but MS 1989 outranks it. The samples don't prove
every color.

### Headers and footers

Byte 16's low bits (MS 1989): bottom 01, odd pages 02, even pages 04, first page 08. They don't come from a style, so they can be changed in a paragraph with a style too.

- The distances are in the section, words 18 and 20, both **from the top** of the page. A footer half an inch from the bottom of Letter paper is 15120.
- Byte 1, mask 20 lines the text up with the left margin, else with the edge of the paper. Word sets it for a new header: `3d 20 ... 06`, and with
  Edge of Paper `3d 00 ... 06`.
- Word puts a new header on odd and even pages, but not on the first. Ours starts on all of them.
- OCTOBER begins with a footer (flags 07).

### Position

From MS 1989, with the values Word 5.5 writes:

| Where | What |
|---|---|
| byte 19, bits 0-1 | vertical place counts from: 0 margins, 1 page |
| byte 19, bits 2-3 | horizontal place counts from: 0 column, 1 margins, 2 page |
| word 20 | distance from text |
| word 102 `dxaAbs` | left -80, center -81, right -82, inside -83, outside -84, or twips |
| word 104 `dyaAbs` | in line -70, top -71, center -72, bottom -73, or twips |
| word 106 `dxaWidth` | one column -90, two columns -91, between margins -92, picture width -93, or twips |

- **The length.** Word gives 102 as the length of such a record, but writes 108 bytes and reads them all back: the last three words stand after the
  stated end. Electric Platen up to 0.3.0 believed the length and lost the position. Such a file is recognized by other formatting that begins inside
  the six bytes.
- A change stores the whole record, as Word does. A record that ends before byte 102 has no position. Zero is a real measurement.
- A paragraph without a position shows Left, In line, 0.167 inch and One column in Word's box. Word fills in these values when it writes the whole record.
- No source gives a separate vertical distance, a height, or a side for the text to run on.
- NEWS has three: two paragraphs of its title, measured from the page, and its picture at the right and bottom margins.

How frames, headers and shading look on our screen is our own choice, not a fact about the file: see [the design](../../design.md#screen).

## Sections

A section's properties belong to the break at its end.

| Property | Storage | Source and samples |
|---|---|---|
| Start of the section | byte 1, bits 0-2 | MS 1989 |
| Page number style / line numbers restart | byte 1, bits 3-5 / 6-7 | MS 1989 |
| Page height / width | words 2 / 4 | MS 1989; NEWS, MARGIN |
| First page number | word 6 | SECT5; FFFF continues |
| Top margin / text height | words 8 / 10 | NEWS, MARGIN |
| Left margin / column width | words 12 / 14 | NEWS, MARGIN |
| Mirror margins / line numbers / notes at the end | byte 16, bits 4 / 5 / 7 | MS 1989, no sample |
| Number of columns | byte 17 | NEWS: 1, 4, 1 and 2 |
| Header / footer distance | words 18 / 20 | MS 1989 |
| Space between columns / gutter | words 22 / 24 | NEWS; no sample has a gutter |
| Page numbers on / distance from the top / from the left | byte 16, bit 6 / words 26 / 28 | Word 5.5's box and files |
| Line numbers, distance from text / interval | word 30 / byte 32 | MS 1989 |
| Page number at the bottom, its alignment | byte 33 | see the first table |

- The bottom margin is what is left of the page's height. The right margin is what is left of its width after the left margin, the gutter, all columns and the
  spaces between. Columns are equally wide; a few twips left over go to the right margin.
- In twips, NEWS (Letter) has margins of 1080 and column widths of 10080, 2250, 10080 and 4860 for its 1, 4, 1 and 2 columns, 360 apart. MARGIN (Letter) has 1440 at the top and bottom, 1800 left and
  right, and one column of 8640.
- No source names a line between columns, so none is offered.
- **Bytes left out at the end** have these values: 1 column, header 720, footer 15120, column space 720, gutter 0, page number 720 from the top and 10440 from the left, line numbers
  576 from the text, every line. Found by opening a short record in Word, changing it, and reading the 34 bytes it wrote. We write 30, as Word mostly does, or 34 when the last
  four differ.
- **Page numbers.** The distance is always from the top: half an inch from the bottom of an 11 inch page is 15120. With margin or center alignment the distance from the left holds
  0x28C8 (7.25 inches). After z we write aa, bb.
- **The last section** needs a form feed at its end, with an empty paragraph behind it. Without it Word 5.5 forgets the section's properties, although the
  table lists them. All samples with sections have it. Our reader keeps it beside the text, and the writer always puts it back.

## Notes, bookmarks, lists and pictures

- **Footnotes.** The number is a special character 5 in the text. The notes' text follows the body text.
- **Annotations** are footnotes whose number is special character 4, in the text and at the start of the note. Word counts both kinds together. The mark follows the number in both
  places as ordinary letters, at most 20. Date and time are plain text in the note, after a comma. Word shows the year 2026 as 126; we write 2026. Word gives number and mark the style byte 0x35;
  we raise them instead. Deleting the number deletes the note but leaves the mark in the text, in Word and here.
- **Bookmarks** may mark a single spot, with start and end equal (MACRO.GLY on Word's disks).
  - Text inserted at a bookmark's end or start goes before it, so both ends move behind the new text (CLAUDE4, CLAUDE5).
  - An empty bookmark goes only if text is deleted on both sides of it (DEL2); one at the edge stays (DEL1).
  - One whose end lies before its start goes only if both ends and the text between are deleted.

### Index and contents

Read off lists that Word 5.5 made from two test texts.

- A mark is hidden `.i.` or `.c.`, then the words, shown or hidden, up to a `;`, shown or hidden, or the end of the paragraph. Without hidden formatting it is ordinary text.
- `:` divides an index entry into levels. Before a heading, each `:` puts it one level deeper.
- Quotation marks around the words of a level keep `:` and `;` in them, and are left out of the list.
- Index entries are sorted without regard to capitals and accents, other signs first. Each page is named once, as in `1, 2, 3`. A level that is only passed through has a line without a
  page.
- The list stands between hidden paragraphs `.Begin Index.` and `.End Index.`, or `.Begin Table C.` and `.End Table C.`, in a new section at the end, which goes on on the same page.
- Paragraphs: left indent 576 plus 288 a level for the index, 1152 plus 576 for the contents, with the first line hanging back by 576 or 1152, and a right tab at the width of the text.

### Picture links

Word's Picture box wrote `.G.C:\TYPEWRTR.SCR;6";4.188";Capture`. Only `.G.` is hidden, inches have up to three decimals, and the paragraph is centered. Offered one file of each sort, the
box named the kinds `Capture`, `PCX`, `TIFF`, `Lotus PIC` and `Postscript` by itself. For a plotter file it let the user choose between `HPGL`, `Postscript` and `print file`.

## Styles

Seen in documents and sheets made in Word 5.5. They aren't in the repository; [STYLE-SAMPLES.sha256](STYLE-SAMPLES.sha256) has their checksums.

**In a document**

- A reference is one odd byte: the style's number times two, plus one.
- Letters without a record take the letters of their paragraph's style. Paragraphs without a record take Normal (30).
- A paragraph with properties of its own has the bit for "styled" clear, but keeps the style's number. Its letters without a record still come from the style.
- A heading's level is in byte 3 of its reference. It is kept, also when the paragraph is changed.
- A section can refer to a style by its fStyled and stc fields (MS 1989). Word 5.5 shows text in the columns of a section style that we applied this way.

**In a sheet**

- Style sheets are described only by their look: text records of 32 bytes (style code, two-letter key, name, line feed), with the formatting stored as in documents.
- **Word hangs on FFFF** as the format of a style, although documents use it for "default". An empty style is written as a record of one zero byte.
- Word keeps the old sheet as `.BAK`; so do we.
- **Keys that begin alike.** A sheet with the key `N` for Normal and `NO`, `NB` or `NZ` for another style made Word show a third style with wrong indents. It happened with 13 styles, not with 6 or
  fewer. With `NN` instead of `N`, or `XQ` or `BX` instead of `NO`, the same sheet was right. We refuse such keys.

**Our own choices, not seen in Word**

- A letter style in a paragraph that has a style is used whole, without mixing the two.
- An unknown style shows as plain text and keeps its reference. Such a paragraph can't be changed directly until the sheet is there.
- Letter records of more than one byte with the bit for "styled" are read as before, because they also mark fields.
- A recorded style holds all properties, not only those that differ.

## What was checked in Word 5.5 itself

Files saved by Electric Platen and opened in Word 5.5, December 2026:

| What | Result |
|---|---|
| NEWS, OCTOBER, CLAUDE, unchanged and after an edit; CLAUDE2 unchanged | Right |
| A header and a footer | The same choices, saved again without differences |
| A section with a page number, and the last section with its form feed | Came back equal |
| Positions, inside and outside, measured and by name | The values above come from Word's own files |
| A document and sheet made with Attach, Apply, Record and Define Styles | All seven styles right; the document was saved again without differences. In the sheet, Word left out the bytes after a style's last tab stop, which hold only standard values |
| Every setting of letters and paragraphs, once each | Kept: list in the [README](README.md#the-last-paragraphs-layout-checked-in-word-55-2026-12-25) |

**Not checked in Word:** changed tab stops and borders, margins with a gutter or mirror margins, line numbers and placement of notes, styles with a position or a header, documents whose last
paragraph belongs to a footnote, and anything on paper.

## Still open

- CLAUDE has a bookmark whose end lies before its start. Unexplained; the three in BOOK are normal.
- Sequences are described in MS 1989, but no sample has one.
- Byte 0x75 bit 0 is set in all files but CHARTEST. MS 1989: "was this a formatted file before autosave?"
- Which number Word prints when a section that starts its numbers again begins in the middle of a page. We go on counting there. Also whether Word writes aa after z.
- What Word does with a `:` in a heading without quotation marks (we keep it as text), and with index marks inside a heading.
- How Word prints a paragraph whose vertical place is In line but whose horizontal place or width is set. On our screen it stays in the text.
- Whether Word knows more kinds of pictures.
- Whether Word 5.5 added anything else that no sample shows.
