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

Press Ctrl+L in `REPORT.DOC` to see its header and footer on the pages. Draft view marks their paragraphs with H and F.

`TYPEWRTR.SCR` is the newsletter's picture. `SHOPBOOK.DOC` uses it too, with `SPOOL.SCR` and `CHART.SCR`; its text is made up, to
test long and complicated documents. While you write, a box marks a picture's place. File > Print Preview shows the picture.

```
build/ep demos/NEWSLET.DOC
```

## Changing them

`make check` opens and saves all of them, and `tests/saved.txt` has the sum of each saved file. Renew the sums after changing a
demo ([how](../CONTRIBUTING.md#build-and-check)).

All but `SHOPBOOK.DOC` were first written by a program of the old C++ version, `archive/cpp/make_demos.cpp`.
