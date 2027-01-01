# Electric Platen user's manual

Electric Platen is a word processor for DOS, Windows and Linux in the style of Word 5.5 for DOS. This manual describes version 0.9.1.

You can read it in the program too: choose Help > Manual. There it has a search as well.

<!-- Contents: the program makes its own. -->

## Contents

- [1. Getting started](#1-getting-started)
  - [What you need](#what-you-need)
  - [Start the program](#start-the-program)
  - [Write your first letter](#write-your-first-letter)
  - [What is on the screen](#what-is-on-the-screen)
  - [Use the menus](#use-the-menus)
  - [Use boxes and lists](#use-boxes-and-lists)
  - [Get help](#get-help)
  - [Leave the program](#leave-the-program)
- [2. Writing](#2-writing)
  - [Type and correct text](#type-and-correct-text)
  - [Move through the text](#move-through-the-text)
  - [Select text](#select-text)
  - [Move and copy text](#move-and-copy-text)
  - [Undo a mistake](#undo-a-mistake)
  - [Find text](#find-text)
  - [Replace text](#replace-text)
  - [Go to a page or a note](#go-to-a-page-or-a-note)
  - [Check spelling](#check-spelling)
  - [Count words](#count-words)
  - [Choose Draft or Layout view](#choose-draft-or-layout-view)
- [3. Files](#3-files)
  - [Open a document](#open-a-document)
  - [Save a document](#save-a-document)
  - [Save as plain text](#save-as-plain-text)
  - [Get an older version back](#get-an-older-version-back)
  - [If the program warns about a file](#if-the-program-warns-about-a-file)
- [4. Letters](#4-letters)
  - [Bold, italic and underline](#bold-italic-and-underline)
  - [Font and size](#font-and-size)
  - [Other looks for letters](#other-looks-for-letters)
  - [Hide text](#hide-text)
- [5. Paragraphs](#5-paragraphs)
  - [Align text](#align-text)
  - [Indent a paragraph](#indent-a-paragraph)
  - [Space between lines and paragraphs](#space-between-lines-and-paragraphs)
  - [Keep lines together](#keep-lines-together)
  - [Set tab stops](#set-tab-stops)
  - [Set tabs on the ruler](#set-tabs-on-the-ruler)
  - [Borders and shading](#borders-and-shading)
  - [Type measurements](#type-measurements)
- [6. Pages and sections](#6-pages-and-sections)
  - [Paper and margins](#paper-and-margins)
  - [Begin a new page](#begin-a-new-page)
  - [Divide a document into sections](#divide-a-document-into-sections)
  - [Text in columns](#text-in-columns)
  - [Number the pages](#number-the-pages)
  - [Headers and footers](#headers-and-footers)
  - [Number the lines](#number-the-lines)
  - [Put a paragraph in a frame](#put-a-paragraph-in-a-frame)
- [7. Styles](#7-styles)
  - [What styles are](#what-styles-are)
  - [Apply a style](#apply-a-style)
  - [Make a style from your text](#make-a-style-from-your-text)
  - [Change or delete a style](#change-or-delete-a-style)
  - [Attach another style sheet](#attach-another-style-sheet)
  - [Save a style sheet](#save-a-style-sheet)
- [8. Notes, pictures and other files](#8-notes-pictures-and-other-files)
  - [Footnotes](#footnotes)
  - [Annotations](#annotations)
  - [Name a place with a bookmark](#name-a-place-with-a-bookmark)
  - [Insert another file](#insert-another-file)
  - [Pictures](#pictures)
- [9. Index and table of contents](#9-index-and-table-of-contents)
  - [Make an index](#make-an-index)
  - [Make a table of contents](#make-a-table-of-contents)
  - [Update the index or the contents](#update-the-index-or-the-contents)
- [10. Printing](#10-printing)
  - [See the printed pages](#see-the-printed-pages)
  - [Real pages in a Linux terminal](#real-pages-in-a-linux-terminal)
  - [Choose a printer](#choose-a-printer)
  - [Lines that end as on paper](#lines-that-end-as-on-paper)
  - [Save as PDF](#save-as-pdf)
  - [Print on paper](#print-on-paper)
  - [Print on a Tandy DMP-133](#print-on-a-tandy-dmp-133)
  - [Set up a serial printer](#set-up-a-serial-printer)
  - [If the printer doesn't print](#if-the-printer-doesnt-print)
- [11. Settings](#11-settings)
  - [Choose what the screen shows](#choose-what-the-screen-shows)
  - [Change the colors](#change-the-colors)
  - [The settings file](#the-settings-file)
- [12. If something goes wrong](#12-if-something-goes-wrong)
  - [What a message means](#what-a-message-means)
  - [If a disk is missing](#if-a-disk-is-missing)
  - [After a crash or a power cut](#after-a-crash-or-a-power-cut)
  - [What isn't there yet](#what-isnt-there-yet)
- [13. Reference](#13-reference)
  - [All commands](#all-commands)
  - [All keys](#all-keys)
  - [All mouse actions](#all-mouse-actions)
- [Index](#index)

<!-- End of the contents. -->

## 1. Getting started

<!-- Only here: who reads the manual in the program has it running already. -->

### What you need

| System | Needs |
|---|---|
| MS-DOS | A 386 or newer with a VGA card and 640 KB of memory. A mouse is optional |
| Windows | 64-bit Windows 10 or 11 |
| Linux | A terminal of at least 80 columns by 25 rows |

Keep these beside the program:

- `printers`, a folder with the fonts of each printer. Without it there is only the plain printer TTY.
- `fonts`, a folder with the shapes of letters for Print Preview. Without it the preview shows text only.
- `ep.hlp`, the manual for the Help menu.

The disk must have room for your documents and for temporary files.

### Start the program

- **DOS:** go to its folder, type `EP` and press Enter.
- **Windows:** unpack the whole zip file into a folder of your own and double-click `EP.EXE`.
- **Linux:** type `./ep` in its folder.

To open a document at once, add its name: `EP LETTER.DOC`. If there is no such file, a new document with that name begins. Give only one name.

Without a name, a typewriter shows for about three seconds. Any key skips it. You can switch it off in [Preferences](#choose-what-the-screen-shows).

<!-- From here on also in the program. -->

### Write your first letter

1. Press Ctrl+N for an empty document. Until you save it, it is called `(Untitled)`.
2. Type your address. Press Enter at the end of each line, and twice after the last one.
3. Type the greeting and the letter. Let long lines wrap by themselves: press Enter only for a new paragraph.
4. Select a few words: hold Shift and press the arrow keys. Press Ctrl+B to make them bold.
5. Press Ctrl+S to save. Type a name, such as `LETTER`, and press Enter.
6. To see how it will look on paper, choose File > Print Preview. Esc closes it.
7. Press Ctrl+Q to leave.

A new document has Letter paper, with margins of 1.25 inches left and right and 1 inch above and below.

See also: [Save a document](#save-a-document), [Align text](#align-text), [Print on paper](#print-on-paper)

### What is on the screen

This is the example `LETTER.DOC` in Layout view:

```text
  File   Edit   View   Insert   Format   Utilities                        Help
  Font   Helvetica ▼   Size   22 pt    ▼             ◄  ↔  ►  ≡    B   I   U
                                   LETTER.DOC                                x
                                                                               ↑
                             Tully Paving

                9 Quarry Road, Lakeside   *   555-0174
   ─────────────────────────────────────────────────────────────────

   December 31, 2026

   Ms. Joan Petrie
   Birch Hill Homeowners' Association
   12 Alder Lane, Millbrook

   Re: Repair of Birch Court

   Dear Ms. Petrie:

   Thank you for the friendly welcome at your meeting on November 17. As I prom
   at the drain in front of 14 Birch Court.
                                                                               ↓
 ←                                                     ▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒▒→
 Page 1 of 1   Line 1   Col 27   Layout     Style  Normal        ▼         PDF
 Esc  Menus    Ctrl+L  Draft    Ctrl+S  Save    Ctrl+F  Search
```

From top to bottom:

- **Menu bar:** all commands.
- **Ribbon:** the font and size at the cursor, and buttons for alignment, bold, italic and underline.
- **Title:** the name of the document. A star beside it means that there are changes you haven't saved.
- **Text:** what you write, with a scroll bar at the right. If the text is wider than the screen, there is one below it too.
- **Status bar:** page, line, column, style and printer. The total is `?` until all pages are counted.
- **Bottom line:** says what a command does, or what just happened. Read it when a command seems to do nothing.

All letters are equally wide on the screen, whatever their font and size. [Print Preview](#see-the-printed-pages) shows them as they print.

The View menu shows or hides the ruler, the ribbon and the status bar. The program remembers your choice.

### Use the menus

1. Press Alt and the marked letter of a menu, such as Alt+F for File. Or press Esc or F10 and choose a menu with Left and Right. On DOS, Alt alone works too.
2. Choose a command with Up and Down and press Enter, or type its marked letter.

Esc closes the menu. With the mouse, click a menu and then a command.

Commands that you can't use now are grey; the bottom line says why. A dot before a command in the View menu means that it is on.

### Use boxes and lists

| To | Press |
|---|---|
| Go to the next or previous part | Tab, Shift+Tab |
| Go to a part directly | Alt and its marked letter |
| Change a check box or a choice | Space |
| Open the list of a field | Down or Space |
| Accept the box | Enter |
| Leave without changes | Esc |

A check box is on with `[X]` and off with `[ ]`. `[-]` means that the selected text has both; leave it alone and nothing changes. An empty field can mean the same. Only what you change in a box affects the text.

In a list, the arrows, PgUp, PgDn, Home and End move, and a letter jumps to the names that begin with it. Lists of sizes let you type a number instead.

With the mouse, click a field, a check box or a button. The wheel scrolls a list, and a click outside closes it.

### Get help

- **F1** or Help > Keys lists the most important keys on one screen.
- **Help > Manual** opens this manual with its contents.
- **Help > About Electric Platen** shows the version and the build number. Give both when you report a problem.

In the manual, the marked letters of the top row work alone or with Alt. In the index, where a letter jumps, use Alt:

| Key | Does |
|---|---|
| Up, Down, PgUp, PgDn | Move through the text. At its end, Down goes to the topics under "See also" |
| Left, Right | Go to the topic before or after this one. In the contents: close or open a chapter |
| C | Contents |
| I | Index. There, type a letter to jump to it |
| Ctrl+F or S | Search: lists the topics that have all your words |
| F3 | Go to the next place with one of the words |
| Tab, Shift+Tab | Choose the next or previous link |
| Enter | Open the chosen chapter, topic or link |
| Esc, Backspace or B | Go back to where you were. In the contents, Esc closes the manual |

With the mouse, click a link, or one of the words in the top row. The x closes the manual from anywhere.

### Leave the program

Choose File > Exit or press Ctrl+Q. If there are unsaved changes, you are asked:

- **Save** keeps them.
- **Don't save** gives them up.
- **Cancel** goes back to the document.

A changed style sheet has a question of its own, before the one about the document.

The x at the right of the title closes only the document and begins an empty one.

## 2. Writing

### Type and correct text

What you type goes in at the cursor. Lines wrap by themselves.

| Key | Does |
|---|---|
| Enter | Begins a new paragraph |
| Tab | Goes to the next [tab stop](#set-tab-stops) |
| Backspace | Deletes the letter before the cursor |
| Delete | Deletes the letter after the cursor |

If text is selected, Backspace and Delete remove all of it, and typing replaces it. Beside a picture they remove the picture's link.

A letter that the document can't hold is refused, and the bottom line says so.

See also: [Undo a mistake](#undo-a-mistake)

### Move through the text

| Key | Goes |
|---|---|
| Arrows | One letter or line |
| Ctrl+Left, Ctrl+Right | One word |
| Home, End | To the ends of the line |
| PgUp, PgDn | One screen |
| Ctrl+Home, Ctrl+End | To the ends of the document |

With the mouse, click where you want to be. The wheel and the scroll bar move the text and leave the cursor where it is; the next key goes back to it.

See also: [Go to a page or a note](#go-to-a-page-or-a-note)

### Select text

Many commands work on selected text.

- **Keys:** hold Shift and move with the keys above.
- **Mouse:** drag over the text. At an edge of the window the text goes on moving.
- **From here to there:** put the cursor at one end, hold Shift and click the other.
- **One word:** double-click it.
- **Everything:** press Ctrl+A.

Moving without Shift ends the selection.

### Move and copy text

1. Select the text.
2. Press Ctrl+X to move it, or Ctrl+C to copy it.
3. Put the cursor where it should go.
4. Press Ctrl+V.

The text keeps its looks. You can paste it as often as you like.

On Windows, plain text also goes to and from other programs. On DOS and Linux the clipboard belongs to Electric Platen alone.

### Undo a mistake

Press Ctrl+Z to undo the last change, and again for the one before it. Ctrl+Y brings back what you undid.

This works for typing, formatting, inserted things and changes of style sheets. Undo doesn't change the file on the disk: for that there is the [backup](#get-an-older-version-back).

### Find text

1. Press Ctrl+F, or choose Edit > Search.
2. Type the words and press Enter.
3. Press F3 for the next place.

If text is selected, it is already filled in. At the end of the document the search goes on from the beginning, and the bottom line says so.

- **Match case:** finds `Platen` but not `platen`.
- **Whole word:** finds `line` but not `lines`.
- **Direction:** Up searches towards the beginning.

These choices stay until you leave the program. Words that run from one paragraph into the next aren't found.

### Replace text

1. Choose Edit > Replace. On DOS and Windows, Ctrl+H does it too.
2. Type the text to find and the new text.
3. Choose a button:

- **Find Next** goes to the next place and changes nothing.
- **Replace** changes this one and goes to the next.
- **Replace All** changes all of them and says how many. One Ctrl+Z takes them all back.

The new text looks like the first letter that it replaces. To delete the words everywhere, leave Replace with empty.

### Go to a page or a note

1. Press Ctrl+G or F5, or choose Edit > Go To.
2. Choose what: Page, Section, Footnote, Annotation or Bookmark.
3. Type the number, or choose the bookmark, and press Enter.

A number beyond the end goes to the last one. Pages are numbered as in the status bar. Notes are found by their number in the text; if numbers begin again in a section, you get the next match after the cursor.

In a long document the pages may have to be counted first. Esc stops that and leaves you where you were.

See also: [Name a place with a bookmark](#name-a-place-with-a-bookmark)

### Check spelling

1. Put the cursor in the first word to check, or select the text to check.
2. Press F7, or choose Utilities > Spelling.
3. For each word, choose a suggestion or type in Change to, then press Enter to change it. Choose Ignore to leave it alone.
4. At the end, choose whether to go on from the beginning. Esc or Cancel stops at the word in sight.

The list is **American English**. It is `words/american.lex` beside the program; without it the command is grey.
The check goes through the main text and then the notes. From inside a note it checks the rest of that note and those after it.
A selection is checked by itself. When the check ends, the cursor goes back to its starting place, moved along with any edits.

The Spelling box says "Not in the list", "Capitals" or "Twice in a row". Its suggestions appear after "Looking...";
a key pressed while it looks stops that search and still does what the key asks. Up and Down choose in the list.
Enter or a double-click in the list changes the word at once.

| In the Spelling box | Does |
|---|---|
| Change to | The replacement; an empty field leaves the box open |
| Change | Replaces this word, keeping its first letter's look |
| Change All | Also replaces later occurrences during this check; each replacement has its own Undo step |
| Ignore | Leaves this occurrence alone |
| Ignore All | Leaves this word alone for the rest of this check |
| Add | Keeps the word in your own list for future checks |
| Cancel | Stops and leaves the word selected |

For a word twice in a row, Delete removes the second word and the blanks before it. Change All and Add are grey then.
Alt and a marked letter chooses a control; Tab moves between them. Ctrl+Z undoes a change after leaving the box.

Your own words are in **ep-words.txt**, beside [ep.ini](#the-settings-file), one UTF-8 word per line.
Add appends to that file. Ignore All, Change All and the words remembered during a check are forgotten when it ends.
There are no spelling marks under the text while you write.

See also: [Undo a mistake](#undo-a-mistake), [Find text](#find-text)

### Count words

Choose Utilities > Word Count. It shows pages, words, letters with and without spaces, and paragraphs that aren't empty. If text is selected, it is counted in a column of its own.

- Words in notes have a row of their own and aren't in the totals.
- Hidden text isn't counted.
- `twenty-one` and `don't` are one word each. A date, time or page number that the program fills in is one word too.

Esc stops the count. If the pages weren't all counted, it says "at least".

### Choose Draft or Layout view

Press Ctrl+L, or choose View > Layout, to change between them. You can write in both.

- **Draft** shows one long column of text. It is the quicker one on a slow PC. Notes stand at the end, and headers and footers where you typed them, marked H or F.
- **Layout** shows sheets of paper, with columns side by side and with headers, footers, page numbers, notes and frames in their places.

In both, a picture is a box with its name. The program remembers your choice of view.

See also: [See the printed pages](#see-the-printed-pages), [Lines that end as on paper](#lines-that-end-as-on-paper)

## 3. Files

### Open a document

1. Press Ctrl+O, or choose File > Open.
2. Choose a file and press Enter, or type its name.

The left list has the folders and the right one the files, with size and date. Tab goes from one to the other. Up one level goes to the folder above. With the mouse, double-click a folder or a file.

**Show** chooses which files are listed: Documents, Word, Text or All files. It only hides names. If your file has another ending, choose All files.

Electric Platen opens documents of Word for DOS, up to 5.5, and plain text. It doesn't open files of Word for Windows.

To open a document as the program starts, type its name behind the program's: `EP LETTER.DOC`.

One document can be open at a time. File > New, or Ctrl+N, begins an empty one.

### Save a document

Press Ctrl+S, or choose File > Save. The first time you are asked for a name. Without an ending it gets `.DOC`.

To keep a copy under another name, choose File > Save As. If there is already a file with that name, you are asked before it is replaced.

The program keeps the version before as a [backup](#get-an-older-version-back).

### Save as plain text

1. Choose File > Save As.
2. Set Save as to Text, or end the name with `.TXT`.
3. Choose Save.

Plain text keeps the words and the ends of lines, but no fonts, notes, sections or bookmarks. If the document has any of these, you are asked first. Keep the Word document too.

A text file keeps its kind of letters (UTF-8 or a DOS code page) and its line ends when you save it again.

### Get an older version back

Each time you save, the version before is kept in the same folder with the ending `.BAK`. For `LETTER.DOC` it is `LETTER.BAK`.

1. Copy the `.BAK` file to another name, such as `OLD.DOC`.
2. Open the copy.

There is one backup of each document: the next save replaces it. If you open and save the `.BAK` file itself, its backup ends in `.BK1`.

### If the program warns about a file

**Word file limitations** or **Plain text limitations** means that the file has something in it that can't be saved again without a loss. Read the list and keep the original.

- You can read, copy and print the document.
- Saving it as a Word document is blocked, so that nothing gets lost unseen.
- You can save it as plain text under another name.

Letters that the program doesn't know show as question marks. They block saving too.

`Save cancelled; no file was written.` means just that: your file is as it was.

## 4. Letters

### Bold, italic and underline

1. Select the text.
2. Press the key:

| Key | Look |
|---|---|
| Ctrl+B | Bold |
| Ctrl+T | Italic. On DOS also Ctrl+I |
| Ctrl+U | Underline |
| Ctrl+D | Double underline |
| Ctrl+K | Strikethrough |

The same key takes the look away again. If nothing is selected, it is for the letters that you type next. With the mouse, click B, I or U in the ribbon.

See also: [Other looks for letters](#other-looks-for-letters)

### Font and size

1. Select the text.
2. Press F2 for the font or F4 for the size.
3. Choose from the list and press Enter. A size can also be typed, such as `12` or `10.5`.

With the mouse, click the font or the size in the ribbon. Sizes are in points: 72 make an inch.

The list has the fonts of the chosen printer. A font that this printer doesn't have shows as `Unknown font` with its number. Leave it alone and the document keeps it.

See also: [Choose a printer](#choose-a-printer)

### Other looks for letters

Choose Format > Character. Besides font, size and the usual looks it has:

- **Small capitals** and **All capitals:** the text itself stays as you typed it.
- **Position:** Superscript raises the letters by 3 points, as in m², and Subscript lowers them.
- **Hidden:** see [Hide text](#hide-text).

### Hide text

Hidden text is a remark or a mark that doesn't print. Select it, choose Format > Character and switch Hidden on.

Hidden text shows on the screen until you switch off Hidden Text in View > Preferences. Lines and pages then close up as on paper. The cursor, Search and Replace skip what is hidden, and Backspace and Delete leave it alone. If you delete a selection, the hidden text in it goes too.

It is always saved, so it isn't a way to keep a secret.

## 5. Paragraphs

A paragraph ends where you pressed Enter. The commands here change the paragraph with the cursor, or all paragraphs that the selection touches.

### Align text

1. Choose Format > Paragraph.
2. Set Alignment to Left, Center, Right or Justified and press Enter.

Justified lines are filled up with space, so that both edges are straight. With the mouse, click one of the four alignment buttons in the ribbon.

### Indent a paragraph

Choose Format > Paragraph and set the indents:

- **Left** and **Right** move the edges of the paragraph.
- **First line** moves only the first line, counted from the left indent.

For a list with hanging numbers, set Left to `0.5` and First line to `-0.5`.

See also: [Type measurements](#type-measurements)

### Space between lines and paragraphs

Choose Format > Paragraph and set the spacing:

- **Between lines:** Single, 1.5 lines, Double or Auto, or a measurement such as `18 pt`.
- **Before the paragraph** and **After the paragraph:** a number means points.

This is better than empty lines: the space goes along when the text moves.

### Keep lines together

Format > Paragraph has two choices about page breaks. One keeps all lines of the paragraph on one page. The other keeps it on the page of the next paragraph, as you want it for a heading.

### Set tab stops

Tabs line up text in columns. Spaces don't, because letters have different widths on paper.

1. Choose Format > Tabs.
2. Choose New in Tab stop and type a Position, such as `1.5`.
3. Choose how to line up the text: Left, Center, Right or Decimal point.
4. Fill the gap with nothing, dots, dashes or a line.
5. Choose Set. Repeat this for more stops, then choose OK.

To change a stop, choose it, change it and choose Set. Clear removes it, and Clear all removes all. Cancel gives up all changes. A paragraph can have 19 stops.

### Set tabs on the ruler

Choose View > Ruler to see the stops of the paragraph. Each column of the ruler is a tenth of an inch.

**With the mouse:** click the ruler to set a left stop. Drag a stop to move it, or drag it off the ruler to remove it. Double-click the ruler for the Tabs box.

**With keys:** choose Format > Tabs on Ruler. Then:

| Key | Does |
|---|---|
| Left, Right, Home, End | Move the marker |
| Tab, Shift+Tab | Go to the next or previous stop |
| L, C, R, D | Set a left, center, right or decimal stop |
| Delete or Backspace | Remove the stop |
| Enter | Accept |
| Esc | Leave without changes |

### Borders and shading

1. Choose Format > Borders.
2. Set Border to Box, or to Some sides and choose Above, Below, Left and Right.
3. Choose a line style: Single, Bold, Double or Thick.
4. For a gray background, choose an Amount from 10% to 100%.

Lines and shading can have one of eight colors. The screen shows them roughly; Print Preview shows them as they print.

### Type measurements

You can type a measurement in inches, centimeters or points: `1.5`, `2 cm` or `18 pt`. Line spacing also takes `lines`.

A number alone means inches for indents, tabs and margins, and points for the space before and after a paragraph. If a value doesn't fit, the box stays open so that you can correct it.

## 6. Pages and sections

### Paper and margins

1. Choose Format > Margins.
2. Set Paper to Letter, Legal or A4, or type a Width and a Height for another size.
3. Set the margins: Top, Bottom, Left and Right.

For bound pages, Gutter adds space at the binding, and Mirror margins makes left and right pages mirror each other. If too little room is left for the text, the box says so.

These settings belong to the [section](#divide-a-document-into-sections).

### Begin a new page

1. Put the cursor where the new page should begin.
2. Choose Insert > Break, then Page, and press Enter.

To remove the break, put the cursor behind it and press Backspace. Breaks can't stand inside notes.

See also: [Keep lines together](#keep-lines-together), [Text in columns](#text-in-columns)

### Divide a document into sections

A section is a part with its own paper, margins, columns, page numbers and header distances. A new document has one. Begin another when a part should look different, such as a wide table on wide paper.

1. Put the cursor where the new section should begin.
2. Choose Insert > Break.
3. Choose where the section begins: Next page, Same page, Even page or Odd page.
4. Put the cursor in the section and change its settings.

Format > Section has the rest of its settings:

| Group | What you can set |
|---|---|
| Section | Where it begins: Same page, New column, New page, Odd page or Even page; the number of columns and the space between them |
| Page numbers | Start at: Continue or a number; the number style |
| Line numbers | See [Number the lines](#number-the-lines) |
| Footnotes | Foot of page or End of section |

### Text in columns

1. Put the cursor in the section, or [begin a new one](#divide-a-document-into-sections) with Same page.
2. Choose Format > Section and set Columns.

Half an inch is left between the columns; Space between changes it. To go on at the top of the next column, choose Insert > Break and then Column.

Layout view shows the columns side by side. Draft shows them as one long column.

### Number the pages

1. Choose Insert > Page Numbers.
2. Set Show at to Top of page or Bottom of page.
3. Choose where to align the number: Left margin, Center, Right margin or a distance From left edge.

Style chooses between 1 2 3, Roman numerals and letters. Start at is Continue or a number. None takes the numbers away. Page numbers show in Layout view, in Print Preview and on paper.

For words beside the number, use a [header or footer](#headers-and-footers).

### Headers and footers

A header is text at the top of every page, and a footer at the bottom.

1. Type it as a paragraph of its own, where the pages begin that should have it.
2. With the cursor in it, choose Format > Header/Footer.
3. Set Paragraph to Header or Footer.
4. Choose the pages: First page, Odd pages, Even pages. At least one must be on.

Distance from edge says how far it is from the top or bottom of the paper. It belongs to the section. Align at chooses the left margin or the edge of the paper.

In Draft it stays where you typed it, marked H or F. Layout view shows it on every page. Body text makes it an ordinary paragraph again.

### Number the lines

1. Choose Format > Section.
2. Switch Number lines on.

Restart begins again with each page or section, or never. Count by `5` numbers every fifth line. Distance from text says where the numbers stand.

Layout view, Print Preview and paper show them. Line Numbers in Preferences is something else: it shows the line of the cursor in the status bar.

### Put a paragraph in a frame

A frame stands at a fixed place on the page, and the text flows around it. Use one for a heading across two columns, or for a picture beside the text.

1. Put the cursor in the paragraph and choose Format > Position.
2. Horizontal place: Left, Center, Right, Inside, Outside or a measurement. It is measured from the Column, the Margins or the Page.
3. Vertical place: Top, Center, Bottom or a measurement, from the Margins or the Page.
4. Paragraph width: One column, Two columns, Between margins, Picture width or a measurement.

Distance from text keeps the rest away from it. Set Vertical place to In line to make it an ordinary paragraph again. A header or footer can't be a frame.

Layout view shows the frame in its place.

## 7. Styles

### What styles are

A style is a set of looks with a name and a key, such as one for headings. Use it wherever you need these looks. If you change the style later, all text with it changes too.

Styles are kept in a style sheet, a file that ends in `.STY`. Several documents can share one. Keep it with your documents when you move them to another PC.

A new document can use the sheet Normal, with styles for text, headings and more. You are offered it the first time you use a style.

| Kind | Applies to |
|---|---|
| Character | The selected letters, or those you type next |
| Paragraph | The paragraph with the cursor, or all that the selection touches |
| Section | The sections that the selection touches |

### Apply a style

1. Put the cursor in the paragraph, or select the text.
2. Choose Format > Apply Style.
3. Choose a style, or type its key, and press Enter.

With the mouse, click the style in the status bar.

### Make a style from your text

1. Give a paragraph the looks that you want, and leave the cursor in it.
2. Choose Format > Record Style.
3. Choose the Kind, a Style name and a Key.
4. Type a Remark that says what it is for, and choose Record.

The names come from a fixed list, so the remark is your own name for it, with up to 28 letters. A key has one or two letters or digits. A key with one letter can't begin another: N and NO don't go together.

This makes the style but doesn't apply it.

### Change or delete a style

Choose Format > Define Styles.

- **List** chooses the style to work on.
- **Add** makes a new, plain one.
- **Change** changes its key, its remark and its looks. Its buttons lead to the boxes for letters, paragraphs, tabs, borders and pages. Cursor takes over the looks of the text at the cursor.
- **Delete** removes it. A style that this document uses can't be deleted: give that text another one first.
- **Save** and **Save As** write the style sheet.

Undo works for changes of styles too.

### Attach another style sheet

Choose Format > Attach Style Sheet, then:

- **Attach** chooses a `.STY` file. If you type a new name, you are offered an empty sheet.
- **Normal** goes back to the sheet Normal.
- **Detach** removes the sheet from the document.

If the sheet of a document is missing, you can put the file back, or choose Use Normal. Then the document uses Normal from now on.

### Save a style sheet

Changes of a sheet aren't in the document but in the sheet's own file. You are asked about them when you save, leave or change the sheet:

- **Update** changes the file. Other documents with this sheet change too.
- **Save as new** makes another file for this document. Save the document as well, because it now names another sheet.
- **Don't save** gives up the changes, and **Cancel** goes back.

Normal itself is protected: the program offers you a new sheet instead. Only Save As with the name `NORMAL.STY` replaces it, after a warning. Sheets have backups, as documents do.

## 8. Notes, pictures and other files

### Footnotes

1. Put the cursor behind the word and choose Insert > Footnote.
2. The number appears, and the cursor goes to the note. Type its text.
3. Choose Insert > Leave Footnote to go back.

The numbers are kept in order by themselves. To remove a note, delete its number in the text. A double-click on a number goes to the note, or back.

On paper a note stands at the foot of its page, or of its column. A long one goes on in the next. For notes at the end of the section, choose that in Format > Section. In Draft all notes are at the end of the text.

### Annotations

An annotation is a remark, for example for somebody who works on the text with you.

1. Choose Insert > Annotation.
2. Type Your mark, such as your initials. Include the date and the time if you like.
3. Type the remark, then choose Insert > Leave Annotation.

It works as a footnote does, and they share their numbers. The box remembers your choices until you leave the program.

### Name a place with a bookmark

1. Put the cursor at the place, or select the text.
2. Choose Insert > Bookmark.
3. Type a name and choose Add.

A name begins with a letter and has only letters, digits and `_`. To go there, choose the name in the same box and then Go To, or use [Edit > Go To](#go-to-a-page-or-a-note).

If you add a name that exists already, the bookmark moves here. Delete removes the bookmark, not the text.

### Insert another file

Choose Insert > File and then the file. Everything in it is put in at the cursor, with its looks, notes and sections. The other file doesn't change.

The last part of it takes the page settings of the place where you put it. If the two documents have different style sheets, read what the program says: not all styles can be put together.

### Pictures

1. Choose Insert > Picture and then the file.
2. Set its Width or Height. Keep proportions changes the other one with it.
3. Choose OK.

The kinds are Capture, PCX, TIFF, Lotus PIC, HPGL, Postscript and print file. If the program doesn't know the kind of your file, choose it.

The document holds only a link to the picture, so keep the file with the document. While you write, you see a box with the name. [Print Preview](#see-the-printed-pages) and PDF files show the picture if they know its kind; otherwise the box stays.

## 9. Index and table of contents

### Make an index

First mark the words, then make the index.

1. Select a word, such as `apples`, and choose Insert > Index Entry. Press Enter.
2. Repeat this for each word that should be in the index.
3. Choose Insert > Index and press Enter. The index appears at the end of the document.

To put an entry below another one, type the main word in Entry and the other in Below main entry: `Fruit` and `Pears`.

You can choose how the page numbers stand (at the right edge, with dots, or after a comma), how far each level is indented, and whether main entries begin with a capital. Mark only words in the text itself, not in notes.

### Make a table of contents

First mark the headings, then make the table.

1. Put the cursor in a heading and choose Insert > Heading.
2. Choose Main heading, or Level 2 to 9 for one below it, and press Enter.
3. Repeat this for each heading.
4. Put the cursor where the table should be, and choose Insert > Table of Contents. Press Enter.

Marking a heading doesn't change its looks. For those, use a [style](#apply-a-style). Not in the contents takes the mark away.

### Update the index or the contents

They don't change while you write. When you have finished, choose Insert > Index or Insert > Table of Contents again. The new one takes the place of the old.

The marks `.i.` and `.c.` in the text belong to these lists, and so do the marks around a finished list. They are [hidden text](#hide-text) and don't print. Leave them there, and make them only with the commands: typed ones don't work.

## 10. Printing

### See the printed pages

Choose File > Print Preview.

| Key | Does |
|---|---|
| PgUp, PgDn, arrows | Move |
| Home, End | Go to the first or last page |
| W | Changes between the whole page and its full width |
| Esc | Closes the preview |

In a long document the pages are still being counted while you look. End waits for that; Esc stops the waiting.

View > Preferences > Preview Screen makes it quicker or finer. Quick draws letters less evenly and pictures more coarsely. On DOS you can also choose a larger screen. A test picture shows first: press Enter if you can read it, or wait and the old screen comes back.

If you see only text, the bottom line says why.

### Real pages in a Linux terminal

Print Preview can show real pages only in a terminal that can show pictures. This is called Sixel. The program finds out by itself.

| Terminal | Shows real pages |
|---|---|
| foot, on a Wayland desktop | Yes; tried on a Raspberry Pi 400 |
| Konsole, WezTerm, mlterm | Current versions should |
| xterm | Usually, if started as `xterm -ti vt340` |
| Windows Terminal, over SSH | From version 1.22 |
| The Raspberry Pi's usual terminal, GNOME Terminal, Alacritty, kitty | No |

On a Raspberry Pi, Debian or Ubuntu, this installs and starts foot:

```
sudo apt install foot
foot
```

Over SSH, the terminal in front of you is the one that counts. Without such a terminal, [save the pages as PDF](#save-as-pdf) and look at them in a PDF reader.

### Choose a printer

Choose File > Printer Setup and a printer. This decides which fonts there are and how wide their letters are, and so where lines and pages end.

- **PDF** has Courier, Helvetica and Times. The program starts with it. Keep it for today's printers on Windows and Linux.
- **Tandy DMP133** is Radio Shack's dot-matrix printer DMP-133, with its own Pica, Elite, Condensed and near letter quality (NLQ) fonts. See [Print on a Tandy DMP-133](#print-on-a-tandy-dmp-133).
- **TTY** is a plain printer with letters of one width, as on a typewriter. Choose it to see where the lines end when you [print on paper](#print-on-paper).

### Lines that end as on paper

With View > Printed Line Breaks on, lines on the screen end where they end on paper. As letters on the screen are all equally wide, such a line can run into the margin.

Switch it off if you would rather have all lines within the margins. With TTY it makes no difference. If there is too little memory, the program does without it.

### Save as PDF

1. Choose File > Save as PDF.
2. Accept the name, or type another, and press Enter.

The file has fonts, borders and pictures. On Windows and Linux you can also [print](#print-on-paper) such pages directly. From DOS, take the PDF file to another computer and print it there.

If it takes longer than a second, a box shows how far it is and about how long is left. Esc stops it, and no file is left behind. This doesn't save the document itself.

### Print on paper

File > Print uses the printer's own fonts if you chose one that has them, such as the [Tandy DMP-133](#print-on-a-tandy-dmp-133). On Windows and Linux, with PDF chosen in [Printer Setup](#choose-a-printer), it prints with fonts, shading and pictures on today's printers. Otherwise it prints plain text, which almost any older printer can do, without fonts, shading and pictures.

1. Choose File > Print.
2. Set Where to. On DOS it lists the ports, LPT1 to LPT3 and COM1 to COM4. On Windows and Linux it lists your printers, the usual one first. The last choice is File.
3. Choose the number of copies and the pages: All, This page, or From and To.
4. Press Enter.

The line at the bottom of the box says how it will print. The next two are only for plain text, and the box shows them only when it will print that:

**Letters:** Plain ASCII works on every printer, and prints `e` for `é`. IBM PC keeps accents and lines, if your printer has these letters.

**Bold and underline:** Left out, or By backspace. Then the printer strikes bold letters twice and puts `_` under underlined and italic ones. Daisywheel printers and most dot-matrix printers can do that.

Plain text has ten letters to an inch, so lines and pages can end elsewhere than on your screen. To see them as they will be, choose [TTY](#choose-a-printer) first.

A file gets the ending `.PRN`. An empty From means the first page, and an empty To the last.

### Print on a Tandy DMP-133

1. Set the switches of the printer: 2, 3 and 7 on, all others off. Switch it off before you change them.
2. Turn the paper until a fold is at the print head. Do so again after a print that stopped partway.
3. Choose File > Printer Setup and Tandy DMP133.
4. Choose File > Print.

These settings are for Letter paper and the parallel port. The font list then offers the printer's own fonts:

- **Pica, Elite and Condensed:** 10, 12 and 17 letters to an inch. Quick, for drafts.
- **Pica NLQ and Elite NLQ:** the same widths, but slower and nicer. Text in Times or Helvetica prints in Pica NLQ.
- **Wide:** letters of double width, for headings.

Letters have only one height, so a larger size gets more space but not larger letters. The printer has few accented letters: `é` prints as `e`, but `ñ`, `ß`, `½` and `°` are there.

The left edge of the printing is half an inch from the paper's edge. If margins come out wrong, change `paper-start` in the file `printers/dmp133.epf`.

Don't print to this printer with TTY and By backspace: it takes the letter after a backspace for a distance.

See also: [Font and size](#font-and-size), [Print on paper](#print-on-paper)

### Set up a serial printer

The first time you print to a COM port, a box asks how the printer talks. Later the button Serial Port opens it. Everything must be as it is set on the printer; see its switches or its manual.

| Setting | Choices |
|---|---|
| Speed | 300 to 19200 |
| Data bits | 8 or 7. IBM PC letters need 8 |
| Parity | None, Even or Odd |
| Stop bits | 1 or 2 |
| Printer says wait | By cable, or XON/XOFF |

A printer is slower than the port, so it must be able to say "wait". **By cable** needs a cable with the wires for DSR and CTS. **XON/XOFF** works with any cable: the printer sends a sign instead.

If wrong letters come out, or none, one of these is wrong. The program remembers the settings of each port.

### If the printer doesn't print

- **It is off, off line or out of paper:** a box says so. Mend it and choose Try Again.
- **It stops in the middle:** the program waits and goes on where it was. Esc gives up.
- **It goes on after Esc:** it prints what is in its own memory. The program offers to push out the paper.
- **Nothing comes out at a serial port:** with XON/XOFF the program can't tell whether the printer is on, and what is sent to a printer that is off is lost. If the printer said "wait" and was switched off since, choose Send Anyway.
- **A printer on Linux takes only its own codes:** it is set up without a driver, and would print pages with fonts as nonsense. Choose its kind in [Printer Setup](#choose-a-printer), or TTY for plain text.
- **A job waits on Windows or Linux:** the system keeps it. Look at the system's own list of print jobs, also to delete it.
- **Another program uses the port,** such as the driver of a serial mouse: you are asked before the program takes it. It gives it back afterwards.

`Sent to LPT1`, or to a printer's name, means that the printer or the system took everything, not that it is on paper yet.

## 11. Settings

### Choose what the screen shows

Choose View > Preferences. Space changes a check box, and so does its marked letter.

| Setting | Shows |
|---|---|
| Tabs, Paragraph Marks, Spaces | Marks for what you can't see otherwise: arrows, `¶` and dots. They don't print |
| Hidden Text | [Hidden text](#hide-text) |
| Show All | All four of these |
| Menu, Window Borders, Message Bar | Parts of the window. Without them there is more room for text. Esc and F10 still open the menus |
| Horizontal, Vertical | The scroll bars |
| Show Line Numbers | The line of the cursor in the status bar |
| Show splash screen | The typewriter at the start |
| Mouse | Lets you use the mouse |

On Windows, hold Ctrl and turn the wheel to make the letters larger or smaller.

In a Linux terminal, hold Shift to select text as the terminal does. If that doesn't work, switch Mouse off and start again.

### Change the colors

1. Choose View > Preferences and then Colors.
2. Choose one of the 23 schemes. The screen shows it at once.
3. To change a single part, choose it in Part. Letters a to p choose its color, and with Shift its background.
4. Choose OK.

Click a color for the letters, or Shift+click it for the background. Bold and underlined text can also be the Same as document text: press s. Reset this part puts back the scheme's color.

If letters and background have the same color, OK doesn't work. Hard to read is only a warning. The colors are kept even if you then leave Preferences with Cancel.

### The settings file

The program keeps your choices in the file `ep.ini`:

| System | Where |
|---|---|
| DOS | Beside `EP.EXE` |
| Windows | Beside `EP.EXE`. If Windows allows no writing there, as in Program Files: in `Electric Platen` in your user folder |
| Linux | `~/.config/electric-platen/ep.ini`, or in the folder that `XDG_CONFIG_HOME` names |

You rarely need to open it. If you do, leave the program first. It has one setting in each line:

```ini
# Lines like this one are remarks.
splash_screen = off
mouse = off
printer = PDF
com1 = 9600,8,None,1,By cable
```

- Write names of settings in small letters. `on`, `true` and `1` mean the same, and so do `off`, `false` and `0`.
- A wrong value counts as the usual one. If a setting is there twice, the last one counts.
- `printer` is the name in Printer Setup, not the name of a file.
- To go back to the usual settings, delete the file.

`Cannot save preferences` means that the choice works now but couldn't be written. Look whether the folder is protected.

## 12. If something goes wrong

### What a message means

| Message | What to do |
|---|---|
| The screen must have at least 80 columns and 25 rows. | Make the terminal larger and start again |
| Select some text first: hold Shift and move the cursor. | [Select the text](#select-text), then cut or copy |
| Nothing has been cut or copied yet. | Copy something first |
| This code page has no such letter. | The document can't hold this letter. Use another |
| That would mix a footnote with other text. | Select only text in the note, or only text outside it |
| There isn't enough memory or disk space for that. | Make room on the disk, or do it in smaller parts |
| The file is protected against writing. | Save it under another name |
| The file couldn't be written. The disk may be full or protected. | Look at the disk, or save it somewhere else |
| Part of the document couldn't be read from the disk. | Put the disk back. Keep the original file |
| Word file limitations, Plain text limitations | See [If the program warns about a file](#if-the-program-warns-about-a-file) |
| A style sheet cannot be read | Put the `.STY` file back, or [choose Use Normal](#attach-another-style-sheet) |
| A stop already occupies the new position | Choose another position |
| Choose at least one page for the header or footer. | Switch on First, Odd or Even pages |
| Margins or columns leave no room for text | Make the margins smaller, or use fewer columns |
| Style properties cannot be changed | Put its sheet back, or use another style |

### If a disk is missing

The program reads a document from the disk while you work. Leave a floppy in the drive while its document is open.

If you are asked to put a disk back, put in the same one and press Enter. Esc gives up, and then a part of the document may be missing. Don't save it over the original.

### After a crash or a power cut

Your last saved version is on the disk, and the one before it in the `.BAK` file. What you typed since is lost.

While it works, the program keeps files such as `EPTMP001.TMP` in the folder that `TEMP` or `TMPDIR` names, or in the current one. It deletes them when you leave. After a crash you can delete them yourself, but not while the program runs. They aren't documents.

If it was saving just then, there may be a file such as `EPSAV001.TMP` beside your document. Keep it and the `.BAK` file until you have seen that the document is all right.

### What isn't there yet

- The own fonts of older printers other than the Tandy DMP-133.
- Pictures in Draft and Layout view.
- More than one document at a time.

## 13. Reference

### All commands

Choose a command to read about it.

| Command | Does |
|---|---|
| **File** | |
| [New](#open-a-document) | Begins an empty document |
| [Open](#open-a-document) | Opens a file |
| [Save](#save-a-document) | Saves the document |
| [Save As](#save-as-plain-text) | Saves it under another name or as text |
| [Save as PDF](#save-as-pdf) | Makes a PDF file |
| [Print](#print-on-paper) | Prints on paper or to a file |
| [Print Preview](#see-the-printed-pages) | Shows the printed pages |
| [Printer Setup](#choose-a-printer) | Chooses the printer |
| [Exit](#leave-the-program) | Leaves the program |
| **Edit** | |
| [Undo, Redo](#undo-a-mistake) | Take back a change, or bring it back |
| [Cut, Copy, Paste](#move-and-copy-text) | Move or copy text |
| [Select All](#select-text) | Selects the whole text |
| [Search, Find Next](#find-text) | Find words |
| [Replace](#replace-text) | Finds and changes words |
| [Go To](#go-to-a-page-or-a-note) | Goes to a page, section, note or bookmark |
| **View** | |
| [Layout](#choose-draft-or-layout-view) | Changes between Draft and Layout |
| [Printed Line Breaks](#lines-that-end-as-on-paper) | Ends lines as on paper |
| [Ruler](#set-tabs-on-the-ruler) | Shows the ruler |
| [Ribbon, Status Bar](#what-is-on-the-screen) | Show these bars |
| [Preferences](#choose-what-the-screen-shows) | Changes the screen |
| **Insert** | |
| [Break](#begin-a-new-page) | Begins a page, column or section |
| [Footnote](#footnotes) | Adds a footnote |
| [File](#insert-another-file) | Puts in another file |
| [Bookmark](#name-a-place-with-a-bookmark) | Names a place |
| [Page Numbers](#number-the-pages) | Numbers the pages |
| [Annotation](#annotations) | Adds a remark |
| [Picture](#pictures) | Puts in a picture |
| [Index Entry, Index](#make-an-index) | Mark words, make the index |
| [Heading, Table of Contents](#make-a-table-of-contents) | Mark headings, make the table |
| **Format** | |
| [Character](#other-looks-for-letters) | Changes the looks of letters |
| [Font, Size](#font-and-size) | Choose font and size |
| [Paragraph](#align-text) | Alignment, indents, spacing |
| [Tabs](#set-tab-stops) | Sets tab stops |
| [Tabs on Ruler](#set-tabs-on-the-ruler) | Sets them on the ruler |
| [Borders](#borders-and-shading) | Lines and shading |
| [Section](#divide-a-document-into-sections) | Columns, line and page numbers |
| [Margins](#paper-and-margins) | Paper and margins |
| [Header/Footer](#headers-and-footers) | Text on every page |
| [Position](#put-a-paragraph-in-a-frame) | Puts a paragraph in a frame |
| [Define Styles](#change-or-delete-a-style) | Changes, deletes and saves styles |
| [Record Style](#make-a-style-from-your-text) | Makes a style from your text |
| [Apply Style](#apply-a-style) | Gives text a style |
| [Attach Style Sheet](#attach-another-style-sheet) | Chooses the style sheet |
| **Utilities** | |
| [Spelling](#check-spelling) | Checks spelling; opens the Spelling box |
| [Word Count](#count-words) | Counts pages and words |
| **Help** | |
| [Manual, Keys, About](#get-help) | Help and the version |

### All keys

In a Linux terminal, a key works only if the terminal passes it on.

| Key | Does |
|---|---|
| **Move and select** | |
| Arrows | One letter or line |
| Ctrl+Left, Ctrl+Right | One word |
| Home, End | Ends of the line |
| PgUp, PgDn | One screen |
| Ctrl+Home, Ctrl+End | Ends of the document |
| Shift and these keys | Select |
| Ctrl+A | Select everything |
| **Edit** | |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+X, Ctrl+C, Ctrl+V | Cut, copy, paste |
| Ctrl+F, F3 | Find, find next |
| Ctrl+H | Replace, on DOS and Windows |
| Ctrl+G or F5 | Go to |
| F7 | [Check spelling](#check-spelling) |
| **Letters** | |
| Ctrl+B, Ctrl+T | Bold, italic |
| Ctrl+I | Italic, on DOS |
| Ctrl+U, Ctrl+D | Underline, double underline |
| Ctrl+K | Strikethrough |
| F2, F4 | Font, size |
| **File and view** | |
| Ctrl+N, Ctrl+O | New, open |
| Ctrl+S, Ctrl+Q | Save, exit |
| Ctrl+L | Draft or Layout view |
| F1 | List of keys |
| Esc or F10 | Menus. On DOS also Alt alone |
| Alt and a letter | Opens that menu |

Print Preview, the manual, the ruler and boxes have keys of their own. The bottom line shows them. See [Use boxes and lists](#use-boxes-and-lists).

### All mouse actions

| Do this | To |
|---|---|
| **In the text** | |
| Click | Put the cursor there |
| Drag | Select text |
| Shift+click | Select up to there |
| Double-click a word | Select it |
| Double-click the number of a note | Go to the note, or back |
| Turn the wheel | Scroll |
| Ctrl and the wheel | Change the size of the letters, on Windows |
| **Around the text** | |
| Click an arrow of a scroll bar | Scroll a little |
| Click beside its thumb | Scroll by a screen |
| Drag its thumb | Go anywhere |
| Click font, size or a button in the ribbon | Change the looks |
| Click the style in the status bar | Choose a style |
| Click the ruler | Set a left tab stop |
| Drag a stop, or drag it off the ruler | Move it, or remove it |
| Double-click the ruler | Open the Tabs box |
| Click the x in the title | Close the document |
| **In menus and boxes** | |
| Click a menu, then a command | Do it. Dragging works too |
| Click outside a menu or list | Close it |
| Double-click a file, folder or bookmark | Open it, or go there |

## Index

**A**

- American English: [Check spelling](#check-spelling)
- Adding your own words: [Check spelling](#check-spelling)

- About Electric Platen: [Get help](#get-help)
- Adding a remark: [Annotations](#annotations)
- Aligning text: [Align text](#align-text); [Set tab stops](#set-tab-stops)
- Alt key: [Use the menus](#use-the-menus); [All keys](#all-keys)
- Annotations: [Annotations](#annotations); [Go to a page or a note](#go-to-a-page-or-a-note)
- ASCII letters: [Print on paper](#print-on-paper)
- Attaching a style sheet: [Attach another style sheet](#attach-another-style-sheet)

**B**

- Backspace: [Type and correct text](#type-and-correct-text)
- Backup (.BAK): [Get an older version back](#get-an-older-version-back)
- Binding, space for: [Paper and margins](#paper-and-margins)
- Bold: [Bold, italic and underline](#bold-italic-and-underline); [Print on paper](#print-on-paper)
- Bookmarks: [Name a place with a bookmark](#name-a-place-with-a-bookmark); [Go to a page or a note](#go-to-a-page-or-a-note)
- Borders: [Borders and shading](#borders-and-shading)
- Bottom line: [What is on the screen](#what-is-on-the-screen)
- Boxes, using: [Use boxes and lists](#use-boxes-and-lists)
- Breaks: [Begin a new page](#begin-a-new-page); [Text in columns](#text-in-columns); [Divide a document into sections](#divide-a-document-into-sections)
- Build number: [Get help](#get-help)

**C**

- Capitals: [Check spelling](#check-spelling); [Other looks for letters](#other-looks-for-letters); [Find text](#find-text)
- Change All: [Check spelling](#check-spelling)
- Case, matching: [Find text](#find-text)
- Centering: [Align text](#align-text)
- Centimeters: [Type measurements](#type-measurements)
- Character format: [Other looks for letters](#other-looks-for-letters)
- Clipboard: [Move and copy text](#move-and-copy-text)
- Closing a document: [Leave the program](#leave-the-program)
- Colors: [Change the colors](#change-the-colors); [Borders and shading](#borders-and-shading)
- Columns: [Text in columns](#text-in-columns); [Set tab stops](#set-tab-stops)
- COM port: [Set up a serial printer](#set-up-a-serial-printer); [Print on paper](#print-on-paper)
- Commands, list of: [All commands](#all-commands)
- Contents, table of: [Make a table of contents](#make-a-table-of-contents); [Update the index or the contents](#update-the-index-or-the-contents)
- Copies, number of: [Print on paper](#print-on-paper)
- Copying text: [Move and copy text](#move-and-copy-text)
- Correcting text: [Type and correct text](#type-and-correct-text); [Undo a mistake](#undo-a-mistake)
- Counting words: [Count words](#count-words)
- Crash: [After a crash or a power cut](#after-a-crash-or-a-power-cut)
- Cursor, moving: [Move through the text](#move-through-the-text)
- Cutting: [Move and copy text](#move-and-copy-text)

**D**

- Daisywheel printer: [Print on paper](#print-on-paper)
- Date in an annotation: [Annotations](#annotations)
- Decimal tab stops: [Set tab stops](#set-tab-stops)
- Deleting text: [Type and correct text](#type-and-correct-text); [Replace text](#replace-text)
- Disk missing: [If a disk is missing](#if-a-disk-is-missing)
- Disk protected or full: [What a message means](#what-a-message-means)
- .DOC files: [Open a document](#open-a-document); [Save a document](#save-a-document)
- Dot-matrix printer: [Print on a Tandy DMP-133](#print-on-a-tandy-dmp-133); [Print on paper](#print-on-paper)
- Double spacing: [Space between lines and paragraphs](#space-between-lines-and-paragraphs)
- Double underline: [Bold, italic and underline](#bold-italic-and-underline)
- Draft view: [Choose Draft or Layout view](#choose-draft-or-layout-view)

**E**

- Entry in the index: [Make an index](#make-an-index)
- ep-words.txt: [Check spelling](#check-spelling)
- ep.ini: [The settings file](#the-settings-file)
- Error messages: [What a message means](#what-a-message-means)
- Exit: [Leave the program](#leave-the-program)

**F**

- Facing pages: [Paper and margins](#paper-and-margins)
- Files, inserting: [Insert another file](#insert-another-file)
- Files, opening: [Open a document](#open-a-document)
- Files, saving: [Save a document](#save-a-document)
- Finding text: [Find text](#find-text)
- First line indent: [Indent a paragraph](#indent-a-paragraph)
- Fonts: [Font and size](#font-and-size); [Choose a printer](#choose-a-printer)
- Footers: [Headers and footers](#headers-and-footers)
- Footnotes: [Footnotes](#footnotes); [Go to a page or a note](#go-to-a-page-or-a-note)
- Frames: [Put a paragraph in a frame](#put-a-paragraph-in-a-frame)

**G**

- Going to a place: [Go to a page or a note](#go-to-a-page-or-a-note)
- Gutter: [Paper and margins](#paper-and-margins)

**H**

- Hanging indent: [Indent a paragraph](#indent-a-paragraph)
- Headers: [Headers and footers](#headers-and-footers)
- Headings: [Make a table of contents](#make-a-table-of-contents); [Keep lines together](#keep-lines-together); [What styles are](#what-styles-are)
- Help: [Get help](#get-help)
- Hidden text: [Hide text](#hide-text); [Choose what the screen shows](#choose-what-the-screen-shows)

**I**

- Ignore All: [Check spelling](#check-spelling)

- IBM PC letters: [Print on paper](#print-on-paper)
- Inches: [Type measurements](#type-measurements)
- Indents: [Indent a paragraph](#indent-a-paragraph)
- Index: [Make an index](#make-an-index); [Update the index or the contents](#update-the-index-or-the-contents)
- Initials: [Annotations](#annotations)
- Italic: [Bold, italic and underline](#bold-italic-and-underline)

**J**

- Joining documents: [Insert another file](#insert-another-file)
- Justified text: [Align text](#align-text)

**K**

- Keeping lines together: [Keep lines together](#keep-lines-together)
- Keys, list of: [All keys](#all-keys)

**L**

- Layout view: [Choose Draft or Layout view](#choose-draft-or-layout-view)
- Leaders in tabs: [Set tab stops](#set-tab-stops)
- Leaving the program: [Leave the program](#leave-the-program)
- Letter, writing a: [Write your first letter](#write-your-first-letter)
- Limitations of a file: [If the program warns about a file](#if-the-program-warns-about-a-file)
- Line breaks: [Lines that end as on paper](#lines-that-end-as-on-paper)
- Line numbers: [Number the lines](#number-the-lines); [Choose what the screen shows](#choose-what-the-screen-shows)
- Line spacing: [Space between lines and paragraphs](#space-between-lines-and-paragraphs)
- Lines around text: [Borders and shading](#borders-and-shading)
- Linux: [Real pages in a Linux terminal](#real-pages-in-a-linux-terminal)
- Lists with numbers: [Indent a paragraph](#indent-a-paragraph)
- LPT port: [Print on paper](#print-on-paper)

**M**

- Margins: [Paper and margins](#paper-and-margins)
- Measurements: [Type measurements](#type-measurements)
- Memory: [What a message means](#what-a-message-means)
- Menus: [Use the menus](#use-the-menus); [All commands](#all-commands)
- Messages: [What a message means](#what-a-message-means)
- Mirror margins: [Paper and margins](#paper-and-margins)
- Mouse: [All mouse actions](#all-mouse-actions); [Choose what the screen shows](#choose-what-the-screen-shows)
- Moving text: [Move and copy text](#move-and-copy-text)

**N**

- New document: [Open a document](#open-a-document)
- New page: [Begin a new page](#begin-a-new-page)
- Normal style sheet: [What styles are](#what-styles-are); [Save a style sheet](#save-a-style-sheet)
- Notes: [Footnotes](#footnotes); [Annotations](#annotations)
- Numbering lines: [Number the lines](#number-the-lines)
- Numbering pages: [Number the pages](#number-the-pages)

**O**

- Opening a document: [Open a document](#open-a-document)

**P**

- Page breaks: [Begin a new page](#begin-a-new-page); [Keep lines together](#keep-lines-together)
- Page numbers: [Number the pages](#number-the-pages)
- Page size: [Paper and margins](#paper-and-margins)
- Pages, counting: [Count words](#count-words)
- Paper size: [Paper and margins](#paper-and-margins)
- Paragraph marks: [Choose what the screen shows](#choose-what-the-screen-shows)
- Paragraphs: [Align text](#align-text); [Indent a paragraph](#indent-a-paragraph); [Space between lines and paragraphs](#space-between-lines-and-paragraphs)
- Pasting: [Move and copy text](#move-and-copy-text)
- PDF: [Save as PDF](#save-as-pdf); [Choose a printer](#choose-a-printer)
- Pictures: [Pictures](#pictures); [Real pages in a Linux terminal](#real-pages-in-a-linux-terminal)
- Plain text: [Save as plain text](#save-as-plain-text); [Print on paper](#print-on-paper)
- Points: [Type measurements](#type-measurements); [Font and size](#font-and-size)
- Position of a paragraph: [Put a paragraph in a frame](#put-a-paragraph-in-a-frame)
- Power cut: [After a crash or a power cut](#after-a-crash-or-a-power-cut)
- Preferences: [Choose what the screen shows](#choose-what-the-screen-shows); [The settings file](#the-settings-file)
- Preview: [See the printed pages](#see-the-printed-pages)
- Printer Setup: [Choose a printer](#choose-a-printer)
- Printer, serial: [Set up a serial printer](#set-up-a-serial-printer)
- Printing: [Print on paper](#print-on-paper); [Save as PDF](#save-as-pdf); [If the printer doesn't print](#if-the-printer-doesnt-print)

**Q**

- Question marks in a text: [If the program warns about a file](#if-the-program-warns-about-a-file)
- Quitting: [Leave the program](#leave-the-program)

**R**

- Raspberry Pi: [Real pages in a Linux terminal](#real-pages-in-a-linux-terminal)
- Recording a style: [Make a style from your text](#make-a-style-from-your-text)
- Redo: [Undo a mistake](#undo-a-mistake)
- Remarks: [Annotations](#annotations); [Hide text](#hide-text)
- Replacing text: [Replace text](#replace-text)
- Ribbon: [What is on the screen](#what-is-on-the-screen); [Font and size](#font-and-size)
- Right alignment: [Align text](#align-text)
- Roman numerals: [Number the pages](#number-the-pages)
- Ruler: [Set tabs on the ruler](#set-tabs-on-the-ruler)

**S**

- Spelling, Spelling box: [Check spelling](#check-spelling)

- Saving: [Save a document](#save-a-document); [Save as plain text](#save-as-plain-text); [Save as PDF](#save-as-pdf)
- Screen, parts of the: [What is on the screen](#what-is-on-the-screen); [Choose what the screen shows](#choose-what-the-screen-shows)
- Scrolling: [Move through the text](#move-through-the-text)
- Searching: [Find text](#find-text)
- Sections: [Divide a document into sections](#divide-a-document-into-sections)
- Selecting: [Select text](#select-text)
- Serial printer: [Set up a serial printer](#set-up-a-serial-printer)
- Settings: [Choose what the screen shows](#choose-what-the-screen-shows); [The settings file](#the-settings-file)
- Shading: [Borders and shading](#borders-and-shading)
- Sixel: [Real pages in a Linux terminal](#real-pages-in-a-linux-terminal)
- Size of letters: [Font and size](#font-and-size)
- Small capitals: [Other looks for letters](#other-looks-for-letters)
- Space between paragraphs: [Space between lines and paragraphs](#space-between-lines-and-paragraphs)
- Spelling: [What isn't there yet](#what-isnt-there-yet)
- Splash screen: [Choose what the screen shows](#choose-what-the-screen-shows)
- Starting with a document: [Open a document](#open-a-document)
- Status bar: [What is on the screen](#what-is-on-the-screen)
- Strikethrough: [Bold, italic and underline](#bold-italic-and-underline)
- Style sheets: [Attach another style sheet](#attach-another-style-sheet); [Save a style sheet](#save-a-style-sheet)
- Styles: [What styles are](#what-styles-are); [Apply a style](#apply-a-style); [Make a style from your text](#make-a-style-from-your-text); [Change or delete a style](#change-or-delete-a-style)
- Subscript and superscript: [Other looks for letters](#other-looks-for-letters)

**T**

- Table of contents: [Make a table of contents](#make-a-table-of-contents); [Update the index or the contents](#update-the-index-or-the-contents)
- Tabs: [Set tab stops](#set-tab-stops); [Set tabs on the ruler](#set-tabs-on-the-ruler)
- Temporary files: [After a crash or a power cut](#after-a-crash-or-a-power-cut)
- Text files: [Save as plain text](#save-as-plain-text); [Open a document](#open-a-document)
- Tandy DMP-133: [Print on a Tandy DMP-133](#print-on-a-tandy-dmp-133)
- TTY: [Choose a printer](#choose-a-printer); [Print on paper](#print-on-paper)
- Typing: [Type and correct text](#type-and-correct-text)

**U**

- Underline: [Bold, italic and underline](#bold-italic-and-underline); [Print on paper](#print-on-paper)
- Undo: [Undo a mistake](#undo-a-mistake)
- Unknown font: [Font and size](#font-and-size)

**V**

- View, changing the: [Choose Draft or Layout view](#choose-draft-or-layout-view)

**W**

- Wheel: [All mouse actions](#all-mouse-actions)
- Whole words, finding: [Find text](#find-text)
- Windows: [The settings file](#the-settings-file)
- Word count: [Count words](#count-words)
- Word for DOS files: [Open a document](#open-a-document); [If the program warns about a file](#if-the-program-warns-about-a-file)
- Wrapping of lines: [Type and correct text](#type-and-correct-text); [Lines that end as on paper](#lines-that-end-as-on-paper)

**X**

- XON/XOFF: [Set up a serial printer](#set-up-a-serial-printer)
