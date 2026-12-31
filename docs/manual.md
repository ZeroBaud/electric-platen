# Electric Platen user's manual

## 1. What you need

Electric Platen edits one document at a time. It reads and writes Word for DOS documents and plain text.
This manual describes version 0.6.5.

On DOS, use EP.EXE on a 386 or newer with a VGA card and 640 KB of memory. A mouse driver is optional.
On Linux, use ep in a terminal with at least 80 columns and 25 rows. The terminal must support the
program's screen controls. Keys passed through a terminal may differ from keys on a DOS keyboard.
You need a writable disk for your work and temporary files, even when the document fits on the screen.

Keep the supplied `printers` folder beside the program, or in the folder from which you start it.
Its descriptions supply the font names offered by Printer Setup. The program starts with PDF, which has Courier,
Helvetica and Times. Without that description it uses TTY. A printer choice here selects fonts; where to print is asked by File > Print.
Print Preview takes the shapes of its letters from the `fonts` folder. Keep it there too.

## 2. Start and leave

On DOS, type `EP` and press Enter. On Linux, type `build/bin/linux/ep` from the project folder.
On Windows, unpack the whole zip file into a folder of your own and double-click `EP.EXE` there.
If ep is installed elsewhere, use its path instead.
To open a document immediately, add its name: `EP LETTER.DOC` or `build/bin/linux/ep LETTER.DOC`.
A name that does not exist on the command line starts a new document with that name.
Give at most one name. An option such as `--version` is not a special command.

Without a name, a start-up screen shows a typewriter and the program's name on its paper.
It lasts about three seconds. Any key dismisses it; that key does not type into your document.
Naming a file skips this screen. Section 11 explains how to switch it off.

Use File > New or Ctrl+N for an empty document. Use File > Exit or Ctrl+Q to leave.
If you changed the document, the program asks `Save changes to ...?`.
Choose Save, Don't save to discard the changes, or Cancel to keep working.
Unsaved style sheets have their own questions, before the document question.
The x at the right of the document title closes the current document and starts an empty one.
It asks about changes too.

## 3. The screen

This is an 80-column capture of LETTER.DOC, with colors omitted. The document is a supplied example.

```text
  File   Edit   View   Insert   Format   Utilities                        Help
  Font   Fixed 10 cpi ▼   Size   18 pt    ▼          ◄  ↔  ►  ≡    B   I   U
                                   LETTER.DOC                                x
▏                          The Ribbon & Reel Company                           ↑
▏                         12 Carriage Lane, Typeville
▏      ─────────────────────────────────────────────────────────────────
▏
▏                                         December 25, 2026
▏
▏      Ms. A. Spacebar
▏      Platen Repairs
▏      7 Margin Street
▏
▏      Dear Ms. Spacebar,
▏
▏      Thank  you  for  restoring  our  office  typewriter. The carriage
▏      glides, the bell rings at the right moment, and even the letter e
▏      stands straight again.
▏
▏      We  enclose  three more machines for your attention. The enclosed
▏      list  describes  what each one needs. Please telephone before you
▏      begin if any repair costs more than the machine is worth.               ↓
▏
 Page 1 of 1   │ Line 1   Col 21            Style  Normal        ▼         PDF
 Esc  Menus    Ctrl+S  Save    Ctrl+F  Search
```

The top row is the menu bar. The ribbon below it shows the font and size at the cursor, alignment,
and bold, italic and underline controls. The title is the file name, or `(Untitled)`.
An asterisk beside it means there are unsaved document changes.

The main area starts in Draft view, one column of text with rules between the pages. Press Ctrl+L, or choose
View > Layout, to see the sheets as they will print: columns side by side, frames, headers, footers and page numbers
in their places. You can type and edit there too. Ctrl+L goes back, and Electric Platen remembers which view you like.
In both views letters are all as wide as a screen cell, whatever their font and size. Page counts can take a moment to settle in a long document.
The right scroll bar moves through the document. A horizontal bar appears when the text is too wide.

The status bar shows page, line, column, paragraph style and printer font description.
The bottom line explains a command or reports what happened. Read it when a command seems to do nothing.
View > Ruler adds a ruler above the text. View > Ribbon and Status Bar hide or show those bars.
These choices are remembered. Their defaults are ribbon and status on, ruler off.
View > Preferences controls the other screen details. Help > About Electric Platen
shows the start-up screen's typewriter and credits until a key or click.

## 4. Menus, boxes and lists

1. Press Esc or F10 to select the menu bar. On DOS you can also tap Alt.
2. Use Left and Right to choose a menu, then Down or Enter to open it.
3. Use Up and Down to choose an item. Enter carries it out. Esc cancels the menu.

Alt plus a menu letter opens it directly: F for File, E for Edit, V for View, I for Insert,
O for Format, U for Utilities and H for Help. In an open menu, type its marked item letter.
The bottom line explains grey items. Some need a selection or clipboard contents; others say
`not built yet`. A dot beside a View item means it is on.

With a mouse, press a menu title, drag to an item and release, or click the title and then an item.
You can move across the titles while holding the button. Clicking outside dismisses the menu.

In boxes, Tab and Shift+Tab move between fields and buttons. Enter normally accepts the box;
when a button has focus, it presses that button. Esc cancels. Alt plus a marked control letter
selects the control; for a check box it also changes the check.

