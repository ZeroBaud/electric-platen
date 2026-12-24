# Demo documents

Open these to see what Electric Platen does. They are Word for DOS 5.5 files, written
for this project. The names are short so they work on MS-DOS too.

| File | Shows |
|---|---|
| `LETTER.DOC` | A business letter: today's date, justified text, a line under the letterhead |
| `CHARACTR.DOC` | Bold, italic, underline, capitals, raised and lowered text, sizes |
| `PARAGRAF.DOC` | Alignment, indents, spacing, borders, shading and a page number |
| `INVOICE.DOC` | Left, center, right and decimal tab stops, and dot leaders |
| `NEWSLET.DOC` | Sections, three columns and a linked picture; press Ctrl+L for Layout |
| `HANDBOOK.DOC` | A table of contents, an index, and the marks they are made from |
| `REPORT.DOC` | Footnotes, an annotation, a bookmark, page breaks, a header and a footer |

`REPORT.DOC` now repeats its header on later pages and its footer on every page in Layout.
Draft marks their source paragraphs with H/F; Format > Header/Footer edits them.

`TYPEWRTR.SCR` is the newsletter's picture. For now a box marks its place.

```
build/ep demos/NEWSLET.DOC
```

## Changing them

The documents are written by `make_demos.cpp`. Change it, not the files, then run:

```
cmake --build build
build/make_demos demos
build/demo_tests
```

`demo_tests` checks that every demo opens completely, shows what it should, survives
editing and saves as the same file. A new feature gets a place in one of the demos, or a
new one, together with a check in `tests/demo_tests.cpp`.
