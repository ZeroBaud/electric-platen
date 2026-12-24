# Word 5.5 files: what we know and what we do with it

Main source: Microsoft, *Word 5.0 (PC) Binary File Format*, May 19, 1989 (see
README.md here), called "MS 1989" below. Checked against 16 Word 5.5 files:
Microsoft's eight samples and eight the maintainer made in Word 5.5, one
feature each (2026-12-23).

Rule: a save is written from the contents of the document, never copied from
the file that was opened. Nothing is dropped or zeroed without saying so.

## Where Word 5.5 differs from MS 1989 (proven by files)

| What | MS 1989 | Word 5.5 writes |
|---|---|---|
| Magic word | 0x6031 | 0xBE31 |
| Version byte 0x74 | 3 other programs, 4 Word 5.0 | 7 |
| First page number of a section, "continue" | 0 | 0xFFFF; a chosen number is stored as is |
| Small capitals (chp.csm) | 2 | 3 |
| Last CP of the bookmark tables | cpMac | cpMac + 1 |
| Last byte of the section properties | bit 0 and 1: header, footer may overlap text; rest reserved | bit 0 confirmed; bit 2: page number at bottom, not top; bits 3-4: page number alignment, 3 left margin, 2 centre, 1 right margin, 0 from left edge |
| Summary bytes 18, 19 (after the nine offsets) | the text starts there | century of the revision and the creation date: 0 = 19xx, 1 = 20xx (MIXED.DOC) |

A bookmark may mark a single spot: start and end equal (MACRO.GLY on Word's disks). With margin or centre alignment xaPgn holds 0x28C8 (7.25 in); with "from left
edge" it holds the distance.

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
| Page table, running head table, paragraph heights | 0x76, 0x7C, paragraph pages | Word's own caches. MS 1989: others must not create them; drop them after an edit |

Revision marks: added text has chp.fNew (byte 3, 0x08); deleted text stays in
the file with strikethrough (0x02). A footnote's text follows the body text and
its reference is a special character 5.

Files that are not normal documents: glossaries (dty 1), style sheets (2),
printer files (3) and autosaved documents (byte 0x75 bit 1).

## Still open

- CLAUDE.DOC has a bookmark whose end lies before its start. Unexplained; the
  three in BOOK.DOC are normal.
- Annotations and sequences: described in MS 1989, no sample.
- Byte 0x75 bit 0 is set in all files but CHARTEST. MS 1989: "was this a
  formatted file before autosave?"
- Style sheets are described only by their look: 32-byte text records (style
  code, two-letter key, name, line feed) with formatting stored as in documents.
- Whether Word 5.5 added anything else that no sample shows.

## Implementation status

Header names, document options, code page, fAsvFormatted, summary fields and section properties are decoded
as values and rebuilt from the document; saves use version 3 and omit pagination caches.
Footnotes, annotations, bookmarks and sequences are decoded as paragraph anchors and rebuilt after editing.
Sections list break-ended sections and a closing dummy; a final explicit section is kept only when imported.
Unsupported content is listed on opening and blocks Word saving under every name.
Plain-text export warns of lost formatting, sections, note links, bookmarks and summary;
code-page replacement also requires confirmation before writing. Cancel is the default.
Checked in Word 5.5 by the maintainer (2026-12-23): NEWS, OCTOBER and CLAUDE saved unchanged and after an edit,
and CLAUDE2 saved unchanged.

CLAUDE4/CLAUDE5 prove that all anchors at an insertion move behind the new text, including both bookmark ends; NoteText stays at zero.

## Save safety audit

FIB incremental-save pointers, autosave filename pointer, unknown signature,
unsupported code page/version, unterminated style-sheet name, reserved
autosave/DOP bits and revision display codes are
reported. Autosaves (piecewise text), glossaries, style sheets, printer files and
Write files are rejected with their type named. Damaged formatting, section,
note, bookmark, sequence and summary tables report limitations while body text
remains visible. CHP/PAP prefixes retain documented bits; oversized records and
reserved bits are reported. Unknown sequence actions are reported.

FIB version is deliberately rebuilt as 3. Page/running-head tables and paragraph
heights are pagination caches (MS 1989); SETB/FNTB allocation counts and SED fn
are explicitly meaningless on disk. Name terminators/padding, page filler and
bytes beyond pnMac are storage leftovers, not document values. Summary text
length and all pointers/counts are recomputed. No original file bytes are retained.
Empty bookmarks disappear only inside a selection, with text deleted on both
sides (DEL2); an edge spot stays (DEL1). Backwards bookmarks are removed only
when the selection covers both ends and the intervening text.