A check box shows `[ ]` for off, `[X]` for on, and `[-]` when selected text has different settings.
Leave a mixed setting alone to preserve those differences.
A mixed check cycles through On, Off and mixed again. Returning to mixed preserves the original settings.
Space changes a check box.
A blank formatting field can likewise mean mixed values. Only changed fields affect the text.

On a check box, Up and Down also move between controls, and a marked letter needs no Alt.
Font and size rows open lists with Space. In measurement forms, Down opens a field's list;
you can also type a value. The initial field contents are selected for replacement.
Use Left, Right, Home, End, Backspace and Delete to edit within a text field.

In drop lists, Up/Down, PgUp/PgDn and Home/End move the highlight. Enter uses it and Esc cancels.
Tab or Space also accepts a highlighted choice. Typing a first letter jumps in an ordinary list.
Size lists allow a typed number instead. Click a field's arrow to open its list;
click or drag and release on a choice. The wheel scrolls a list. Clicking outside cancels a drop list.
Watch the bottom hint: special boxes such as Bookmark have their own actions.

## 5. Your first letter

1. Start without a file name. Dismiss the start-up screen. The title reads `(Untitled)`.
2. Type your address. Press Enter at the end of each address line and twice after the address.
3. Type a greeting, a blank paragraph, and your letter. Let long lines wrap by themselves.
   Press Enter only when you want a new paragraph.
4. Add a closing and your name. Use the arrow keys to return to the address.
5. Choose Format > Paragraph. Set Alignment to Right and accept with Enter.
   The paragraph moves to the right. Repeat for other address paragraphs if wanted.
6. Select a few words by holding Shift while moving with the arrows. Press Ctrl+B to make them bold.
7. Press Ctrl+S. In Save As, type `LETTER.DOC` in File name. Leave Save as set to Word.
   Choose Save. The bottom line says `Saved LETTER.DOC (Word document)` and the asterisk goes away.
8. Press Ctrl+Q when finished. If asked to save later changes, choose Save.

A new Word document starts with Fixed 10 cpi, 12 pt, left alignment and Letter paper.
Its usual margins are 1.25 inches left and right and 1 inch top and bottom.
Use Format > Margins to inspect or change them before writing a longer report.

## 6. Typing and editing

Typing inserts text at the cursor. Typing over a selection replaces it.
Enter starts a paragraph. Tab inserts a tab character, rather than a string of spaces.
Backspace removes the character before the cursor; Delete removes the one after it.
Either removes selected text. Beside a picture placeholder, deletion can remove the whole link.

Arrows move a character or screen line. Home and End go to the ends of the wrapped line.
Ctrl+Left and Ctrl+Right move by a word. PgUp and PgDn move by a screen. Ctrl+Home and Ctrl+End go to the document's ends.
Hold Shift with any of these movements to select from your starting point.
Ctrl+A selects the whole document. Moving without Shift ends selection.

Ctrl+C copies selected text to Electric Platen's clipboard. Ctrl+X cuts it.
Ctrl+V inserts the clipboard at the cursor, replacing a selection if there is one.
Formatting travels with the copied text. This clipboard is internal; it is not the terminal's clipboard.

Ctrl+Z undoes changes; Ctrl+Y restores undone changes. Formatting, insertions and style edits also
use undo. Saving a file does not make undo a way to restore an older disk backup.
Undo and redo are unavailable when there is no corresponding change.

### Finding and replacing

1. Choose Edit > Search or press Ctrl+F. Type the words to find and press Enter.
2. The first match after the cursor is selected. Press F3 for the next one.

If some words are selected when you open the box, they are already filled in. When the search reaches the end
it goes on from the beginning, and the bottom line says so. `Text not found` means there is no match anywhere.

- **Match case** finds `Platen` but not `platen`.
- **Whole word** finds `line` but not `lines`.
- **Direction** searches towards the beginning when it says Up. Space changes it.

These choices stay until you leave the program. A search looks within one paragraph at a time, so it doesn't find words
that run on from one paragraph into the next.

Edit > Go To (Ctrl+G or F5) jumps to a page, section, footnote, annotation or bookmark.
Page numbers match the status bar in the current view. A count shows its progress; Esc stops it
and leaves the cursor in place. Note numbers go to their marks in the main text; when numbering
restarts, Go To takes the next match after the cursor, wrapping to the start. Bookmarks are selected.
A number beyond the end goes to the last one. Go To remembers the last kind until you exit.

Edit > Replace also asks for the new text; on DOS Ctrl+H opens it. The box stays open while you work:

- **Find Next** selects the next match and changes nothing.
- **Replace** changes the selected match and goes to the next one.
- **Replace All** changes every match in the document and says how many. One Ctrl+Z takes them all back.

The new text gets the look of the first letter it replaces. Leave Replace with empty to delete the matches.

### Word Count

Utilities > Word Count shows pages, words, letters with and without spaces, and
nonempty paragraphs. A selection adds its own column. Footnote and annotation
words appear in a separate row and stay out of the main totals. Hidden text is
excluded. Apostrophes and hyphens stay within words; punctuation alone is not a
word. Optional hyphens are ignored, hard spaces separate words, and each date,
time or page field counts as one word. Esc cancels word counting. If pages are
still being counted, Esc stops that work and shows "at least" the pages reached.

