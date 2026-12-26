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
| Page table, running head table | 0x76, 0x7C | Word's own caches. MS 1989: others must not create them; drop them after an edit |
| Paragraph heights | paragraph pages | Word's own cache. Written as six zero bytes each, as Word does before it has worked them out |

Revision marks: added text has chp.fNew (byte 3, 0x08); deleted text stays in
the file with strikethrough (0x02). A footnote's text follows the body text and
its reference is a special character 5.

Files that are not normal documents: glossaries (dty 1), style sheets (2),
printer files (3) and autosaved documents (byte 0x75 bit 1).

## Still open

- CLAUDE.DOC has a bookmark whose end lies before its start. Unexplained; the
  three in BOOK.DOC are normal.
- Sequences: described in MS 1989, no sample.
- Byte 0x75 bit 0 is set in all files but CHARTEST. MS 1989: "was this a
  formatted file before autosave?"
- Style sheets are described only by their look: 32-byte text records (style
  code, two-letter key, name, line feed) with formatting stored as in documents.
- Whether Word 5.5 added anything else that no sample shows.

## Implementation status

### The length of positioned paragraphs

Word 5.5 gives 102 as the length of an FPAP that holds a position, but writes 108 bytes and reads all
of them back: `dxaAbs`, `dyaAbs` and `dxaWidth` (bytes 102-107) stand after the stated end. Seen in
files Word saved with Format > Position, in what its box shows on reopening them, and in NEWS.
Ordinary values there are -80, -70 and -90. MS 1989 gives -83 for both Inside and Outside; Word writes
**-83 for Inside and -84 for Outside**. Electric Platen up to 0.3.0 believed the length and lost the
position; such a file is recognized by other formatting beginning inside the six bytes.

### Paragraph editing

Format Paragraph changes these established PAP properties, retaining all other
bytes and bits. Offsets omit the FPROP length byte:

| Property | Storage | Source and sample check |
|---|---|---|
| Alignment | byte 1, low two bits | MS 1989 PAP/jc definitions; MEMO/REPORT alignment records |
| Keep together / with next | byte 1, masks 04 / 08 | MS 1989 PAP fKeep/fKeepFollow; NEWS/REPORT have 04; no with-next sample found |
| Right / left / first-line indent | words 4 / 6 / 8 | MS 1989 PAP; REPORT contains positive and hanging indents; first-line word is signed |
| Line spacing | word 10 | MS 1989 PAP: unsigned twips, FFB0 means Auto; MEMO/WINNERS contain 00F0, NEWS/REPORT also contain FFB0 |
| Space before / after | words 12 / 14 | MS 1989 PAP; NEWS contains nonzero distances |

The checked Microsoft sample identities are in the existing
[SHA256 manifest](../../../tests/samples/word55/SHA256SUMS).
`format_tests` checks these records, all prefix lengths 0–108, untouched bits
including side by side, and complete paragraph bytes after saving edited samples.
Untouched prefixes retain their exact length. Changed prefixes grow only through
the edited field. Direct Standard properties use the sampled unstyled identity
`3C`, Standard character variant `1E`, 240-twip single spacing and zero other
measurements (Write chapter 8, printed pp. 112–113). Write's default byte 0 of
`3D` has the styled bit set; it is deliberately **not** used for a new direct
format. Existing identity and variant bytes are preserved. Inferring the direct
Standard base for omitted fields is an interpretation of that documentation
and the explicit Word records; it has not been checked by opening newly edited
files in Word. Without a readable attached sheet, styled targets still refuse the whole edit
rather than clearing their style flag or silently ignoring it. With a sheet,
the resolved properties supply the direct edit base (see Style display below).

MS 1989 also names fSideBySide (byte 1, mask 10). Its bit is preserved, but
side-by-side editing and rendering are not implemented. The document establishes
the bit, not sufficient layout behavior for this implementation; no matching
sample was found in the checked paragraph records. No replacement behavior is
invented. Keep-with-next behavior follows the editor's bounded pagination policy;
its on-disk bit is documented, rather than sample-proven. Distances on screen
remain rounded to fixed cells. These are editor layout choices, not new byte
interpretations. No new reserved or undocumented field is written.

### Tabs and Borders editing

