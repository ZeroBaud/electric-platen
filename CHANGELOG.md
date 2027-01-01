# Changes

Newest first. Each version has a tag, such as `v0.6.0`, except 0.4.2.

## 0.9.1 (2027-01-01)

- **Prints on today's printers** on Linux and Windows (#31): File > Print lists your printers, the usual one first. With PDF chosen in Printer Setup the
  pages come with fonts, shading and pictures. Tried on Windows with Microsoft Print to PDF; not on paper yet.
- The Print box says in a sentence how it will print. On Linux and Windows it shows the settings for plain text only when it will print that.
- **Spelling is much faster** on old PCs. On an emulated 386, checking a document of 24 pages takes 4.4 seconds instead of 20.7, and suggestions come
  in less than 0.2 seconds instead of about 2.3, without the time of the disk.
- For those who want to add a printer: a guide and a test page.

## 0.9.0 (2026-12-31)

- **Spelling** (Utilities > Spelling, F7), in American English: finds unknown words, wrong capitals and words that stand twice, from the cursor on or in
  the selection. It offers corrections, can change or ignore a word everywhere, and keeps your own words in `ep-words.txt` (#19).
- The word list is in the new folder `words`, which must stay beside the program. It comes from the English Speller Database by Kevin Atkinson.
- **Tandy DMP-133:** each print job now tells the printer that the sheet starts here. After a print that was cut off, it should be enough to set the
  fold at the print head, without switching the printer off. This is not tried on paper yet.

## 0.8.0 (2026-12-31)

This version has a tag but no download of its own. The downloads of 0.9.0 include it.

- **Prints with the printer's own fonts** (#31), first on the Tandy DMP-133: Pica, Elite, condensed, near letter quality and wide letters, with
  bold, italic, underline, raised and lowered letters, columns, frames and page numbers. Tested on a real one. Choose it in File > Printer Setup.
- On such a printer everything stands on whole letters, so that each line prints in one go.
- Print Preview shows the sizes of the printer's letters.
- A printer's description file can hold its codes. `printers/README.md` says how, for those who want to add a printer.
- Pictures and shading aren't printed on such printers yet. A picture is an empty box with its name.

## 0.7.0 (2026-12-31)

- **Help > Manual** shows the user's manual inside the program: contents whose chapters open in place, an index, a search, and links between
  topics. Its text is in the file `ep.hlp`, which must stay beside the program (#78).
- **A new manual:** a short page for each task with the steps first, and tables of all commands, keys and mouse actions.
- On a PC without a 386 or VGA, the program now names Electric-Platen-XT, the version for older PCs.

## 0.6.5 (2026-12-30)

- **A Windows version,** for 64-bit Windows 10 and 11: a window of its own that can have any size, real pages in Print Preview, and text shared
  with other programs through the clipboard (#18).
- **On DOS it now needs a 386 with VGA and 640 KB.** The last version for older PCs is 0.6.4. Use of the 386's own instructions makes it faster.
- File > Print prints plain text: to a parallel or serial port on DOS, or to a file on every system (#31).
- Footnotes stand at the foot of their page in Layout view, in Print Preview and in PDF files (#29).
- Save as PDF shows how far it is, says first if it may take long, and can be stopped with Esc.
- PDF is the printer it starts with, and Printed Line Breaks are on until you switch them off.
- Formatting a long document and undoing that take a fraction of the time, and the page numbers follow sooner.
- Print Preview on DOS turns pages faster.
- In Layout view each page is centered by itself, also when pages of different widths follow each other.
- New example documents.
- About and the start screen show a build number.
- Fixed: on real MS-DOS it didn't find its printer descriptions and started with TTY (#77).

## 0.6.4 (2026-12-28)

- Edit > Go To (Ctrl+G or F5) goes to a page, section, footnote, annotation or bookmark (#27).
- Utilities > Word Count counts pages, words, letters and paragraphs, of the document and of the selected text (#19).
- View > Preferences > Hidden Text: switched off, hidden text such as index marks leaves the screen, and lines and pages close up.
  Backspace, Delete, Search and Replace then leave it alone. Paper never shows it, as before (#65).
- In View > Preferences, the letter for the horizontal scroll bar is now Z; H is for Hidden Text.

## 0.6.3 (2026-12-28)

- On DOS it runs on any PC from the 8088 on, no longer only on a 386.
- Typing keeps up on an 8088 in Draft view. Such a PC always starts in Draft, and a switch to Layout says that it is slow there.
- No "snow" on an IBM CGA.
- Monochrome and Hercules cards show shortcut letters, the chosen item, bold and underlined text clearly.
- Print Preview opens at once on a 386 with enough memory, because the pages are worked out while you pause.
- In the Open box, moving through the files is faster.
- Fixed: in Layout view, the cursor could stand in the wrong place in a footer when a later section starts on the same page.
- Fixed: in a wrapped paragraph with tab stops, the lines above the typed one could keep old dots on the screen.

## 0.6.2 (2026-12-28)

- Ctrl+Left and Ctrl+Right move by a word, with Shift they select.
- F1 lists the keys. About Electric Platen is still in the Help menu.
- Format Character has check boxes, and a size can be typed in it directly.
- When you leave a changed document, the buttons say Save, Don't save and Cancel.
- The fonts of Print Preview take 0.3 MB instead of 4.3, and look the same.
- Print Preview on DOS scrolls much faster: only the rows that come into view are drawn (#72).

## 0.6.1 (2026-12-26)

- Print Preview says how many pages it has counted so far, also in a box after End, which Esc cancels (#71).
- On a DOS PC with 384 KB, Print Preview of a long document no longer falls back to text after End.

## 0.6.0 (2026-12-26)

The program was converted from C++ to C, and now fits a DOS PC with 384 KB of memory.

- The document stays on the disk, so its length hardly matters. Undo has no limit but the disk.
- New: File > Save as PDF, and a quality for Print Preview (Quick or Fine).
- The lines of joined table rows are joined.
- Plain text keeps its letters and line ends.
- `docs/design.md` lists the [differences](docs/design.md#differences) from the C++ version.

## 0.5.0 (2026-12-25)

The last C++ version.

- Print Preview draws real letters, sizes and pictures, in terminals with Sixel and on DOS.
- View > Printed Line Breaks breaks lines where the chosen printer will.
- The printer is remembered. Tab stops show as line corners.

## 0.4.2a (2026-12-25)

- Word files without stored margins are no longer shifted (#54).

## 0.4.2 (2026-12-25)

- Print Preview, and fonts with real letter widths.

## 0.4.1 (2026-12-24)

- Styles work without attaching a sheet first, through a built-in Normal sheet.
- The ribbon shows and sets the alignment; the status bar shows the style.

## 0.4.0 (2026-12-24)

- The Format menu is finished: Header/Footer, Position, tab stops on the ruler, and style sheets.

## 0.3.2 (2026-12-24)

- Layout keeps the printed page's width in any window (#53).

## 0.3.1 (2026-12-24)

- Positioned pictures and paragraphs keep their place when saved (#52). Long Word files open on DOS (#51).

## 0.3.0 (2026-12-24)

- The Insert menu, and Paragraph, Tabs, Borders, Margins and Section in the Format menu.
- Files are saved as Word 5.5 files, so that Word heeds all settings (#48, #49). Page Down in Layout is fixed (#50).
- Seven demo documents.

## 0.2.0 (2026-12-24)

- Lists of fonts and sizes (#15). The mouse works inside tmux and screen.

## 0.1.0 (2026-12-24)

- The mouse.

## 0.0.2 to 0.0.11 (2026-12-21 to 2026-12-24)

- The first versions: the editor, Word 5.5's screen, Word for DOS files without loss, undo, search, color schemes, Draft and Layout view, and the
  first DOS program.