## 7. Files

1. Choose File > Open or press Ctrl+O.
2. Type a path in File name, or Tab to the Folders list. Enter opens a folder.
3. Move to Files, choose a file, and press Enter to open it. Esc cancels.

The browser shows folders on the left and files, sizes and change dates on the right.
Use Up/Down, Home/End and PgUp/PgDn in either list. Type a letter to jump.
The Folder line shows your location. Choose Up one level in Folders to visit its parent.
The Show choices are Documents, Word, Text and All files. A filter hides names; it does not convert files.
Use All files if the file has another ending. Click a row to select it; double-click to open it.

File > Save, or Ctrl+S, keeps the current name and format. The first save asks for a name.
File > Save As asks for another name and offers Word or Text. A missing ending gets .DOC or .TXT.
Those endings also select the corresponding save format. Check both the name and Save as before accepting.
Replacing another existing file asks `Replace it?`; No is initially selected.

Word means Word **for DOS**, not Word for Windows. Use it to keep formatting, sections, note links,
bookmarks and document information. Plain text keeps words and line ends, not those features.
Saving a Word document as text asks whether to lose them; Cancel is the safe choice if you need them.
Plain text opens as UTF-8 when valid, otherwise as a DOS code page. Saving keeps the text's encoding
and line endings where supported. Letters the document cannot represent are refused while typing.
Some unsupported letters in opened text show as question marks and block saving; keep the original.

Before replacing a saved document, Electric Platen keeps the old file with a .BAK ending.
A file already named .BAK uses .BK1 as its backup. A later save replaces the earlier backup.
Copy a backup to a different name before opening it if you want to preserve it.

An opening limitations box means the program found content it cannot safely write back.
Read its list. Word saving is blocked rather than silently losing that content. Saving as plain text
is an offered escape, but loses document features. Use a different name and retain the original.
`Save cancelled; no file was written.` confirms that declining the text conversion wrote nothing.

### Seeing the printed pages

File > Print Preview shows the pages as they will print. PgUp/PgDn and the arrows move, Home and End go to the first and
last page, and W changes between the whole page and its full width. Esc closes it.

In a long document the pages are counted while you look at them: the top row says how many so far, and the total when all are
counted. End has to wait for that. A box then shows the count and goes away by itself when the last page appears; Esc stops waiting and leaves
you on the page you were on.

On Linux it needs a terminal that can show Sixel pictures, and everywhere the `fonts` folder beside the program. Without them
you see the pages as text, and the bottom line says why.

View > Preferences > Preview Screen sets how it looks. Quality is Quick, with grainy pictures and less even letters, or Fine, which
takes longer. On DOS you can also choose the screen: larger ones show more and take longer. A new screen shows a test picture first;
press Enter if you can read it, or wait and the old one comes back.

### Real pages in a Linux terminal

To show the printed pages as pictures, the terminal must have a feature called Sixel. It is part of the terminal program and can't be added to
one that lacks it. Electric Platen finds out by itself; there is nothing to set. If you see only text, use another terminal:

| Terminal | Shows real pages |
|---|---|
| foot, on a Wayland desktop | Yes; tried on a Raspberry Pi 400 |
| Konsole, WezTerm, mlterm | Current versions should |
| xterm | Usually, if started as `xterm -ti vt340` |
| Windows Terminal, over SSH | From version 1.22 |
| The Raspberry Pi's usual terminal, GNOME Terminal, Alacritty, kitty | No |

On a Raspberry Pi, Debian or Ubuntu, this installs and starts foot. Then start Electric Platen in its window:

```
sudo apt install foot
foot
```

Over SSH, the terminal on the computer in front of you is the one that counts. Without such a terminal you can still save the pages as PDF
and look at them in a PDF reader.

### Saving as PDF

File > Save as PDF writes the pages to a PDF file. It proposes the document's name with `.PDF` and asks before replacing a file.
If it takes longer than a second, a box shows the page, how much is done and about how long is left. Esc or Cancel stops it, and no file is written.
The document itself isn't saved by this. PDF files use Courier, Helvetica and Times. To see those fonts and their line breaks while
you write, choose PDF in File > Printer Setup. Esc stops a long document; no unfinished file is left.

### Printing plain text

File > Print prints the pages as plain text, in the form that almost any older printer takes. On DOS it sends them to a parallel or
serial port. On every system it can write them to a file.

- **Where to:** LPT1 to LPT3 and COM1 to COM4, as far as the PC has them, or File. EP remembers the choice. On Linux and Windows it is always a file, so the box
  doesn't ask. A file gets the document's name with `.PRN`, and EP asks before replacing one.
- **Number of copies:** 1 to 99, for a printer only.
- **Pages:** All, This page (the one with the cursor), or From ... to. Typing a number in From or To chooses the last one. An empty From is
  the first page, an empty To the last.
- **Letters:** Plain ASCII works on every printer; letters it doesn't have are replaced, such as `é` by `e`. IBM PC keeps accented letters and lines, for printers
  that have the IBM PC's letters. The bottom line says how many letters have a stand-in.
