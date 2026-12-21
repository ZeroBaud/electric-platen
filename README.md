# Electric Platen

A full-screen terminal word processor in the spirit of Word for DOS 5.5, written from scratch. It saves and opens Word for DOS .DOC files. Like the word processors of the time it supports a wide range of printers through printer description files: teletype, daisywheel, Epson and IBM dot-matrix, Tandy, laser (PCL and PostScript), and any modern printer through Linux's own printing.

Status: milestones 1 (editor core), 2 (Word 5.5 look) and 3 (Word for DOS files) built 2026-12-21. Goal: runs on Linux, Windows and MS-DOS. See [docs/plan.md](docs/plan.md).

- Runs in a terminal: Linux (also over SSH, from a phone or tablet too), and the goal is Windows and MS-DOS too. C++20, curses.
- First tested on a Tandy DMP-133 and, later, an Oki ML321.
- Inspired by Word for DOS. No Microsoft code, name, artwork or documents are used.

## Version

0.0.2. Set in one place: the `project()` line in CMakeLists.txt. The maintainer chooses version numbers.

## Build and run

    cmake -S . -B build
    cmake --build build
    build/ep_tests                 # core tests
    build/ep [file]            # the editor
    build/ep --version

## Keys

- Typing, Enter, Backspace, Delete; arrows, Home and End (line), PgUp and PgDn.
- **Menus:** Alt+letter opens a menu (Alt+F for File). Esc or F10 selects the menu bar; then arrows and Enter, or the underlined letter. Esc closes.
- **Dialogs:** Tab moves between parts, Enter chooses, Esc cancels. In Open, Down or Tab goes to the file list; Enter on a folder opens it.
- F1 shows About (real help comes later).
- **Files:** opens Word for DOS documents and plain text (UTF-8 or DOS), going by what's inside. Save keeps the file's format. Save As has a Format choice (Word document or Plain text) that follows the name, `.DOC` for Word and anything else plain text, and can be changed by hand (Tab to it, then Space or arrows). New documents start as Word documents.
- Word's tabs show as →, line breaks as ↓, page and section breaks as ≡, column breaks as ║, and fields such as the date as •.
- Greyed menu items arrive in later milestones.

## Licence

Free software under the GNU General Public License version 3 or later (COPYING), with one additional term under section 7(b): the "Original author: ZeroBaud" credit in the About box must be kept (NOTICE).

Not made by or connected with Microsoft; no Microsoft code or files are included. Microsoft's Word 5.5 sample documents used by some tests must be downloaded separately: see tests/samples/word55/README.md.
