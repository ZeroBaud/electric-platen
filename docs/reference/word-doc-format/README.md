# Word for DOS file format: sources

Fetched 2026-12-21. The documents themselves belong to others and are not in
this repository; get them from the addresses below and check them against
SHA256SUMS here.

| File | What | Where |
|---|---|---|
| `Windows_3.1_Programmers_Reference_Volume_4_Resources_1992.pdf` | Microsoft, *Windows 3.1 Programmer's Reference* vol. 4, 1992. Chapter 8 "Write File Format", pages 107-115 (PDF pages are scans): header, 128-byte pages, character and paragraph format pages (FODs, FPROPs, CHP, PAP), sections. Word for DOS shares this layout. | https://bitsavers.trailing-edge.com/pdf/microsoft/windows_3.1/Windows_3.1_Programmers_Reference_Volume_4_Resources_1992.pdf |
| `ofv-word-dos-format.html` | Old File Viewer, "Microsoft Word for DOS file format": the Word-only header fields (style sheet, printer, version, code page), CHP and PAP bytes. Secondary source; says which parts it checked against real files. | https://old-file-viewer.bobpritchett.com/docs/microsoft-word-dos-format |
| `ofv-word-for-dos.html` | Old File Viewer, Word for DOS overview page. | https://old-file-viewer.bobpritchett.com/docs/word-for-dos-documents |
| `write-chapter8.extracted.txt` | Chapter 8 text extracted from the PDF with pdftotext, for searching (OCR slips such as "fonnat"). Make your own: `pdftotext -layout`, lines 3988-4380. | from the PDF above |

Also consulted, not kept here: libwps `src/lib/DosWord.cpp` (MPL 2.0 / LGPL 2.1+),
git.code.sf.net/p/libwps/code commit 5c72c5a3 (2026-12-17), sha256
cd487a9a35a1e025f4f5a411112b4ac7278cdff13e0c3b133c0981d7ebda82d3. Used for
the meaning of control characters and special fields only; no code copied.

**The main source, found 2026-12-23:** Microsoft, *Microsoft Word 5.0 (PC)
Binary File Format*, May 19, 1989, transcribed by Sean Young. The original
address is gone; the Web Archive has it:
https://web.archive.org/web/20160404194249/http://msxnet.org/word2rtf/formats/dosword5
(page as archived, sha256
fdfcc0d31d00a2aa8a0bb6ce795cb6803b8d6ba2471d616dc675b5e13caaad0c).
It outranks the Write chapter and the secondary sources wherever they differ;
Word 5.5's own files outrank it. What Word 5.5 does differently, and what is
still open, is in [COVERAGE.md](COVERAGE.md).

## What the real files show (Word 5.5 samples, see tests/samples/word55/README.md)

Checked 2026-12-21 against all 8 Word binary samples.

| Point | Sources say | Word 5.5's files do | Electric Platen |
|---|---|---|---|
| Last paragraph FOD | Write ch. 8.3: last FOD's fcLim equals fcMac | All 8 end it at **fcMac + 1**: the final paragraph mark isn't stored | Reads both; writes fcMac + 1 like Word |
| Default formatting | Write chapter doesn't mention it | FODs with bfprop **0xFFFF** mean default | Reads and writes 0xFFFF |
| Paragraph ends | Write: CR LF only | CR LF, **or a form feed (12)** that ends a section or page; libwps agrees | Both |
| Byte 22 | Write: pnSep. OFV: pnBkmk (bookmarks) | In NEWS and WINNERS the page there holds page-setup records (11 x 8.5 in), and the section table points to it, as in Write | Reads and rebuilds named section properties |
| Bytes 0x76-0x7D | Not described | Look like more page numbers (e.g. 14, 14, 0, 15 in LETTER) | Page/running-head caches zero; absent bookmark end equals start |
| Bytes 0x6C-0x73 | Not described | Same in every sample (`c0 00 d2 3a d0 02 00 00`, NEWS `40 00 ...`) | Decoded into named DOP fields and rebuilt |
| Summary block | OFV: title, author, keywords, dates | Also holds the text length (937 in LETTER = fcMac - 128) | Rebuilt from named values; length recomputed |
| Character 2 with CHP special bit | libwps: current date | LETTER and MEMO use it at the date line | Kept; shown as a bullet |
| libwps em hyphen (char 15) | libwps inserts U+8212 | Looks like a libwps slip for U+2014 (decimal 8212); no sample uses char 15 | Kept as the raw character |