- **Bold and underline:** Left out, or By backspace: the printer goes back and strikes bold letters twice, and `_` under underlined and italic ones. Daisywheels
  and most dot-matrix printers can do that.

All letters are as wide as on a typewriter, ten to an inch, so lines and pages can end elsewhere than on the screen. To see them as they will be,
choose TTY in File > Printer Setup. Fonts, shading and pictures are left out. Esc stops a long document; no unfinished file is left.

EP looks at the printer first. If it is off, off line or out of paper, a box says so, and Try Again goes on once that is mended. If the printer stops
in the middle, EP waits and goes on where it was. A printer with its own memory still prints what it holds after Esc, so EP then offers to
push out the paper. `Sent to LPT1` means that the printer took everything, not that it is on paper already.

**Serial printers.** Before the first print to a COM port, a box asks how the printer talks. Later the button Serial Port changes it. Everything
must be the same as on the printer; its switches or manual tell. If it isn't, wrong letters or nothing at all come out.

- **Speed:** 300 to 19200 bits a second. **Data bits:** 8 or 7. **Parity:** None, Even or Odd. **Stop bits:** 1 or 2. EP proposes 9600, 8, None, 1.
  IBM PC letters need 8 data bits.
- **Printer says wait:** a printer is slower than the port, so it must be able to stop EP. By cable, EP sends only while the printer signals at both
  DSR (it is on) and CTS (it takes letters). XON/XOFF needs no such wires: the printer sends a sign for "wait" and one for "go on".

EP remembers this for each port in `ep.ini`, such as `com1 = 9600,8,None,1,By cable`. A serial port can't tell about paper. With XON/XOFF EP can't even
tell whether the printer is on: what is sent to a printer that is off is lost. If a printer that asked to wait was switched off since, choose
Send Anyway. If another program listens to the port, such as the driver of a serial mouse, EP asks before it uses it, and gives it back afterwards.

## 8. Formatting

Character changes affect selected letters, or the letters you type next if nothing is selected.
Paragraph changes affect every paragraph touched by the selection, or the cursor's paragraph.
Section changes affect the sections touched. A section is a part of the document with its own page settings.

### Letters, fonts and sizes

Format > Character offers Bold, Italic, Underline, Double underline, Strikethrough, Small capitals,
All capitals and Hidden. Position offers Normal, Superscript (+3 pt) and Subscript (-3 pt).
Font and Size choose the letters. Hidden is stored formatting; do not use it as a privacy measure.
Ctrl+B switches bold on and off, Ctrl+T italic, Ctrl+U underline, Ctrl+D double underline and Ctrl+K strikethrough.
On DOS Ctrl+I is italic too; in a terminal that is the Tab key.

Format > Font or F2 opens the font list. Format > Size or F4 opens the size list.
Choose a listed size or type one, such as `12` or `10.5`. Sizes are points, in half-point steps.
The ribbon's B, I and U buttons toggle those looks. Its four alignment buttons mean left,
center, right and justified. Justified text spreads spaces to fill lines.

File > Printer Setup selects a Printer description. Its fonts appear in the font list.
The bottom line reports `Printer fonts: ...`. An unknown stored font is labelled `Unknown font` with
its number; leaving it alone preserves it. Screen cells approximate the formatting.

### Paragraphs

Format > Paragraph offers Alignment: Left, Center, Right or Justified.
Indents has Left, Right and First line. First line is relative to the paragraph's left indent;
a negative value makes a hanging indent. Spacing has Between lines, Before the paragraph and After the paragraph.
Between lines offers Single, 1.5 lines, Double and Auto, or a typed measurement.
The two Page breaks checks keep the paragraph's lines on one page, or keep it with the next paragraph.

Measurements accept inches, `cm` and `pt`; paragraph line spacing also accepts `lines`.
For example, type `2 cm` or `18 pt`. Bare indent and margin numbers mean inches;
bare paragraph before/after numbers mean points. A rejected value leaves the box open for correction.

### Tabs and the ruler

Tabs line up text more reliably than spaces. Format > Tabs has Tab stop, Position, Line up text,
and Fill the gap with. Alignment choices are Left, Center, Right and Decimal point.
Leaders are Nothing, Dots ..., Dashes --- and Line ___.

1. Choose New in Tab stop and type a Position, such as `1.5` inches.
2. Choose an alignment and a leader, then Set.
3. Repeat for more stops, then choose OK to apply the staged changes.

Choose an existing stop to move or change it with Set. Clear removes that stop; Clear all removes all.
Cancel discards the staged changes. A paragraph can have at most 19 stops.
View > Ruler shows the current paragraph's stops. Its cell spacing is one tenth of an inch.
Left, center and right stops use corner or T-shaped marks; decimal stops show D.
Click to set a left stop, drag a stop to move it, or drag it off the ruler to remove it.
Double-click the ruler for the Tabs box.

Format > Tabs on Ruler gives you a keyboard marker. Left/Right move it; Home/End go to its bounds.
Tab/Shift+Tab visit stops. L, C, R and D set the corresponding stop at the marker.
Delete or Backspace clears the stop there. Enter applies the changes; Esc cancels.
Use the Tabs box for positions between ruler cells or for leaders.

### Borders

