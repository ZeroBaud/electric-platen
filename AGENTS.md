# Electric Platen development guidance

Read README.md and docs/design.md before working. If a `local/` folder exists, read `local/AGENTS.md` too: it holds the maintainer's machine setup and rules, and wins over this file. `local/` is never published or committed.

- Roadmap items 1-4 are built (editor core, Word 5.5-style screen, Word for DOS files, character formatting and fonts); see the roadmap in docs/design.md. Build only the item you were given; ask the maintainer before anything extra.
- Written from scratch. Copy only the style of Word 5.5 for DOS (menu bar, pull-down menus, dialogs, blue window), never Microsoft code, names, art, help text or printer-file contents.
- Must run on Linux, Windows and MS-DOS (design: "Platforms"). `src/core` uses only standard C++: no POSIX or Linux calls, no new libraries. Screen code goes through curses calls that PDCurses also has; anything ncurses-only stays behind the screen layer. Each system shows the best it can (design: "Platforms"): use 256 colours, shading and Unicode symbols, but keep every shade and symbol in one table with a stand-in for lesser screens (16, 8 or no colours; DOS code page 437).
- Design for many printers, as a 1980s word processor had to (design: "Printing"). The print engine is generic; each printer is a description file (data). The editor never builds printer codes.
- Every code in a description cites its manual and page, and is marked documented, emulated or tested on paper. Never write codes from memory. If no manual is at hand, leave the code out and say so. Codes proven on paper cite the test that proved them (`local/` says where the maintainer's evidence lives).
- File-format facts follow `docs/reference/word-doc-format/README.md`. Check against the Word 5.5 samples (in `var/samples/word55`, not in Git: see `tests/samples/word55/README.md`); where sources and samples disagree, record it there. Never add Microsoft or other third-party files to the repository; link to them with checksums instead.
- Never send anything to a real printer or print queue yourself; the maintainer runs real prints. Never retry an ambiguous print. A queue accepting a job doesn't prove it printed.
- Print jobs end with a form feed and carry the title `Electric Platen`, so other programs sharing a printer can recognise them (design: "Printing").
- Tests: `cmake --build build && build/ep_tests`. Keep the build free of warnings. Every new feature gets tests in `tests/tests.cpp`. Also run the tests built with `-fsanitize=address,undefined` before calling work done.
- Keep it simple. Use standard tools before building custom ones.
- Never commit, tag or push unless the maintainer says. Never pick or change a version number (it is set in CMakeLists.txt).
- Report honestly: what was tested, what wasn't, and anything guessed.