Format Borders edits the MS 1989 Appendix A PAP definitions: byte 16 low four
bits are running-head flags (preserved), bits 4–5 are none/box/chosen-sides and
bits 6–7 are single/bold/double/thick. Byte 17 low four bits are left, right,
above and below, with border colour in bits 4–6; bit 7 survives. Byte 18's low
seven bits hold shading (edited range 0–100), and byte 19 bits 4–6 hold its
colour; its position flags and reserved bit survive. Colours follow MS 1989's
CHP clr identities: black/red/green/blue/violet/magenta/yellow/white. This main
source outranks OFV's inferred cyan at index 6. NEWS supplies real border,
side-mask, style and shading records; tests edit them and compare complete PAPs
after round trips. All eight colour identities are documented; the samples do
not independently prove every colour/style combination. The editor's screen
mixing, contrast substitutions and limited-screen patterns are approximations,
not additional file-format claims. No new byte interpretation is guessed.

Format Tabs edits the PAP table at byte 22: MS 1989 Appendix A defines
`itbdMax=20`, nineteen stops plus a null position; Write chapter 8, pp.112–113,
defines four-byte descriptors (unsigned position word, kind/leader byte,
alignment character). The local OFV Word reference's PAP table establishes
left/centre/right/decimal and leader bits 3–4: none/dots/hyphens/underline.
The checked WINNERS sample has six or seven explicit stops in its nonempty
paragraph records; tests change its table and compare complete properties after
save/reload. No bar-tab choice or arbitrary leader character is invented.
Unused flag bits, the alignment character and PAP bytes outside the edited
table survive; moved descriptors retain all four bytes. A terminator changes
only its position word, leaving its unused metadata and following bytes alone.
Unchanged operations retain exact prefixes. New records use the established
direct Standard prefix and zero descriptor defaults. Duplicate positions,
malformed tables, a twentieth stop and colliding moves are refused. Existing
unknown kinds survive unless explicitly changed. Word itself has not reopened
these edited outputs; the sample and independent encoder checks are internal.

### Margins editing