Format > Borders applies to paragraphs. Border offers None, Box or Some sides.
Above, Below, Left and Right choose individual sides. Line style offers Single, Bold, Double and Thick.
Line color and Shading color offer Black, Red, Green, Blue, Violet, Magenta, Yellow and White.
Amount sets shading: 0%, 10%, 25%, 50%, 75% or 100%.
The Draft screen shows an approximation of these lines and shading.

### Sections and margins

Insert > Break starts a section when you need different page settings.
Format > Section has these groups:

| Group | Controls and choices |
|---|---|
| Section | Start section: Same page, New column, New page, Odd page, Even page; Columns; Space between |
| Page numbers | Start at: Continue or a number; Number style: decimal, upper/lower Roman, upper/lower letters |
| Line numbers | Number lines; Restart: Each page, Each section, Continue; Count by; Distance from text |
| Footnotes | Place notes at: Foot of page or End of section |

Increasing columns from one can fill in a half-inch gap automatically.
Draft displays text in one long column; Layout view (Ctrl+L) shows the columns side by side.
Draft does not show all effects of numbering and footnote placement; Layout, Print Preview and PDF files place the notes.

Format > Margins has Paper (Letter, Legal, A4 or Custom), Width and Height.
Changing Width or Height selects Custom. Margins are Top, Bottom, Left and Right, plus Gutter for binding
and Mirror margins. The gutter reserves extra binding space; mirror margins describe facing pages.
Settings must leave room for text and columns. The box explains when they do not.

### Headers, footers and position

Type a header or footer as a paragraph first. Format > Header/Footer changes Paragraph to Body text,
Header or Footer. First page, Odd pages and Even pages choose where it belongs.
Changing an ordinary paragraph to running text initially selects all pages.
Distance from edge is from the top for headers and bottom for footers. Align at chooses Left margin
or Edge of paper. Distance belongs to the section. At least one page choice must be on.
Draft leaves the source paragraphs in document order, marked H or F at the left.
Layout view shows them on each page.
Type something in the final empty paragraph before making it a header or footer.

Format > Position describes a paragraph frame. Horizontal place offers Left, Center, Right, Inside,
Outside or a measurement. Measured from chooses Column, Margins or Page.
Vertical place offers In line, Top, Center, Bottom or a measurement; its reference is Margins or Page.
Paragraph width offers One column, Two columns, Between margins or Picture width, or a measurement.
Distance from text reserves space around it. In line returns it to ordinary flow.
Change a header or footer to Body text before positioning it.
Draft keeps source order; Layout view (Ctrl+L) shows the frame in its place, with the text around it.

## 9. Style sheets

A style gives a group of formatting choices a name and key. A sheet is a separate .STY file.
Keep that file with the document when moving your work to another computer.

Format > Apply Style shows names, keys, remarks and a formatting description.
Use arrows or type a style's key, then Enter. You can also click the status bar's style list.
Paragraph styles affect touched paragraphs; character styles affect selected letters or subsequent typing;
section styles affect touched sections. Apply character styles to ordinary letters, not field characters.

With no attached sheet, using styles offers the built-in Normal sheet. It includes Normal, headings,
and other styles with remarks. Opening a style box and cancelling does not attach or change anything.
A missing external sheet can offer Use Normal; accepting changes which sheet the document uses.

Format > Attach Style Sheet offers Attach, Normal, Detach and Cancel.
Attach uses the file browser; a name without an ending gets .STY. A missing file offers to create an
empty sheet immediately. That new sheet has no styles until you add them.
Normal attaches the Normal sheet; Detach removes attachment. Undo can reverse attachment, but does
not delete a sheet file you created.

Format > Record Style captures the formatting at the cursor. Choose Kind (Character, Paragraph or Section),
Style name, Key and Remark, then Record. An existing name asks before replacement.
Recording defines a style; it does not apply it to the text.
Names come from a fixed list. Use Remark as your own descriptive label, up to 28 representable characters.
Keys have one or two printable ASCII characters without spaces. They are unique without regard to case.
A single-letter key cannot also begin another key: N and NO conflict.

Format > Define Styles offers List, Add, Change, Delete, Save, Save As and Close.
List chooses a style. Add creates a plain definition. Change edits its Key and Remark and opens
Letters, Paragraph or Section controls as appropriate. Paragraph controls lead to Tabs, Borders and More;
More reaches Running or Position. Section controls lead to Page, Running and Page numbers.
Cursor takes the formatting where your document cursor stands. Cancel discards the staged change.
Delete refuses a style used by this document; give that text another style first.

Sheet changes have undo and redo and remain unsaved until you save the sheet.
Save offers Update or Save as new for an ordinary sheet. Updating affects other documents using it.
For Normal, Save offers a new sheet so Normal stays intact. Save As to NORMAL.STY can replace it,
after a separate warning. Sheet writes keep backups too.

Closing, opening another document, changing attachment or exiting asks about unsaved sheets.
Don't save gives up that sheet change; Cancel keeps you working. Save the document too if its attachment
name changed. Undoing across a sheet save can make the sheet need saving again.

## 10. Inserting things

### Breaks and notes

Insert > Break offers Page and Column, then new-section choices Next page, Same page, Even page and Odd page.
Use Up/Down and Enter, or click the choice and OK. A page break ends the current page;
a section break also starts a part with its own section settings. Breaks cannot be inserted inside notes.