Five of the 13 `.DO$` samples (and README.DOC) are plain DOS text despite the name.

Not yet tested: whether Word 5.5 itself opens Electric Platen's files. They
follow the Write layout and the patterns of Word's own files, and read back
identically, but only Word (or another independent reader, such as libwps's
`wps2text`) can confirm it.

## Short and empty CHP records (milestone 4)

Census of the eight binary samples, reading character FOD pages from
`ceil(fcMac/128)` to `pnPara`, then each count byte at `4 + bfprop`.
Counts below are FOD entries, not character counts. `bfprop=FFFF` is counted
as length zero. Every length-zero entry here is `bfprop=FFFF`; none is
an explicit FPROP with count zero. Sample identities/checksums are in
[the sample manifest](../../../tests/samples/word55/SHA256SUMS).

| Sample | CHP lengths: number of entries |
|---|---|
| CHARTEST | 0:1 |
| LETTER | 3:4, 4:1 |
| MEMO | 0:7, 1:1, 2:1, 4:6 |
| NEWS | 0:6, 1:4, 2:4, 3:29, 4:15 |
| OCTOBER | 0:1 |
| REPORT | 0:1, 2:2, 3:6, 4:3 |
| TYPOS | 0:1, 4:1 |
| WINNERS | 0:1 |

Concrete bytes (hex, starting at CHP byte 0): MEMO has `00`, `00 01`,
empty records, `00 00 18 80` (hidden) and `01 00 18 40` (styled special
field). REPORT has `00 02`, `00 22`, empty records, and explicit
`00 40 14` / `00 41 14`. NEWS mixes `00 20`, `00 22`, `00 40` with
explicit sizes including `00 40 14`; hidden runs explicitly store
`00 00 18 80`. LETTER always stores size `14` (20 half points):
`00 40 14`, `00 42 14`, `00 40 14 40`. Thus LETTER's 10-point size is
explicit, and short records are not safely expanded with LETTER's size.
No sample CHP extends to byte 5: baseline shifts are unexercised.

Decision: these are **prefixes**, not deltas from the preceding run. The cited
Write chapter 8.3, printed pp. 111–112, defines a prefix sufficient to include
all differences from the default; omitted byte 2 is 24 half points, other
omitted bytes are zero. The Word samples corroborate the prefix shape and
explicit 24-half-point extended records. Word's `FFFF` sentinel supplies
default runs without an FPROP; it does not establish a zero-count FPROP
exception to Write's stated minimum length of one. Empty internal properties
(the representation of `FFFF`) use the same base. Electric Platen uses this rule when decoding fields or extending a
short CHP to edit a later byte. It keeps the original prefix unchanged for
untouched fields/runs and preserves all unrelated bits, including `0x40` in
byte 3 and style bytes. Tests pin the sample observations and expansion rule.

Evidence limit: bytes alone cannot prove how Word renders implicit size 24,
or resolve formatting inherited from an external `.STY` (CHP byte 0).
The rule above is the documented base interpretation supported by the
samples, not a claim of an independent Word rendering check. Neither empty
nor short records justify assuming that every document uses LETTER's 20.
Style-sheet resolution is now described under Style display in COVERAGE.md. Baseline, strikethrough and
double underline use the cited OFV field definitions, with no sample or
paper validation. Double-width character encoding is not established by these
sources and is left unimplemented.

