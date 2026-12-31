#!/usr/bin/env python3
"""Puts the Windows version into a zip file: pack_windows.py PROGRAM_FOLDER OUTPUT_FOLDER. `make windows-package` calls it."""
from pathlib import Path
import re
import sys
import zipfile

FOLDER = 'Electric Platen'  # Everything is in a folder of this name in the zip file.
README = '''Electric Platen {version} (build {build}) for Windows

A word processor in the style of Word 5.5 for DOS. It opens and saves
Word for DOS documents (.DOC) and plain text.

It needs 64-bit Windows 10 or 11. There is nothing to install: unpack the
whole zip file into a folder of your own, such as Documents, and start
EP.EXE there. Windows may warn that it doesn't know the publisher, as the
program isn't signed. Then choose "More info" and "Run anyway".

Keep ep.hlp and the folders printers, fonts and words beside EP.EXE. Your settings are in
ep.ini, also beside it. To remove the program, delete its folder.

It can save the pages as PDF, but doesn't print to Windows printers yet.
Keep a copy of documents that matter to you.

Help > Manual shows the manual; manual.txt is the same as a text. The folder demos has examples to open.

This program is free software under the GNU General Public License,
version 3 or later (COPYING.txt), with an added term (NOTICE.txt).
Source code: https://github.com/ZeroBaud/electric-platen
Problems and wishes: https://github.com/ZeroBaud/electric-platen/issues
'''


def without_links(text):
    """The manual as plain text: only the words of its links, and no remarks."""
    return re.sub(r'\[([^][]*)\]\(#[^)]*\)', r'\1', re.sub(r'<!--.*?-->\n*', '', text))


def windows_text(text):
    """Text as Windows' own programs like it."""
    return text.replace('\r\n', '\n').replace('\n', '\r\n').encode('utf-8')


def main():
    program, output = Path(sys.argv[1]), Path(sys.argv[2])
    version = re.search(r'PROGRAM_VERSION "Version ([^"]+)"', Path('src/start_screen.h').read_text()).group(1)
    build = re.search(r'BUILD_NUMBER "(\d+)"', Path('src/build_number.h').read_text()).group(1)
    files = {'README.txt': windows_text(README.format(version=version, build=build))}
    for name, source in (('manual.txt', 'docs/manual.md'), ('COPYING.txt', 'COPYING'), ('NOTICE.txt', 'NOTICE')):
        text = Path(source).read_text(encoding='utf-8')
        files[name] = windows_text(without_links(text) if name == 'manual.txt' else text)
    files['EP.EXE'] = (program / 'EP.EXE').read_bytes()
    files['ep.hlp'] = Path('build/bin/windows/ep.hlp').read_bytes()
    files['words/american.lex'] = Path('build/bin/windows/words/american.lex').read_bytes()
    files['words/LICENSE.txt'] = Path('words/LICENSE.txt').read_bytes()
    # From the sources, not from the program's folder: whoever tried the program there may have left files.
    for pattern in ('printers/*.epf', 'fonts/*', 'demos/*'):
        for path in Path().glob(pattern):
            files[path.as_posix()] = path.read_bytes()
    output.mkdir(parents=True, exist_ok=True)
    package = output / f'ep-{version}-build{build}-windows.zip'
    with zipfile.ZipFile(package, 'w', zipfile.ZIP_DEFLATED) as packed:
        for name in sorted(files):
            packed.writestr(f'{FOLDER}/{name}', files[name])
    print(f'{package}: {len(files)} files, {package.stat().st_size // 1024} KB')


main()