Insert > Footnote adds a numbered reference after the selection or at the cursor and takes you to the note.
Type its text. The menu becomes Leave Footnote; choose it to return.
Insert > Annotation works similarly, with Your mark (for example initials), Include the date and
Include the time. Initially the mark is empty and both checks are off. Accepted choices are remembered
for later annotations in this session. Annotations share numbering with footnotes.
Inside an annotation, choose Leave Annotation. Double-clicking a note reference or its number at the
note goes to the other end. Draft shows the notes at the end of the text. In Layout, Print Preview and PDF files a note stands at the
foot of the page or column that has its number, or behind its section if Format > Section says so. A long one goes on in the next
column or page.

### Files and bookmarks

Insert > File opens a browser and inserts another document here, including supported formatting,
notes and sections. It does not switch the document you are editing. The final inserted part takes
the surrounding section settings. Keep originals when combining documents with different style sheets;
read any refusal or warning rather than assuming styles can always be combined.

Insert > Bookmark names a place or selection. Type a name and choose Add.
Start the name with a letter. Use only letters, digits and underscores after it; spaces are refused.
Adding an existing name moves that bookmark here. The list shows names and nearby text.
Choose a name and Go To, or double-click its row, to return. Delete removes the bookmark, not its words.
With the list focused, Enter goes to the chosen bookmark and Delete removes it. Esc closes the box.

### Page numbers and pictures

Insert > Page Numbers edits the touched sections. Show at offers None, Top of page and Bottom of page.
Distance is from that edge. Align at offers Left margin, Center, Right margin and From left edge;
the latter has a measurement field. Style offers decimal, upper/lower Roman and upper/lower letters.
Start at accepts Continue or a number. Enabling a new number initially chooses Center.
The numbers show in Layout view (Ctrl+L), not in Draft.

Insert > Picture selects a file and then offers Kind of picture, Width, Height and Keep proportions.
A recognised file's dimensions supply proportions. Changing one dimension adjusts the other while
that check is on. Choose the kind explicitly when it cannot be detected.
Kind choices are Capture, PCX, TIFF, Lotus PIC, HPGL, Postscript and print file.
The document stores a link to the picture file. Keep that file available with the document.
Draft shows a box and file name in the picture's place, rather than its artwork.

### An index

1. Write a paragraph containing `apples`. Select that word.
2. Choose Insert > Index Entry. Entry starts with the selected words. Leave Below main entry empty
   and choose OK. A `.i.` mark records the index entry beside the text.
3. Mark `pears` elsewhere in the same way. To group an entry, set Entry to `Fruit` and
   Below main entry to `Pears`. This makes Pears a subentry of Fruit.
4. Choose Insert > Index. Initially it puts the index At the end, with page numbers at the Right edge,
   Indent each level at 0.2 inches and Capitalize main entries on. Choose OK.
5. Edit your document, then choose Insert > Index again to replace the earlier generated index.

Page number choices for an index are Right edge, Right, dotted and After a comma.
Place offers At the cursor or At the end when making a new index.
Mark words in the body text, outside generated lists and notes.
If nothing is marked, the box tells you to use Index Entry first.

### A table of contents

1. Write `Growing fruit` as its own paragraph. Put the cursor there and choose Insert > Heading.
2. Leave This paragraph is at Main heading and choose OK.
3. Write `Apples` in another paragraph. Use Heading again and choose Level 2.
4. Put the cursor where you want the contents, then choose Insert > Table of Contents.
5. Initially Page numbers is Right, dotted, Indent each level is 0.4 inches and Place is At the cursor.
   Choose OK. The list includes the two headings and their page numbers, with Apples indented.
6. After changing headings or pagination, run Table of Contents again to replace the generated list.

Heading offers Not in the contents, Main heading and Levels 2 through 9.
It marks a paragraph; use character formatting or styles separately for its appearance.
Contents page numbers offer None, Right edge, Right, dotted and After a comma.

The `.i.` and `.c.` marks are instructions stored with Hidden character formatting.
They remain visible in the current Draft screen; you can see `.c.` before a marked heading. `.i.` records index words
and subentries; `.c.` records contents headings and levels. They are not text to print.
Use the boxes to make them rather than typing visible imitations. Generated lists have Hidden-formatted beginning
and ending marks too; Draft shows these boundaries as text.
Keep those boundaries if you want the command to find and update its earlier list.
A generated list does not update itself as you type.

## 11. Settings

### Choices

View > Printed Line Breaks breaks lines, in Draft and Layout view, where the chosen printer will break them. It is on until you switch it off.
Letters still occupy one screen cell, so such lines can run into the margin. The choice is remembered as `printed_breaks`.
TTY leaves the breaks unchanged. If memory is short, screen breaks stay in use.

On DOS and Windows, `ep.ini` is beside EP.EXE. Where Windows allows no writing there, as in Program Files, it is in the folder
`Electric Platen` of your user folder, such as `C:\Users\NAME\Electric Platen`. On Linux it is
`$XDG_CONFIG_HOME/electric-platen/ep.ini`, or `~/.config/electric-platen/ep.ini` when XDG_CONFIG_HOME is unset.
Edit it while Electric Platen is closed. For example:

