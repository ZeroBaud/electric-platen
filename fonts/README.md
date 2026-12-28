# Fonts for the graphical Print Preview

EP Mono, EP Sans and EP Serif are small versions of the Liberation Fonts 2.1.5, which come from
<https://github.com/liberationfonts/liberation-fonts>. Like those, they are under the SIL Open Font License 1.1 in `LICENSE.txt`.
That license reserves the original names, so these have others.

| Files | Font | Made from | Stands for |
|---|---|---|---|
| `mono-*.ttf` | EP Mono | Liberation Mono | Courier |
| `sans-*.ttf` | EP Sans | Liberation Sans | Helvetica |
| `serif-*.ttf` | EP Serif | Liberation Serif | Times |

The last letter is the style: `r` regular, `b` bold, `i` italic, `z` bold italic.

They have the letters of code pages 437 and 850, which Word 5.5 documents use, and of Windows' code page 1252. The outlines are the
original ones. All that Print Preview doesn't need is gone: other letters, the instructions for small sizes, kerning and glyph names.
So the 12 files take 0.3 MB instead of 4.3. To make them again from the original files:

```
python3 tools/small_fonts.py FOLDER_WITH_LIBERATION_FONTS fonts
```

Their letters are as wide as those in `printers/pdf.epf`, apart from a few symbols such as
`±`, `÷`, `·` and `µ` and some accented letters. A page keeps the printer's widths either way.