MS 1989 Appendix A SEP (the local transcription's SEP listing, bytes 2–24)
establishes page height/width at words 2/4, top/text height at 8/10,
left/column width at 12/14, mirror bit 10h at byte 16, column count at 17,
and column gap/gutter at words 22/24. These offsets omit the FSEP length byte.
The existing named section decoder/encoder is reused; no new byte meaning is
introduced. NEWS confirms Letter paper, 1080-twip margins and widths
10080, 2250, 10080 and 4860 for 1, 4, 1 and 2 columns, separated by 360 twips.
MARGIN confirms Letter, 1440 top/bottom and 1800 left/right with an 8640-wide
single column. Both files have zero gutter and no mirror flag. Sample identity
for MARGIN: `e1bf27633d0d9a340d6df2d8d42bb80a5da0694b4cb53ead85a3ff6e89ae6bfc`.

Bottom = page height minus top minus text height. Right = page width minus
left, gutter, all column widths and intervening gaps. The gutter is treated as
extra inside margin; its nonzero geometry and mirror rendering have not been
independently checked in Word. Existing values outside a changed axis remain
unchanged, including numbering, running-head settings and flags. All targets
are validated before mutation; styled sections and insufficient text space are refused. Leftover
twips from equally sized columns go to the right margin. Untouched section values survive
saving through the existing encoder. Its documented default suffix compression
remains in effect; preservation concerns values, not original FSEP prefix length.
No new reserved bits or bytes are written. Word reopening, physical paper margin
preview and printer output have not been tested.

### Section editing

MS 1989 Appendix A SEP documents start (byte 1 low three bits), page-number
style (byte 1 bits 3–5), line-number restart (byte 1 bits 6–7), page start
(word 6), line-number enable and section-end notes (byte 16 bits 5 and 7),
columns (byte 17), gap (word 22), line-number distance (word 30) and interval
(byte 32). The existing named decoder and encoder are reused. NEWS's 1/4/1/2
columns and gaps, and SECT5's page start 5/FFFF, corroborate existing mappings;
FFFF continues page numbering in Word 5.5. Other numbering options and note
placement are documented rather than individually sample-proven. No separator
line field is documented in the permitted sources; no such bit is invented.
Unrelated section values, PAP/CHP bytes and anchors are retained. Numbering and
note placement are saved but not shown. A terminal form feed's implicit empty
paragraph is not an additional imported section; see "The last section" below. No unproven
SETB encoding for equal endpoints is written. Word reopening is untested.

### The version byte

MS 1989 asks other programs to write version 3, so that Word ignores the paragraph heights they
leave out. Seen on 2026-12-24 in Word 5.5: it then also ignores what is new in 5.5, and showed our
centered number at the bottom as "from top 10.25 in, from left edge 7.25 in". With version 7 the
same file was read as meant. So we write 7, together with the table of heights. Word's own new
file holds only zeros there, and so does ours.

### Page numbers

Seen in Word 5.5's own box and files on 2026-12-24. The distance is always stored from the top of
the page: 0.5 in from the bottom of an 11 in page is 15120 twips (10.5 in). Left margin, center and
right margin are alignment 3, 2 and 1; the distance from the left edge is kept beside them.

Word leaves out bytes at the end of the section properties that have standard values. For a number
at the top it wrote 17 bytes. Opened again and changed, the same section came back with all 34, so
these are the standard values: 1 column, header 720, footer 15120, column gap 720, gutter 0, page
number 720 from the top and 10440 from the left, line numbers 576 from the text, every line.
We used to read them as zero. We write 30 bytes, as Word mostly does, or 34 when the last four differ.
Not known: which number Word prints when a section that restarts begins in the middle of a page.
We go on counting there. After z we write aa, bb; Word was not asked.

### Annotations

Made in Word 5.5 on 2026-12-24. An annotation is a footnote whose number is special character 4
instead of 5, in the text and at the start of the note. Word counts both kinds together: footnote,
annotation, footnote show 1, 2, 3. The mark follows the number in both places as ordinary letters,
at most 20. Date and time are plain text in the note, after a comma. Word shows the year 2026 as
126; we write 2026. Word gives number and mark the style byte 0x35; we raise them instead.
Deleting the number deletes the note but leaves the mark in the text, in Word and here.

### Index and contents

Read off lists Word 5.5 made on 2026-12-24 from two test texts, both kept in tests/insert_tests.cpp.

- A mark is hidden `.i.` or `.c.`, then the words, shown or hidden, up to a `;`, shown or hidden, or
  the end of the paragraph. Without hidden formatting it is ordinary text.
- `:` divides an index entry into levels. Before a heading, each `:` puts it one level deeper.
- Quotation marks around the words of a level keep `:` and `;` in them, and are left out of the list.
- Index entries are sorted without regard to capitals and accents, other signs first. Each page is
  named once, as in `1, 2, 3`. A level that is only passed through has a line without a page.
- The list stands between hidden paragraphs `.Begin Index.` and `.End Index.`, or `.Begin Table C.`
  and `.End Table C.`, in a new section at the end, which goes on on the same page.
- Paragraphs: left indent 576 plus 288 a level for the index, 1152 plus 576 for the contents, with the
  first line hanging back by 576 or 1152, and a right tab at the width of the text.
- Not asked of Word: a `:` within an unquoted heading (we keep it as text), and index marks inside a heading.

### The last section

Word 5.5 forgets the properties of a last section that has no form feed at its end, although
the section table lists them. Seen on 2026-12-24 by opening and saving our own file in Word:
with the closing form feed, and an empty paragraph between it and the notes, everything came
back equal. All 13 samples with sections have that form feed. Our reader keeps it, its formats
and those of the empty paragraph beside the text; the writer always puts it back.

### Picture links

Seen in Word 5.5 itself, run in DOSBox-X on 2026-12-24. Its Picture box wrote
`.G.C:\TYPEWRTR.SCR;6";4.188";Capture`: only `.G.` is hidden, inches have up to three
decimals, and the paragraph is centered. Offered one file of each sort, the box named the
kinds `Capture`, `PCX`, `TIFF`, `Lotus PIC` and `Postscript` by itself, and let the user
choose between `HPGL`, `Postscript` and `print file` for a plotter file. Whether it knows
more kinds is not known.

### Remaining implementation

Header names, document options, code page, fAsvFormatted, summary fields and section properties are decoded
as values and rebuilt from the document; saves use version 7 and omit page/running-head caches.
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

FIB version is deliberately rebuilt as 7 (see the Word 5.5 check above). Page/running-head tables and paragraph
heights are pagination caches (MS 1989); SETB/FNTB allocation counts and SED fn
are explicitly meaningless on disk. Name terminators/padding, page filler and
bytes beyond pnMac are storage leftovers, not document values. Summary text
length and all pointers/counts are recomputed. No original file bytes are retained.
Empty bookmarks disappear only inside a selection, with text deleted on both
sides (DEL2); an edge spot stays (DEL1). Backwards bookmarks are removed only
when the selection covers both ends and the intervening text.

### Header/Footer editing and Layout

MS 1989 Appendix A PAP defines byte 16 low bits: bottom 01, odd 02, even 04, first 08.
The upper border bits and every other byte survive edits. Its fStyled definition explicitly
exempts running-head flags from style inheritance, so flags may be edited even on a styled
paragraph; a styled section refuses distance changes. SEP words 18/20 (length byte omitted)
are header/footer distances **from the top**. The footer dialog converts from its bottom edge;
720 twips on Letter therefore stores 15120, using the standard values established above.
Byte 1 bit 20 lines the text up with the left margin; without it, with the edge of the paper. Word 5.5
sets it for a new header (bytes `3d 20 ... 06`; with Edge of Paper `3d 00 ... 06`, seen 2026-12-24).
Word puts a new header on odd and even pages but not on the first; ours starts on all of them.

A census of LETTER, MEMO, NEWS, OCTOBER, REPORT and WINNERS found OCTOBER paragraph 0 with low flags
07: footer, odd/even, not first. Tests change only its first-page bit and compare the entire
paragraph data after saving and reloading. REPORT also has project-written running paragraphs. Tests preserve all prefixes 0–108, mixed flags, section values and unrelated
bits, and round-trip both kinds through the existing encoder. Word 5.5 opened a header and a footer
made here, showed the same choices, and saved them without differences (2026-12-24). No printer was used. First-page precedence, section-local repetition and
stacking matching paragraphs are editor layout policies, not further byte claims; inherited heads,
overlap policies and mirror alignment are preserved but not rendered. Screen distances are
rounded to fixed rows and columns. The remaining Position properties have not been changed.

New running paragraphs default to all pages when only their kind is changed; existing
running paragraphs retain their own page choices in mixed selections. This is an editor default.

## Format Position

The MS 1989 Appendix PAP structure establishes these offsets (internal bytes,
without the FPAP length byte): byte 19 bits 0–1 `pcVert`, bits 2–3 `pcHorz`;
signed word 20 `dxaFromText`; signed words 102, 104 and 106 `dxaAbs`, `dyaAbs`
and `dxaWidth`. Other byte-19 bits hold shading/reserved data and are preserved.
The form offers horizontal Column/Margins/Page (0/1/2), vertical Margins/Page
(0/1), Left/Center/Right/Inside/Outside (-80/-81/-82/-83/-84), In line/Top/Center/Bottom
(-70/-71/-72/-73), and One column/Two columns/Between margins/Picture width
(-90/-91/-92/-93). Nonnegative numeric positions and widths and distance from
text use signed-word twips, restricted to 0..32767. A change stores the whole record, as Word does.
Styled and running paragraphs are refused by the editing operation.

Checked in Word 5.5: files it saved with typed measurements, Center, Right, Inside (-83), Outside (-84),
Top, Center and Bottom, and both reference frames, hold exactly these values. A paragraph without a position
shows Left, Inline, 0.167" and Single Column in its box, and Word fills in those values when it writes the
whole record. Zero is a real measurement. A record that ends before byte 102 has no position.

There is no verified independent vertical text distance, frame height, wrap-side, page-lock or table-object
property. A table made of tab-separated text can be a positioned paragraph. Picture width without a
picture is shown as one column. In line paragraphs stay in the text on screen, whatever their horizontal place and width:
how Word prints those hasn't been checked.

NEWS has three positioned paragraphs: two title paragraphs measured from the page, and its picture at the
right and bottom of the margins.
Position round-trip tests edit NEWS, REPORT and LETTER and compare complete
paragraph data and all untouched paragraphs after writing and parsing again.

Layout rounds to fixed screen cells. Adjacent positioned paragraphs with the same six
Position values in the same section share one block; NEWS's empty upper-rule paragraph
and title then occupy consecutive rows. This is a layout interpretation of the sample
and Word preview, not a new byte mapping. A frame uses its original paragraph's
wrapped lines, decorations, fields and picture box. The page composer balances continuous section bands over the rows and widths
left free by the rectangles. Full-column frames remove rows without changing
the text's existing wrapping. Paragraphs that meet a narrower free interval
are wrapped again from their stored text, returning to full width below the
frame; old line ends do not constrain their new rows. Hanging spaces remain
on the preceding row. Tabs and fields remain whole editable characters, with
tab stops and alignment measured for the new row. Breaks, keeps, spacing and
running text use the shared section pass. One distance
is applied to the exclusion rectangle on both axes as a screen convention.
Frames stay with their source page; an anchor pushed out by exclusions starts
the next page. Oversized frames continue on later sheets; horizontal positions
outside the displayed text area clamp to its edge, and overwide frames are clipped. Multiple frames may overlap each
other; body text avoids the union of their rectangles. These are editor display
policies, not claims about Word's exact pagination or a physical print engine.

Partial-column rectangles keep one screen cell clear for the insertion cursor and border strokes,
in addition to the rounded stored text distance. A frame that exactly fills a column removes
its rows without taking an extra cursor cell from an adjoining column. Margin-relative coordinates retain the
section margin origin even when a running header reserves more body space.

### Style display (2026-12-24)

The existing style-sheet reader/writer is reused. The maintainer's observations in
`var/work/styles/FACTS.md` establish one-byte odd references (stc*2+1), empty
character runs inheriting paragraph-style letters, implicit Normal (30), and full
direct properties with fStyled clear and the style number retained. The Word-made
`word/sa.DOC`, `sb.DOC` and `sc.DOC` are checked in place by `style_tests FOLDER`;
they and the ten Word sheets are never included in the repository. The exact
external inputs are recorded in [STYLE-SAMPLES.sha256](STYLE-SAMPLES.sha256). Heading suffix
bytes stay stored unchanged. The observed heading level in reference byte 3 also
survives resolution and direct changes. The remaining paragraph geometry takes
the sheet's whole formatting; no unobserved delta is inferred from the suffix.

Direct full PAPs retain their paragraph properties while empty CHP runs still
inherit letters from that PAP's style. Unknown style codes and missing sheets
retain the previous display. Character styles inside styled paragraphs use the
whole character style, without combining it with the paragraph's letters: this
is a cautious policy, not a Word observation. Explicit section fStyled/stc fields
select the existing documented SEP decoder; this path has synthetic tests only.
No implicit section default, recursive style inheritance or direct section overlay
is inferred. Missing-sheet messages and quiet missing NORMAL.STY are editor policy
requested by the maintainer, not observations of Word. Display resolution never
changes saved document properties or its sheet name.

The named SAMPLE.STY lacks code 36 referenced by sb.DOC and code 1 referenced
by sc.DOC. Those documents therefore also exercise unknown-reference fallback;
the tests do not assume these styles exist in the named sheet. The separately
saved sb.STY contains the recorded character style.

Only the observed one-byte character reference is substituted. Longer flagged
CHP prefixes keep their existing interpretation, including fSpecial field marks;
style substitution for such records has not been established by these observations.

### Recording and sheet saves

Recorded character properties are direct (first byte zero, without fSpecial).
Paragraph definitions retain all resolved properties and set their own direct stc
and character variant. Section definitions use the existing SEP encoder. Unknown
external references are refused rather than expanded from guessed formatting.
Section application keeps standard SEP defaults behind its explicit style code;
the existing writer retains its usual SEP prefix, without copying sheet geometry
into the document.

The maintainer observed that Word hangs on FFFF style-format entries. The corrected
style_sheet writer and its regression remain unchanged: empty style properties
are written as explicit one-byte zero records. New Record/Save operations use this
same codec. Style saves keep the old file as .BAK, as observed in Word. The timing
of save questions is our explicit safety policy, not a newly claimed Word behavior.

Key codes that start alike (seen in real Word 5.5, 2026-12-25): a sheet with Normal's key `N` and another style's key `NO`,
`NB` or `NZ` made Word show a third style with a wrong right and left indent (the other style's number stood in PAP byte 5).
It happened with 13 styles, not with 6 or fewer. The same sheet with `NN` instead of `N`, or `XQ` or `BX` instead of `NO`, was right.

Checked in Word 5.5 itself, run in DOSBox-X on 2026-12-24, with a document and sheet
made by Attach, Apply, Record and Define. Word listed all seven styles with the right
formatting and wrapped the text at the column width of the applied section style. The
document it saved again had no differences. In the sheet it saved, one paragraph style
with borders and a tab stop was shorter: Word left out the bytes after its tab stop,
which hold only standard values. Not checked in Word: styles with a position or with
header/footer settings.