```ini
# Skip the start-up screen and leave mouse handling to the terminal.
splash_screen = off
mouse = off
printer = PDF
```

View > Preferences edits screen choices without editing your document. Tab, Shift+Tab or Up/Down choose
a control; Space or Left/Right changes a checkbox. Its marked letter changes it directly, or with Alt.
Enter accepts, except when Colors or Cancel is selected. Esc cancels the checkbox changes.

Show All controls Tabs, Paragraph Marks, Spaces and Hidden Text together. Tabs show arrows, paragraph ends show ¶,
and stored spaces show middle dots. These marks do not print or take extra room.
Hidden Text starts on and is saved as `hidden_text` in `ep.ini`. Turn it off to leave hidden letters out of Draft and
Layout; lines and pages then change. The cursor, Search and Replace skip the hidden text. Backspace and Delete
leave it in place and remove the visible letter beyond it; deleting a selection includes its hidden text.
Esc during a long hidden stretch stops the work and turns Hidden Text back on.
Saving always keeps all text, and paper and Print Preview always omit hidden text regardless of this choice.
The other choices show
or hide the menu, window borders, message bar, scroll bars and line numbers in the status bar. Hidden bars
give their room to the text; Esc or F10 still opens menus. A temporary message may cover the last text row.
The splash screen and mouse can be switched off here too.

Colors opens a second box with 23 schemes. It previews changes throughout the screen. It opens on Part;
Tab and Shift+Tab visit Scheme, Part, OK, Cancel and Reset this part. On Scheme, arrows or Space change
the scheme, and an initial jumps through names. On Part, arrows, PgUp/PgDn and Home/End choose a part.
Letters a to p choose foreground; Shift plus a letter chooses background where that part has its own.
Bold and Underline also accept s for Same as document text. Formatting and breaks use the document background.
Reset this part restores only that part from the last scheme. A warning names identical colors and blocks OK;
Hard to read is advisory. Click controls and color names, Shift-click for background, or use the list's wheel
and scroll marker. Colors OK saves independently: cancelling Preferences afterwards keeps the accepted colors.
Colors Cancel restores the palette in use when Colors opened. Customize remains unavailable.

Mouse, splash screen, tabs and the usual window furniture start on; paragraph marks and spaces start off.
The exact lower-case values `on`, `true`, `1`, `off`, `false` and `0` set a boolean choice;
an invalid value restores that choice's default. Setting names are case-sensitive. Spaces around names and values are allowed.
A `#` starts a comment. If a setting appears more than once, the last value is read.

The printer value is the description's displayed name, not its file name. Choosing Printer Setup
writes that value for you. If it cannot find a saved choice, the bottom line names the missing printer
and the fallback. The other settings are what Preferences and Colors
write. EP leaves lines it doesn't know alone.
`Cannot save preferences` means the choice worked for now but the settings file could not be written.
Check that its folder is writable.

## 12. When something goes wrong

Read both the box and the bottom line. Cancel returns to your document from most questions.
Keep the original file when a warning mentions lost or unsupported content.

| Message or situation | What to do |
|---|---|
| The screen must have at least 80 columns and 25 rows. | Enlarge the terminal before starting again. |
| Select some text first: hold Shift and move the cursor. | Select the words before cutting or copying. |
| Nothing has been cut or copied yet. | Copy or cut within this program before pasting. |
| This code page has no such letter. | Use a representable letter; the requested character was not inserted. |
| That would mix a footnote with other text. | Work within the note or the body separately. |
| There isn't enough memory or disk space for that. | Check disk space; try a smaller operation. |
| The file is protected against writing. | Save under another name in a writable folder. |
| The file couldn't be written. The disk may be full or protected. | Check the disk; try Save As. |
| Part of the document couldn't be read from the disk. | Restore disk access; keep the original. |
| Word file limitations / Plain text limitations | Read it; keep the original. |
| A style sheet cannot be read | Restore the .STY, or choose Use Normal deliberately. |
| A stop already occupies the new position | Choose another position. |
| Choose at least one page for the header or footer. | Turn on First, Odd or Even pages. |
| Margins or columns leave no room for text | Reduce margins, gutter, column count or spacing. |
| Style properties cannot be changed | Restore its sheet or use another style. |

If asked to put back a disk, restore that same disk before pressing Enter to try again. Esc stops the retry.
It does not repair missing data. Do not remove a document disk while editing:
the program continues reading it as needed.

Temporary work may use `EPTMPnnn.TMP` (nnn is three digits). It uses TEMP, otherwise TMPDIR, otherwise
the current folder. Choose a writable temporary folder with enough free space.
These files are removed on normal exit. After a crash, first make sure no Electric Platen session is
using one, then remove leftovers. They are working storage, not saved documents or an automatic recovery copy.
Saving also uses `EPSAVnnn.TMP` beside the destination. Preserve your document and .BAK if a save is interrupted.

## 13. Not built yet

The permanently grey command is Utilities > Spelling.
Its displayed shortcut does not enable it.
File > Print prints plain text only, and reaches a printer only on DOS, through a parallel or serial port.
In both views pictures are boxes with their names; Print Preview and PDF files show them. Footnotes stand at the end of the text in Draft, so its page
numbers can differ from those in Layout. There is one document window.