## Section breaks and column counts

Checked against NEWS, OCTOBER and WINNERS from the Word 5.5 sample manifest.
Write ch. 8.3.3, printed pp. 113–114, describes the section table (SETB):
two 16-bit words, `csed` (entry count) and `csedMax` (undefined capacity),
then ten-byte section descriptors (SEDs). SED bytes 0–3 are `cp`, the position
immediately after the section, relative to the text starting at file byte 128.
Bytes 4–5 (`fn`) are unused here; bytes 6–9 (`fcSep`) point to a section
property record (SEP), measured from the start of the file. SEP byte 0 is
`cch`, the number of property bytes after it. The closing dummy SED has
`fcSep = FFFFFFFF` and is included in `csed`.

NEWS has five SEDs: four sections ending at text positions 46, 1401, 1461
and 3199, followed by a dummy at 3200. Each real position follows a form
feed (character 12); the last form feed is the last stored text byte.
OCTOBER and WINNERS each have one real section ending at the final form
feed (positions 4915 and 246), then a dummy at 4916 and 247 respectively.
Thus a form feed matching a real SED is a section break; other form feeds
remain user page breaks. An empty final paragraph is the implicit mark,
not text after the last section break.

[Old File Viewer](https://old-file-viewer.bobpritchett.com/docs/microsoft-word-dos-format#section-properties-sep)
identifies SEP **byte 18** as the column count, beyond Write's first 16
property bytes. This offset includes the length byte at 0. NEWS confirms
values **1, 4, 1 and 2** in its four records, each with `cch = 30`.
OCTOBER has `cch = 34` and one column; WINNERS has `cch = 16`, omitting
the column field and using the single-column default. Internally the raw
properties omit the length byte, so the column count is at index 17.
A section's properties belong to its ending break; a label describing the
following section therefore reads the next ending break's properties.

Electric Platen **reads** the section table, distinguishes section breaks
from user page breaks, and reads column counts for labels. It does not yet
lay out newspaper columns or page dimensions. Damaged section counts,
positions, lengths or pointers discard section metadata, leaving text,
character formatting and paragraph formatting available.

Section identity and named properties are saved with limits rebuilt from current
text. A final text section is retained separately; default properties use
`fcSep = FFFFFFFF`. FSEP suffixes equal to defaults are omitted. Base geometry
uses the Write reference pp. 113-114; omitted column count is one (WINNERS).
The last byte includes the Word 5.5 flags recorded in COVERAGE.md.

## Paragraph ends, as both readers take them

Worked out from the samples while writing the readers; both agree on all 26 Word files we have.

- A paragraph ends at CR LF, or after a form feed (12), which stays as its last letter. A CR alone is
  an ordinary letter. The last paragraph's mark isn't stored.
- A paragraph's format is the one stored for its LF, its form feed, or the place just past the text.
  The letter format of its mark is the one stored for the CR.
- Word ends the last section with a break too, followed by an empty paragraph. Both readers take that
  break out of the text and keep it as the final section, so that typing can go on at the end.
- In a file with footnotes, the CR LF at the end of the last note starts no new paragraph.
- A damaged section table loses the sections, never the text.

## The last paragraph's layout (checked in Word 5.5, 2026-12-25)

The last paragraph's mark isn't stored, and Word 5.5 ignores any paragraph format given for it: a file whose
last paragraph is centered opens with that paragraph at the left, and is saved so. When someone centers the last
paragraph in Word itself, Word adds a plain empty paragraph after it, whose mark is then the one not stored.
The C version does the same. Not checked: a document with footnotes, where the last paragraph belongs to a
footnote; no paragraph is added there.

In the same check, Word opened and saved again a file from the C version with each of these set once, and
kept them all: font, size, bold, italic, underline, double underline, strikethrough, all capitals, small capitals, hidden and raised
letters; alignment, the three indents, line spacing, space before and after, and both keeps.
