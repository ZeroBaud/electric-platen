# Electric Platen development guidance

Read README.md and docs/design.md before working. If a `local/` folder exists, read `local/AGENTS.md` too: it holds the maintainer's machine setup and rules, and wins over this file. `local/` is never published or committed.

- **Goals:** Electric Platen has the look of Word 5.5 and the ease of today's programs, and loses nothing the C++ version could do. Writing, saving and printing work on a real 386 with VGA and 640 KB, about as fast as Word there (design: "The least PC"). Older PCs have a version of their own, Electric-Platen-XT, in its own repository.
- **Retro look, modern sense.** Keep the retro look and everything that works. New parts do what makes sense to today's users; they needn't copy Word 5.5 or the C++ version. Improving a finished part is welcome if the maintainer agreed to it first; nothing may get lost by accident. Measure on DOS what could be slow or large.
- The program is the C version in `src/` (design: "The C version"). The older C++ version ended with 0.5.0 and is only in Git, under the tag `v0.5.0`. Look there when something seems wrong or missing. Never delete that tag.
- `make`, `make dos` (Open Watcom, 16-bit), and `make check` after any change. C99, no floating point, all memory through `memory.h`, no printf family in the program, no new libraries. Descriptive names, a plain comment on every function. Each feature must run on a DOS PC with a 386, VGA and 640 KB: never load a whole document or keep something in memory for each paragraph (design). `int` has 16 bits on DOS: places in the text are `uint32_t`. Measure DOS memory and speed once per step with `make measure`.
- Nothing from an outside source, not even a compiler, helper, library or font, without asking the maintainer first.
- Build only the step you were given; ask the maintainer before anything extra.
- Copy only the style of Word 5.5 for DOS (menu bar, pull-down menus, dialogs, blue window), never Microsoft code, names, art, help text or printer-file contents.
- Must run on Linux, Windows and MS-DOS (design: "Platforms"). Only the `screen_*.c` files and `dos16.c` know the system. Each system shows the best it can, with a stand-in for lesser screens.
- Design for many printers, as a 1980s word processor had to (design: "Printing"). The print engine is generic; each printer is a description file (data). The editor never builds printer codes.
- Every code in a description cites its manual and page, and is marked documented, emulated or tested on paper. Never write codes from memory. If no manual is at hand, leave the code out and say so. Codes proven on paper cite the test that proved them (`local/` says where the maintainer's evidence lives).
- File-format facts follow `docs/reference/word-doc-format/README.md`. Check against the Word 5.5 samples (in `var/samples/word55`, not in Git: see `tests/samples/word55/README.md`); where sources and samples disagree, record it there. Never add Microsoft or other third-party files to the repository; link to them with checksums instead.
- Never send anything to a real printer or print queue yourself; the maintainer runs real prints. Never retry an ambiguous print. A queue accepting a job doesn't prove it printed.
- Print jobs end with a form feed and carry the title `Electric Platen`, so other programs sharing a printer can recognise them (design: "Printing").
- Keep the builds free of warnings. A changed sum in `tests/saved.txt` means that saving changed, and one in `tests/looks.txt` that lines, pages or colors look different: find out why before writing it anew.
- Keep it simple. Use standard tools before building custom ones.
- Never commit, tag or push unless the maintainer says. Never pick or change a version number.
- Report honestly: what was tested, what wasn't, and anything guessed.
