# Contributing

Bug reports, corrections and tests on real hardware are all welcome.

## Report a bug or ask for something

Open an [issue](https://github.com/ZeroBaud/electric-platen/issues). For a bug, please say:

- the version (Help > About) and the system: DOS version and PC, or Linux and which terminal
- what you did, what you expected, and what happened
- what Word 5.5 does in the same place, if you know

A small document that shows the problem helps most. Issues are public, so take private text out of it first.

**Reports from a real DOS PC are especially useful**
([#17](https://github.com/ZeroBaud/electric-platen/issues/17)): so far it has run on one, a 486DX2/66.

## Add your printer

This needs no programming, only the printer and its manual: [the guide](docs/add-a-printer.md) goes through it.

## Build and check

The [README](README.md#build-it-yourself) says how to build. Before you send a change:

```
make            # without warnings
make check      # needs gcc and Python 3
make dos        # needs Open Watcom
make windows    # needs MinGW-w64
make check-windows # needs MinGW-w64 and Wine
```

If you can't build for DOS, say so in the pull request.

Some checks need Microsoft's Word 5.5 sample documents, which aren't in the repository. They are skipped if they aren't there.
[This page](tests/samples/word55/README.md) says how to get them.

If `make check` says that a saved file's sum changed, saving has changed. If it says that something looks different, then lines,
pages or colors have changed. Find out why before you renew the sums with `tests/check.sh --new-sums`.

### The automatic check

GitHub builds the Linux version and runs `make check` for every pull request, and for every push to `main`. A green tick beside the change means
that all went well. For a red cross, choose Details to see which step failed; the last lines usually say why.

It doesn't build the DOS version, and it skips the checks that need Microsoft's documents. So a green tick
doesn't replace trying the change yourself. The steps are in [.github/workflows/check.yml](.github/workflows/check.yml).

## Send a change

For anything larger than a small fix, please open an issue first, so that no work is wasted. Then send a pull request to `main`
with one subject in it. [docs/design.md](docs/design.md) explains how the program works inside.

What a change has to keep to:

- **It fits a DOS PC with 640 KB.** Never load a whole document or keep something in memory for each paragraph.
- **It looks and works like Word 5.5** where Word has the same thing.
- **It loses nothing in a Word file.** What the program doesn't understand is kept or reported.
- C99, whole numbers only, all memory through `memory.h`, and no `printf` family in the program.
- `int` has 16 bits on DOS, so places in the text are `uint32_t`.
- Descriptive names, and a plain comment on every function.
- New libraries, fonts or other outside material: ask first.
- Nothing of Microsoft's: no code, names, artwork, help text or files.
- A printer code cites its manual and page.

## License

Electric Platen is under the GNU GPL, version 3 or later, with the added term in [NOTICE](NOTICE). By sending a change you
agree that it is published under the same terms.
