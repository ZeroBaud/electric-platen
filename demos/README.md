# Demo documents

Open these to see what Electric Platen does. They are Word for DOS 5.5 files, written
for this project. The names are short so they work on MS-DOS too.

| File | Shows |
|---|---|
| `STYLES.DOC` | Paragraph and character references to our own `PLATEN.STY`; keep both files together |
| `LETTER.DOC` | A business letter: today's date, justified text, a line under the letterhead |
| `CHARACTR.DOC` | Bold, italic, underline, capitals, raised and lowered text, sizes |
| `PARAGRAF.DOC` | Alignment, indents, spacing, borders, shading and a page number |
| `INVOICE.DOC` | Left, center, right and decimal tab stops, and dot leaders |
| `NEWSLET.DOC` | Sections, three columns and a linked picture; press Ctrl+L for Layout |
| `HANDBOOK.DOC` | A table of contents, an index, and the marks they are made from |
| `REPORT.DOC` | Footnotes, an annotation, a bookmark, page breaks, a header and a footer |
| `SHOPBOOK.DOC` | The long one, 165 pages: contents, index, 141 notes, 22 tables, 21 linked pictures, columns, a wide page and its own `SHOPBOOK.STY` |

`REPORT.DOC` now repeats its header on later pages and its footer on every page in Layout.
Draft marks their source paragraphs with H/F; Format > Header/Footer edits them.

`TYPEWRTR.SCR` is the newsletter's picture. For now a box marks its place. `SHOPBOOK.DOC` uses it too,
with `SPOOL.SCR` and `CHART.SCR`. Its text is made up, to test long and complicated documents.

```
build/ep demos/NEWSLET.DOC
```

## Changing them

The documents were written by `make_demos.cpp` of the C++ version, which is under the tag `v0.5.0`. Change it, not the files,
and build it there; it writes them into the folder it is given:

```
cmake -S . -B build
cmake --build build
build/make_demos demos
build/demo_tests
build/style_tests
```

`demo_tests` checks the general demos; `style_tests` checks `STYLES.DOC` and
`PLATEN.STY`. They check opening, displayed properties, editing and unchanged
saving. A new feature gets a place in one of the demos, or a new one, together
with a check in the corresponding test program.
