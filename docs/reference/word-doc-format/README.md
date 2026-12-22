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

Not found: the transcription of Microsoft's May 1989 "Word 5.0 Binary File
Format" document (hwiegman.home.xs4all.nl) is gone; the site moved and the page
returns 404, and the Web Archive has no copy.

## What the real files show (Word 5.5 samples, see tests/samples/word55/README.md)

Checked 2026-12-21 against all 8 Word binary samples.

| Point | Sources say | Word 5.5's files do | Electric Platen |
|---|---|---|---|
| Last paragraph FOD | Write ch. 8.3: last FOD's fcLim equals fcMac | All 8 end it at **fcMac + 1**: the final paragraph mark isn't stored | Reads both; writes fcMac + 1 like Word |
| Default formatting | Write chapter doesn't mention it | FODs with bfprop **0xFFFF** mean default | Reads and writes 0xFFFF |
| Paragraph ends | Write: CR LF only | CR LF, **or a form feed (12)** that ends a section or page; libwps agrees | Both |
| Byte 22 | Write: pnSep. OFV: pnBkmk (bookmarks) | In NEWS and WINNERS the page there holds page-setup records (11 x 8.5 in), and the section table points to it, as in Write | Not read yet; recorded |
| Bytes 0x76-0x7D | Not described | Look like more page numbers (e.g. 14, 14, 0, 15 in LETTER) | Written as zero, not copied stale |
| Bytes 0x6C-0x73 | Not described | Same in every sample (`c0 00 d2 3a d0 02 00 00`, NEWS `40 00 ...`) | Written as zero |
| Summary block | OFV: title, author, keywords, dates | Also holds the text length (937 in LETTER = fcMac - 128) | Not kept yet |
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
Style-sheet resolution remains unimplemented. Baseline, strikethrough and
double underline use the cited OFV field definitions, with no sample or
paper validation. Double-width character encoding is not established by these
sources and is left unimplemented.