## 14. Keys and mouse actions

These are the implemented key actions. In a terminal, a key works only if the terminal passes it through.
The marked menu and box letters are shown on screen; Alt+letter uses those shortcuts.

| Key | Where | Action |
|---|---|---|
| Ordinary characters | Text | Insert; replace a selection |
| Enter | Text | New paragraph |
| Tab | Text | Insert a tab |
| Backspace / Delete | Text | Delete before / after cursor, or selection |
| Arrows | Text | Move by character or screen line |
| Home / End | Text | Start / end of wrapped line |
| PgUp / PgDn | Text | Move by screen |
| Ctrl+Left / Ctrl+Right | Text | Previous / next word |
| Ctrl+Home / Ctrl+End | Text | Start / end of document |
| Shift + movement keys above | Text | Extend selection |
| Ctrl+A | Text | Select all |
| Ctrl+X / Ctrl+C / Ctrl+V | Text | Cut / copy / paste |
| Ctrl+Z / Ctrl+Y | Text | Undo / redo |
| Ctrl+B / Ctrl+T / Ctrl+U | Text | Toggle bold / italic / underline |
| Ctrl+I on DOS | Text | Toggle italic |
| Ctrl+D / Ctrl+K | Text | Toggle double underline / strikethrough |
| Ctrl+F / F3 | Text | Search / find next |
| Ctrl+G / F5 | Text | Go To |
| Ctrl+L | Text | Change between Draft and Layout view |
| Ctrl+H on DOS | Text | Replace |
| Ctrl+N / Ctrl+O | Text | New / open |
| Ctrl+S / Ctrl+Q | Text | Save / exit |
| F1 | Text | List of keys |
| F2 / F4 | Text | Font / size list |
| Esc / F10; Alt alone on DOS | Text | Menu bar |
| Alt+F/E/V/I/O/U/H | Text or menus | File / Edit / View / Insert / Format / Utilities / Help |
| Alt+U, W | Text | Word Count |
| Esc | Word Count progress | Cancel words; stop pages and show the count reached |
| Left / Right | Menus | Previous / next menu |
| Down / Enter | Menu bar | Open menu |
| Up / Down | Open menu | Choose item |
| Marked letter / Enter | Open menu | Choose command / run highlighted command |
| Esc / F10 | Menus | Cancel |
| Tab / Shift+Tab | Boxes | Next / previous control |
| Alt+marked letter | Boxes | Select control; toggle a check box |
| Alt+H / Alt+Z | Preferences | Toggle Hidden Text / horizontal scroll bar |
| Enter / Esc | Boxes | Accept or press focused button / cancel |
| Space | Check box | Change setting |
| Up / Down | Character box | Previous / next control |
| Space / Left / Right | Character choice | Cycle setting; Space opens font/size list |
| Down | Measurement form field | Open choices |
| Left/Right, Home/End | Text field | Move within value |
| Backspace / Delete | Text field | Remove character |
| Up/Down, PgUp/PgDn, Home/End | List | Choose row |
| First letter | Ordinary lists | Jump to an entry |
| Enter / Tab / Space | Drop list | Use highlighted value |
| Esc | Drop list | Cancel choice |
| Digits and decimal point | Size drop list | Type a size |
| Style key, then Enter | Apply Style | Choose and apply style |
| Enter / Delete | Bookmark list | Go To / delete bookmark |
| Left/Right, Home/End | Tabs on Ruler | Move marker |
| Tab / Shift+Tab | Tabs on Ruler | Next / previous stop |
| L / C / R / D | Tabs on Ruler | Set left / center / right / decimal stop |
| Delete / Backspace | Tabs on Ruler | Clear stop |
| Enter / Esc | Tabs on Ruler | Apply / cancel |

| Mouse action | Result |
|---|---|
| Click text | Place cursor |
| Drag across text | Select text |
| Hold drag at an edge | Scroll while extending selection |
| Shift+click text, if passed through | Extend selection |
| Double-click word | Select word |
| Double-click note number | Go between reference and note |
| Wheel over text | Scroll without moving the cursor |
| Click scroll arrow | Scroll a small step |
| Click scroll track | Scroll by a screen |
| Drag scroll thumb | Move through text or sideways |
| Press menu title; drag and release on item | Choose command |
| Click outside menu or drop list | Dismiss it |
| Click ribbon font or size | Open list |
| Click ribbon B, I or U | Toggle bold, italic or underline |
| Click ribbon alignment button | Set paragraph alignment |
| Click status style | Open style choices |
| Click title x | Close document and start empty; ask about changes |
| Click box field / check / button | Focus / toggle / press |
| Click or drag and release in drop list | Choose row |
| Wheel over list | Scroll rows |
| Click file or folder row | Select row |
| Double-click file or folder | Open it |
| Double-click bookmark row | Go To bookmark |
| Click ruler | Set left tab stop |
| Drag ruler stop / drag it off ruler | Move / remove stop |
| Double-click ruler | Open Tabs box |

For the terminal's own text copying, its Shift+drag convention may bypass the program's mouse capture.
If it does not, set `mouse = off` and restart. That leaves copying to your terminal.
