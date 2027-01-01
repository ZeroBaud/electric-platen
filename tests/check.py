#!/usr/bin/env python3
"""Run builds and checks through one pool of at most three workers."""
import argparse
import concurrent.futures
import contextlib
import hashlib
import os
from pathlib import Path
import random
import re
import shlex
import shutil
import struct
import subprocess
import tempfile
import time

CORE = 'scan utf8 memory store formats properties paragraph_extras sections codepage document word_open text_open word_save styles style_lookup style_sheet style_files settings view_settings view_file colors color_math color_file folder_linux edit hidden_text search insert picture_file entries'.split()
WINDOW = 'mouse dialog drop_list file_commands lines sheets layout_view pages lists menu box form_fields printer font_lists format_box paragraph_boxes section_boxes ruler_tabs insert_boxes list_boxes insert_commands style_commands style_boxes style_forms color_box preferences start_screen key_help manual_view bars page_paint window window_mouse search_commands go_to go_to_pages preview text_preview graphic_preview graphic_linux preview_options pdf_command print_command queue_print serial_box hidden_view word_count progress words suggest spelling spelling_command'.split()
PRINT = 'paper_lines screen_lines print_pages page_list print_strokes picture_image letter_shapes page_image pdf_file output_file text_pages code_pages'.split()
WINDOWS_FLAGS = '-std=c99 -D_XOPEN_SOURCE=700 -Wall -Wextra -Wno-stringop-truncation -Werror -O1 -g'.split()  # Its compiler has no sanitizers.
WINDOWS_LIBRARIES = '-static -lshell32 -luser32 -lgdi32 -lwinspool'.split()
on_windows = False  # With --windows the checks are Windows programs, which run in Wine.
wine_holder = None  # The program that keeps Wine running.
FLAGS = '-std=c99 -D_XOPEN_SOURCE=700 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -fno-pie -no-pie'.split()


def run(command, *, allowed=(0,), full=None, env=None, success_stderr=None):
    """Run a child, rejecting unexpected status codes and sanitizer diagnostics."""
    in_wine = on_windows and Path(str(command[0]) + '.exe').exists()
    if in_wine:
        command = ['wine', str(command[0]) + '.exe', *command[1:]]
    if full is not None:
        # Set limits in the child shell; preexec_fn is unsafe in a threaded runner.
        command = ['bash', '-c', 'trap "" XFSZ; ulimit -f "$1"; shift; exec "$@"', 'full', str(full), *command]
    result = subprocess.run(list(map(str, command)), capture_output=True, timeout=90, env=env)
    if result.returncode not in allowed or (result.stderr and result.stderr.replace(b'\r\n', b'\n') != success_stderr):
        raise RuntimeError('%s (exit %d)\n%s%s' % (' '.join(map(str, command)), result.returncode,
                           result.stdout.decode(errors='replace'), result.stderr.decode(errors='replace')))
    if in_wine:
        result.stdout = result.stdout.replace(b'\r\n', b'\n')  # The C library of Windows writes text so.
    return result


def keep_wine_running():
    """Leave one program open during all checks. The first one starts Wine's services, which then hold its output open and
    write to it: a check in that role would seem to hang."""
    global wine_holder
    wine_holder = subprocess.Popen(['wine', 'cmd', '/k'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    wine_holder.stdin.write(b'echo ready\r\n')
    wine_holder.stdin.flush()
    while True:
        line = wine_holder.stdout.readline()
        if not line:
            raise RuntimeError('Wine does not start')
        if b'ready' in line:  # Behind the prompt.
            return


def stop_wine():
    """End everything in the checks' own Wine, before its folder is deleted."""
    global wine_holder
    if wine_holder:
        wine_holder.stdin.close()
        wine_holder = None
        subprocess.run(['wineboot', '-k'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)


def pool_run(pool, tasks):
    """Collect every result, reporting all failures instead of losing child statuses."""
    results, failed = [], False
    futures = [pool.submit(function, *arguments) for function, arguments in tasks]
    for future in concurrent.futures.as_completed(futures):
        try:
            results.append(future.result())
        except Exception as problem:
            print(problem, flush=True)
            failed = True
    return results, failed


def build_object(compiler, source, output, includes, defines):
    """Compile one sanitized object; any warning is a build failure."""
    run([*compiler, *(WINDOWS_FLAGS if on_windows else FLAGS), *includes, *defines, '-c', source, '-o', output])


def link_program(compiler, source, output, objects, includes=(), defines=()):
    """Link a test to the already built objects."""
    if on_windows:
        run([*compiler, *WINDOWS_FLAGS, *includes, *defines, source, *objects, *WINDOWS_LIBRARIES, '-o', str(output) + '.exe'])
    else:
        run([*compiler, *FLAGS, *includes, *defines, source, *objects, '-o', output])


def expect_same(program, arguments, full=None):
    """Check both the exit status and the promised success message."""
    result = run([program, *arguments], full=full)
    if result.stdout.strip() != b'same':
        raise RuntimeError('%s: %s' % (arguments, result.stdout.decode(errors='replace')))


def check_spelling(work, name, arguments):
    """Run the standalone spelling checks, retaining their own success assertions and diagnostic convention."""
    expected = (name + ': all checks passed\n').encode()
    result = run([work / name, *arguments], success_stderr=expected if name == 'spelling_check' else None)
    if name != 'spelling_check' and expected not in result.stdout.replace(b'\r\n', b'\n'):
        raise RuntimeError(name + ' did not report success')


def backup(work, number, path):
    """Save over a disposable copy and check repeated backups and undo."""
    copy = work / ('backup%d.DOC' % number)
    original = work / ('original%d.DOC' % number)
    run([work / 'resave', path, copy])
    shutil.copyfile(copy, original)
    expect_same(work / 'backup_check', [copy, original])


def text_cases():
    """Plain texts, each with what saving must make of it: None if it must be refused."""
    dos = b'One\r\n\r\n\tcaf\x82 \xe1\r\n'
    long_line = b'word ' * 700
    cases = [(dos, dos), (b'One\ntwo\n', b'One\ntwo\n'), (b'no end', None), (b'', None), (b'\n', b'\n'),
             ('caf\u00e9 \u2500\u2524\n'.encode(), 'caf\u00e9 \u2500\u2524\n'.encode()),
             ('caf\u00e9\r\nna\u00efve\r\n'.encode(), 'caf\u00e9\r\nna\u00efve\r\n'.encode()),
             ('\ufeffa\u00f1o\n'.encode(), '\ufeffa\u00f1o\n'.encode()),
             ('only in 850: \u00d8 \u00c3\n'.encode(), 'only in 850: \u00d8 \u00c3\n'.encode()),
             ('curly \u201cquotes\u201d\n'.encode(), 'refused'),
             (b'page\r\n\x0cnext\r\n', b'page\r\n\x0cnext\r\n'), (b'mixed\r\nends\nhere\r\n', b'mixed\r\nends\r\nhere\r\n'),
             (b'\xc3\n\xa9 broken \xff\n', b'\xc3\n\xa9 broken \xff\n'), (b'overlong \xc0\xaf\n', b'overlong \xc0\xaf\n'),
             (long_line + b'\r\n' + dos * 60, long_line + b'\r\n' + dos * 60)]
    own_end = b'\r\n' if on_windows else b'\n'  # Of a text that has no line end to go by.
    cases = [(data, data + own_end if saved is None else saved) for data, saved in cases]
    randomizer = random.Random(437)
    letters = 'ab c\t.\u00e9\u00fc\u2592\u03c0'
    for end in ('\n', '\r\n'):
        for _ in range(20):
            text = ''.join(randomizer.choice(letters) if randomizer.randrange(30) else end for _ in range(randomizer.randrange(3000))) + end
            cases += [(text.encode(), text.encode()), ] + ([(text.encode('cp437'), text.encode('cp437'))] if '\u00e9' in text else [])
    return cases


def text_file(work, number, data, saved):
    """Open and save a plain text: every byte must come back, or it must be refused."""
    path, output = work / ('text%d.TXT' % number), work / ('saved-text%d.TXT' % number)
    path.write_bytes(data)
    result = run([work / 'resave', path, output], allowed=(0, 1))
    if (saved == 'refused') != (result.returncode == 1) or (saved != 'refused' and output.read_bytes() != saved):
        raise RuntimeError('text %d: %r was not saved as expected' % (number, data[:60]))


def damaged_file(work, number, path):
    """Open and save a damaged file: it may be refused, but nothing may crash or be left behind."""
    run([work / 'resave', path, work / ('saved-damaged%d.DOC' % number)], allowed=(0, 1))


def saved_sum(work, number, path, expected, renew):
    """Hash one resaved sample; known samples must continue to save successfully."""
    output = work / ('sum%d.DOC' % number)
    result = run([work / 'resave', path, output], allowed=(0, 1))
    if result.returncode:
        if path in expected and not renew:
            raise RuntimeError('%s: a previously saved sample was refused' % path)
        return None
    digest = hashlib.sha256(output.read_bytes()).hexdigest()
    if not renew and expected.get(path) != digest:
        raise RuntimeError('%s: saved SHA-256 differs or is missing; review before --new-sums' % path)
    return path, digest


def read_pdf(data):
    """Check what a PDF reader relies on, and return the number of pages."""
    if not data.startswith(b'%PDF-1.') or not data.endswith(b'%%EOF\n'):
        raise RuntimeError('no PDF file')
    table = int(re.search(rb'startxref\s+(\d+)\s+%%EOF\n$', data)[1])
    count = int(re.match(rb'xref\n0 (\d+)\s*\n', data[table:])[1])
    entries = re.findall(rb'(\d{10}) (\d{5}) ([nf]) ?\r?\n', data[table:])
    if len(entries) != count:
        raise RuntimeError('its table has %d entries instead of %d' % (len(entries), count))
    for number, (place, _, kind) in enumerate(entries):
        if kind == b'n' and not data[int(place):].startswith(b'%d 0 obj' % number):
            raise RuntimeError('object %d is not where the table says' % number)
    for found in re.finditer(rb'/Length (\d+)(?: 0 R)?[^>]*>>\s*stream\n', data):
        if b' 0 R' in found[0].split(b'/Length', 1)[1][:16]:
            length = int(re.match(rb'\d+ 0 obj\s*(\d+)', data[int(entries[int(found[1])][0]):])[1])
        else:
            length = int(found[1])
        if not re.match(rb'\s*endstream', data[found.end() + length:][:12]):
            raise RuntimeError('a stream has another length than it says')
    pages = len(re.findall(rb'/Type */Page\b(?!s)', data))
    if pages != int(re.search(rb'/Count (\d+)', data)[1]):
        raise RuntimeError('the number of pages is wrong')
    return pages


def pdf(work, number, path, must_open):
    """Write a document as PDF and read it back; compare the pages with those that print."""
    output = work / ('pages%d.PDF' % number)
    result = run([work / 'pdf_check', path, 'pdf.epf', output], allowed=(0,) if must_open else (0, 1))
    if result.returncode:
        return
    try:
        pages = read_pdf(output.read_bytes())
    except (RuntimeError, TypeError, IndexError) as problem:
        raise RuntimeError('PDF of %s: %s' % (path, problem))
    listed = run([work / 'print_check', path, 'pdf.epf']).stdout.splitlines()
    printed = len({line.split()[0] for line in listed if line[:1].isdigit()})
    if must_open and pages != max(1, len([line for line in listed if b' paper ' in line]) or printed):
        raise RuntimeError('PDF of %s: %d pages instead of %d' % (path, pages, printed))


def native_printer(work, path):
    """Compare the native printer's bytes with the layout through an independent DMP-133 emulator."""
    run([work / 'printer_check', path])


def plain_text(work, number, path, must_open):
    """Write a document as text for a printer; compare each page with the list of what prints there, put together here once more."""
    output = work / ('plain%d.PRN' % number)
    def write(first=0, last=0, place=-1, letters=1, steps=-1):
        output.unlink(missing_ok=True)
        done = run([work / 'text_check', path, output, *map(str, (first, last, place, letters, steps))], allowed=(0,) if must_open else (0, 1))
        return done.returncode, done.stdout.split(), output.read_bytes() if output.exists() else None

    code, result, data = write()
    if code:
        return
    pages, looks = [], {}
    for line in run([work / 'print_check', path, 'tty.epf']).stdout.decode().split('\n'):
        words = line.split(' ')
        if len(words) == 4 and words[1] == 'paper':
            pages.append([[' '] * (int(words[2]) // 144) for _ in range(int(words[3]) // 240)])
        elif len(words) > 4 and words[1] == 'run':
            row, column = int(words[2]) // 240, (int(words[3]) + 72) // 144
            for letter in line[line.index('[') + 1:-1]:
                if row < len(pages[-1]) and 0 <= column < len(pages[-1][row]):
                    is_space, there = letter in ' \xa0', (len(pages) - 1, row, column)
                    if not is_space or (words[6][3] != '0' and pages[-1][row][column] == ' '):
                        looks[there] = (words[6][0] != '0' and not is_space, words[6][3] != '0' or words[6][1] != '0')
                if letter not in ' \xa0' and row < len(pages[-1]) and 0 <= column < len(pages[-1][row]):
                    pages[-1][row][column] = letter
                column += 1
    written = data.split(b'\f')
    if result[0] != b'0' or written.pop() or len(written) != len(pages):
        raise RuntimeError('text of %s: result %s, %d pages instead of %d' % (path, result, len(written), len(pages)))
    for page, (text, expected) in enumerate(zip(written, pages)):
        lines = [''.join(row).rstrip(' ') for row in expected]
        while lines and not lines[-1]:
            lines.pop()
        got = text.decode('cp437').split('\r\n')
        if len(lines) == len(expected) and got[-1].endswith('\r'):
            got[-1:] = [got[-1][:-1], '']  # The paper's last line doesn't begin another sheet.
        if got.pop() or len(got) != len(lines):
            raise RuntimeError('text of %s, page %d: %d lines instead of %d' % (path, page + 1, len(got), len(lines)))
        for ours, theirs in zip(got, lines):
            if len(ours) != len(theirs) or any(a != b and b.encode('cp437', 'ignore') for a, b in zip(ours, theirs)):
                raise RuntimeError('text of %s, page %d: %r instead of %r' % (path, page + 1, ours, theirs))
    for page, text in enumerate(write(letters=2)[2].split(b'\f')[:-1]):
        row = column = 0
        for struck in re.finditer(rb'(\r\n?)|([^\r\n])((?:\x08[^\r\n])*)', text):
            if struck[1]:
                row, column = row + 1, 0
                continue
            letter, again = struck[2], struck[3][1::2]
            is_bold, is_underlined = looks.get((page, row, column), (False, False))
            if pages[page][row][column] == ' ':
                fine = (letter, again) == (b'_' if is_underlined else b' ', b'')
            else:
                fine = again == (letter if is_bold else b'') + (b'_' if is_underlined else b'')
            if not fine:
                raise RuntimeError('text of %s, page %d, row %d, column %d: looks %r %r' % (path, page + 1, row, column, letter, again))
            column += 1
    plain = write(letters=0)[2]
    if len(plain) != len(data) or any(byte > 126 or byte < 32 and byte not in b'\r\n\f' for byte in plain):
        raise RuntimeError('text of %s: not plain ASCII' % path)
    middle = len(pages) // 2 + 1
    if write(middle, middle)[2] != written[middle - 1] + b'\f' or write(middle)[2] != b'\f'.join(written[middle - 1:]) + b'\f':
        raise RuntimeError('text of %s: other pages than were asked for' % path)
    if write(place=0)[2] != written[0] + b'\f':
        raise RuntimeError('text of %s: another page than the one with the cursor' % path)
    for case, wanted in ((write(len(pages) + 1), b'2'), (write(steps=5), b'1')):
        if case[1][0] != wanted or case[2] is not None:
            raise RuntimeError('text of %s: %s instead of %s, or a file was left' % (path, case[1], wanted))
    if list(work.glob('plain%d.EP*' % number)):
        raise RuntimeError('text of %s: an unfinished file was left' % path)


def look_sum(work, number, kind, path, expected, renew):
    """Compare how a document or the colors look with the sum in tests/looks.txt, made when it was last found right."""
    allowed = (0,) if (kind, path) in expected else (0, 1, 2)  # Some samples have .DOC names but aren't Word files.
    if kind == 'drawn':
        output = work / ('drawn%d' % number)
        result = run([work / 'page_picture', path, 'pdf.epf', '628', output], allowed=allowed)
        data = output.read_bytes() if result.returncode == 0 else b''
        output.unlink(missing_ok=True)
    else:
        command = {'lines': ['breaks_check', path], 'pages': ['print_check', path, 'pdf.epf'], 'colors': ['colors_check', work / 'colors-home']}[kind]
        result = run([work / command[0], *command[1:]], allowed=allowed)
        data = result.stdout
    if result.returncode:
        return None
    digest = hashlib.sha256(data).hexdigest()
    if not renew and expected.get((kind, path)) != digest:
        raise RuntimeError('%s, %s: looks different or has no sum; review before --new-sums' % (path, kind))
    return (kind, path), digest


def damaged_fonts(work, number):
    """Draw with damaged fonts: letters may be missing, but nothing may crash."""
    randomizer = random.Random(number)
    folder = work / ('fonts%d' % number)
    folder.mkdir()
    for font in Path('fonts').glob('*.ttf'):
        data = bytearray(font.read_bytes())
        for _ in range(randomizer.choice((3, 30, 3000))):
            data[randomizer.randrange(len(data))] = randomizer.randrange(256)
        (folder / font.name).write_bytes(data[:randomizer.randrange(len(data))] if randomizer.randrange(4) == 0 else data)
    run([work / 'page_picture', 'tests/samples/old-demos/LETTER.DOC', 'pdf.epf', '628', '/dev/null', folder], allowed=(0, 1, 2))
    shutil.rmtree(folder)


def measure(work):
    """Exercise the host memory and I/O measurement with sanitizer checks."""
    run([work / 'measure', 'tests/samples/old-demos/REPORT.DOC', work / 'measured.DOC', '8'])


def printer_test_page(work):
    """Check the measurement job's boundaries and reject a printer without codes."""
    output = work / 'printer-test.prn'
    run(['python3', 'tools/printer_test_page.py', 'printers/dmp133.epf', output])
    codes = {}
    for line in Path('printers/dmp133.epf').read_text().splitlines():
        words = shlex.split(line, comments=True)
        if words and words[0] in ('begin', 'finish'):
            codes[words[0]] = bytes(map(int, words[1:]))
    data = output.read_bytes()
    if not data.startswith(codes['begin']) or not data.endswith(codes['finish']) or data.split(b'\r\f')[0].count(b'\n') > 60:
        raise RuntimeError('Printer test page has wrong boundaries or too many lines')
    refused = work / 'tty-test.prn'
    result = run(['python3', 'tools/printer_test_page.py', 'printers/tty.epf', refused], allowed=(1,))
    if len(result.stdout.splitlines()) != 1 or refused.exists():
        raise RuntimeError('Printer test page did not refuse TTY cleanly')


def made_up_printers(work):
    """Put stand-ins for the programs of CUPS before the real ones, so that no check can ever print on paper."""
    folder = work / 'made-up'
    folder.mkdir()
    for name, text in (('lpstat', 'case $1 in -e) printf "Odd\\nUsual\\nBroken\\n";; *) echo "system default destination: Usual/fast";; esac'),
                       ('lpoptions', '[ "$2" = Odd ] && echo "x=1 printer-make-and-model=\'Local Raw Printer\' y=2"; exit 0'),
                       ('lp', 'printf "%s|" "$@" > "$TEMP/lp.txt"; [ "$2" != Broken ] || { echo "lp: No such printer." >&2; exit 1; }')):
        (folder / name).write_text('#!/bin/sh\n' + text + '\n')
        (folder / name).chmod(0o755)
    os.environ['PATH'] = '%s:%s' % (folder, os.environ['PATH'])
    os.environ['CUPS_SERVER'] = '/nonexistent'  # Also for Wine, which would show the printers of this computer.


def window_check(work, path, seed, *keys):
    """Run the random-key screen check, whose status includes its own assertions."""
    run([work / 'window_check', path, seed, *keys])


def check_manual(work):
    """The file for Help > Manual must hold every word of the manual, and the manual's list of contents must be complete."""
    run([work / 'make_help', 'docs/manual.md', work / 'ep.hlp'], env=dict(os.environ, ASAN_OPTIONS='detect_leaks=0'))
    data = (work / 'ep.hlp').read_bytes()
    _, lines, topics, _ = struct.unpack_from('<HHHH', data)
    shown = data[8 + topics * 64 + (lines + 1) * 4:].decode()
    # Between two remarks stands what the program leaves out: first the contents, then topics that are only in the file.
    pieces = re.split(r'<!--.*?-->', re.sub(r'```.*?```', '', Path('docs/manual.md').read_text(encoding='utf-8'), flags=re.S))
    contents, written = pieces[1], ''.join(pieces[2::2])
    headings = re.findall(r'(?m)^(##+) (.+)', ''.join(pieces[2:]))
    expected = ['%s- [%s](#%s)' % ('  ' * (len(level) - 2), title, re.sub(r'[^\w\- ]', '', title.lower()).replace(' ', '-'))
                for level, title in headings]
    listed = re.findall(r'(?m)^ *- .+', contents)
    if listed != expected:
        raise RuntimeError('The contents in docs/manual.md differ from its headings: %s' % sorted(set(listed) ^ set(expected))[:4])
    shown = re.sub('\3..([^\3]*)\3', r'\1', shown)
    letters = re.sub(r'[^A-Za-z0-9]', '', shown)
    words = set(re.findall(r'[A-Za-z0-9]+', re.sub(r'\]\(#.*?\)', '', written)))
    missing = [word for word in words if word not in letters]
    if missing or len(re.findall(r'(?m)^##+ ', written)) != topics:
        raise RuntimeError('Help > Manual lacks %s, or has another number of topics.' % missing[:5])


def main():
    """Build once, schedule all independent checks, and return one reliable status."""
    global on_windows, CORE, WINDOW
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--new-sums', action='store_true')
    parser.add_argument('--windows', action='store_true', help='check the Windows version, in Wine')
    options = parser.parse_args()
    if options.windows and options.new_sums:
        parser.error('the sums are made on Linux')
    if options.windows:
        on_windows = True
        CORE = [{'folder_linux': 'folder_windows'}.get(part, part) for part in CORE] + ['files_windows']
        WINDOW = [{'graphic_linux': 'graphic_windows'}.get(part, part) for part in WINDOW] + ['clipboard']
    started = time.monotonic()
    files = sorted(str(path) for root in ('demos', 'tests/samples/old-demos', 'var/samples')
                                      for path in Path(root).rglob('*') if path.is_file() and path.suffix.lower() == '.doc')
    if not files:
        print('No sample files found.')
        return 1
    expected, expected_looks = {}, {}
    if not options.new_sums:
        for line in Path('tests/looks.txt').read_text().splitlines():
            digest, kind, path = line.split('  ', 2)
            expected_looks[kind, path] = digest
        for line in Path('tests/saved.txt').read_text().splitlines():
            digest, path = line.split('  ', 1)
            expected[path] = digest
        missing = [path for path in expected if not Path(path).exists() and not path.startswith('var/samples/')]
        if missing:
            raise RuntimeError('Missing samples: ' + ', '.join(missing))
    compiler = shlex.split(os.environ.get('CC', 'x86_64-w64-mingw32-gcc' if on_windows else 'gcc'))
    with tempfile.TemporaryDirectory(prefix='ep-check-') as directory:
        work = Path(directory)
        os.environ['TEMP'] = str(work)
        os.environ['HOME'] = str(work)
        os.environ['XDG_CONFIG_HOME'] = str(work)
        os.environ['TZ'] = 'UTC'
        made_up_printers(work)
        if on_windows:
            # A Windows of its own for the checks, so that they never touch the user's.
            os.environ['WINEPREFIX'] = str(work / 'wine')
            os.environ['WINEDEBUG'] = '-all'
            subprocess.run(['wineboot', '-i'], capture_output=True, timeout=120, check=True)
            keep_wine_running()
        os.environ.setdefault('ASAN_OPTIONS', 'detect_leaks=1:halt_on_error=1')
        os.environ['UBSAN_OPTIONS'] = 'halt_on_error=1:print_stacktrace=1'
        with contextlib.closing(argparse.Namespace(close=stop_wine)), concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
            sources = [('src', part) for part in CORE]
            sources += [('src', part) for part in WINDOW + PRINT]
            objects = {}
            tasks = []
            for folder, part in sources:
                output = work / (part + '.o')
                objects[folder, part] = output
                tasks.append((build_object, (compiler, '%s/%s.c' % (folder, part), output, [], [])))
            # Rename only the definitions: suggest_check wraps calls, including calls inside words.c, to count their cost.
            counted = work / 'counted_words.c'
            counted.write_text(Path('src/words.c').read_text().replace('void words_begin(', 'void counted_begin(')
                               .replace('int words_next(', 'int counted_next('))
            tasks.append((build_object, (compiler, counted, work / 'counted_words.o', ['-Isrc'], [])))
            _, failed = pool_run(pool, tasks)
            if failed:
                return 1
            core = [objects['src', part] for part in CORE]
            tasks = []
            for name, extra in (('words_check', ['words']), ('suggest_check', ['suggest']),
                                ('spelling_check', ['words', 'suggest', 'spelling'])):
                linked = core + [objects['src', part] for part in extra]
                if name == 'suggest_check':
                    linked.append(work / 'counted_words.o')
                tasks.append((link_program, (compiler, 'tests/' + name + '.c', work / name, linked)))
            tasks.append((link_program, (compiler, 'tools/make_words.c', work / 'make_words', [])))
            spelling_tasks = tasks
            names = ['resave' , 'backup_check', 'measure', 'style_key_check']
            tasks = [(link_program, (compiler, 'tests/%s.c' % name, work / name, core)) for name in names]
            tasks += spelling_tasks
            tasks.append((link_program, (compiler, 'tests/hidden_check.c', work / 'hidden_check',
                          core + [objects['src', part] for part in ('lines', 'paper_lines', 'screen_lines', 'sheets', 'printer')])))
            tasks.append((link_program, (compiler, 'tests/breaks_check.c', work / 'breaks_check',
                          core + [objects['src', part] for part in ('lines', 'paper_lines', 'screen_lines', 'printer')])))
            tasks.append((link_program, (compiler, 'tests/pages_check.c', work / 'pages_check',
                          core + [objects['src', part] for part in ('lines', 'paper_lines', 'screen_lines', 'pages', 'printer')])))
            tasks.append((link_program, (compiler, 'tests/sheets_check.c', work / 'sheets_check',
                          core + [objects['src', part] for part in ('lines', 'paper_lines', 'screen_lines', 'sheets', 'printer')])))
            tasks.append((link_program, (compiler, 'tests/notes_check.c', work / 'notes_check',
                          core + [objects['src', part] for part in ('lines', 'paper_lines', 'screen_lines', 'sheets', 'printer')])))
            tasks.append((link_program, (compiler, 'tests/edit_check.c', work / 'edit_check',
                          core + [objects['src', part] for part in ('lines', 'paper_lines', 'screen_lines', 'sheets', 'lists', 'printer')])))
            tasks.append((link_program, (compiler, 'tests/window_check.c', work / 'window_check',
                          core + [objects['src', part] for part in WINDOW + PRINT])))
            tasks.append((link_program, (compiler, 'tests/preferences_check.c', work / 'preferences_check',
                          core + [objects['src', part] for part in ('color_box', 'preferences', 'dialog', 'mouse', 'start_screen')])) )
            printing = core + [objects['src', part] for part in ['lines', 'sheets', 'printer'] + PRINT]
            for name in ('print_check', 'pdf_check', 'text_check', 'printer_check', 'page_picture'):
                tasks.append((link_program, (compiler, 'tests/%s.c' % name, work / name, printing)))
            tasks.append((link_program, (compiler, 'tests/colors_check.c', work / 'colors_check',
                          [objects['src', part] for part in ('color_math', 'colors', 'memory', 'color_file', 'settings', 'view_file', 'view_settings') + (('files_windows',) if on_windows else ())])))
            tasks.append((link_program, (compiler, 'tests/shapes_check.c', work / 'shapes_check', ['src/line_shapes.c'])))
            tasks.append((link_program, (compiler, 'tests/progress_check.c', work / 'progress_check', ['src/progress.c'])))
            tasks.append((link_program, (compiler, 'tests/manual_check.c', work / 'manual_check',
                          core + [objects['src', part] for part in ('manual_view', 'dialog', 'mouse')])))
            tasks.append((link_program, (compiler, 'tools/make_help.c', work / 'make_help', [])))
            tasks.append((link_program, (compiler, 'tests/clipboard_check.c', work / 'clipboard_check', core + ['src/clipboard.c'])))
            tasks.append((link_program, (compiler, 'tests/codes_check.c', work / 'codes_check',
                          [objects['src', part] for part in ('memory', 'codepage') + (('folder_windows', 'files_windows') if on_windows else ('folder_linux',))])))
            if on_windows:
                tasks.append((link_program, (compiler, 'tests/files_check.c', work / 'files_check', core)))
                tasks.append((link_program, (compiler, 'tests/queue_check.c', work / 'queue_check', printing)))
            else: # Only DOS uses the ready-made descriptions, and they are made here.
                tasks.append((link_program, (compiler, 'tests/ready_check.c', work / 'ready_check',
                              [objects['src', part] for part in ('memory', 'codepage', 'folder_linux')])))
                tasks.append((link_program, (compiler, 'tests/lp_check.c', work / 'lp_check', ['src/queue_linux.c', objects['src', 'memory']])))
            _, failed = pool_run(pool, tasks)
            if failed:
                return 1
            run([work / 'make_words', 'words/american.txt', 'American English', work / 'american.lex', 'words/american-common.txt'])
            run([work / 'make_words', 'words/american.txt', 'American English', work / 'plain.lex'])  # words_check expects no common words.
            (work / 'spelling').mkdir()
            (work / 'printers').mkdir()
            (work / 'words').mkdir()
            shutil.copy(work / 'american.lex', work / 'words/american.lex')
            check_manual(work)
            (work / 'codes').mkdir()
            tasks = [(expect_same, (work / 'shapes_check', [])), (expect_same, (work / 'progress_check', [])), (expect_same, (work / 'breaks_check', [])), (expect_same, (work / 'hidden_check', [work])), (expect_same, (work / 'manual_check', [work / 'ep.hlp', work / 'damaged.hlp'])), (expect_same, (work / 'clipboard_check', ['tests/samples/old-demos/NEWSLET.DOC']))]
            tasks += [(check_spelling, (work, 'words_check', ['words/american.txt', work / 'plain.lex', work / 'damaged.lex'])),
                      (check_spelling, (work, 'suggest_check', [work / 'american.lex'])),
                      (check_spelling, (work, 'spelling_check', [work / 'spelling', work / 'american.lex']))]
            tasks.append((window_check, (work, 'tests/samples/old-demos/LETTER.DOC', 'spelling', str(work))))
            tasks.append((expect_same, (work / 'codes_check' , [work / 'codes'])))
            for path in ('demos/TERMPAPR.DOC', 'demos/HANDBOOK.DOC', 'tests/samples/old-demos/REPORT.DOC',
                         'tests/samples/old-demos/SHOPBOOK.DOC', '--rules'):
                tasks.append((expect_same, (work / 'notes_check', [path])))
            looks = [(kind, path) for path in files for kind in ('lines', 'pages', 'drawn')] + [('colors', 'all schemes')]
            tasks += [(look_sum, (work, number, kind, path, expected_looks, options.new_sums)) for number, (kind, path) in enumerate(looks)]
            randomizer = random.Random(550384)
            for number in range(300):
                data = bytearray(Path(randomizer.choice(files)).read_bytes())
                if data:
                    for _ in range(randomizer.randrange(1, 9)):
                        data[randomizer.randrange(len(data))] = randomizer.randrange(256)
                    if randomizer.randrange(8) == 0:
                        del data[randomizer.randrange(len(data)):]
                path = work / ('damaged%03d.DOC' % number)
                path.write_bytes(data)
                tasks.append((damaged_file, (work, number, path)))
                if number % 6 == 0:
                    tasks.append((pdf, (work, number, path, False)))
            tasks += [(text_file, (work, number, data, saved)) for number, (data, saved) in enumerate(text_cases())]
            tasks.append((measure, (work,)))
            tasks.append((printer_test_page, (work,)))
            if on_windows:
                tasks.append((expect_same, (work / 'files_check', [work / 'files'])))
                for number, (path, page) in enumerate((('demos/NEWSLET.DOC', 1), ('demos/HANDBOOK.DOC', 3), ('demos/INVOICE.DOC', 1))):
                    tasks.append((expect_same, (work / 'queue_check', [path, page, 100, work / ('queue%d.bmp' % number)])))
            else:
                tasks.append((expect_same, (work / 'lp_check', [work])))
                (work / 'ready').mkdir()
                for name in ('pdf.epf', 'dmp133.epf'):
                    tasks.append((expect_same, (work / 'ready_check', [shutil.copy('printers/' + name, work / 'ready')])))
            tasks += [(pdf, (work, 1000 + number, path, path in expected)) for number, path in enumerate(files)]
            tasks += [(native_printer, (work, path)) for path in files
                      if path.startswith(('demos/', 'tests/samples/old-demos/'))]
            tasks.append((native_printer, (work, '--made-up')))
            tasks += [(plain_text, (work, number, path, path in expected)) for number, path in enumerate(files)]
            tasks += [(damaged_fonts, (work, number)) for number in range(12)]
            tasks += [(saved_sum, (work, number, path, expected, options.new_sums)) for number, path in enumerate(files)]
            pairs = [('tests/samples/old-demos/HANDBOOK.DOC', 'tests/samples/old-demos/NEWSLET.DOC', '8'),
                     ('var/samples/word55/NEWS.DOC', 'var/samples/word55/OCTOBER.DOC', '32'),
                     ('tests/samples/old-demos/REPORT.DOC', 'var/samples/CLAUDE.DOC', '4'),
                     ('var/samples/ANNOT.DOC', 'var/samples/word55/CHARTEST.DOC', '6'),
                     ('var/samples/BOOK.DOC', 'var/samples/SECT5.DOC', '8'),
                     ('var/samples/CLAUDE4.DOC', 'var/samples/word55/WINNERS.DOC', '5')]
            # Keep substantial edit coverage even without the optional private samples.
            pairs.append(('tests/samples/old-demos/REPORT.DOC', 'tests/samples/old-demos/NEWSLET.DOC', '4'))
            for first, second, pages in pairs:
                if Path(first).exists() and Path(second).exists():
                    for seed in ('1', '2', '3'):
                        tasks.append((expect_same, (work / 'edit_check', [first, second, seed, pages])))
            for path in ('tests/samples/old-demos/HANDBOOK.DOC', 'tests/samples/old-demos/REPORT.DOC', 'tests/samples/old-demos/NEWSLET.DOC',
                         'var/samples/word55/NEWS.DOC', 'var/samples/word55/OCTOBER.DOC',
                         'var/samples/BOOK.DOC', 'var/samples/SECT5.DOC'):
                if Path(path).exists():
                    for seed in ('1', '2'):
                        tasks.append((expect_same, (work / 'pages_check', [path, seed])))
                    for seed in ('1', '2', '3'):
                        tasks.append((expect_same, (work / 'sheets_check', [path, seed])))
                        tasks.append((expect_same, (work / 'sheets_check', [path, seed, '300', 'pdf.epf'])))
                        for printer in ('pdf.epf', '-'):
                            tasks.append((expect_same, (work / 'sheets_check', [path, seed, '150', printer, 'kept'])))
            tasks.append((window_check, (work, 'tests/samples/old-demos/NEWSLET.DOC', 'preview')))
            tasks.append((window_check, (work, 'tests/samples/old-demos/NEWSLET.DOC', 'goto')))
            tasks.append((window_check, (work, 'tests/samples/old-demos/LETTER.DOC', 'word-count')))
            tasks.append((window_check, (work, 'tests/samples/old-demos/NEWSLET.DOC', 'hidden-keys')))
            tasks.append((window_check, (work, 'tests/samples/old-demos/NEWSLET.DOC', 'hidden-layout-keys')))
            tasks.append((window_check, (work, 'tests/samples/old-demos/NEWSLET.DOC', 'all-hidden-keys')))
            tasks.append((window_check, (work, 'tests/samples/old-demos/NEWSLET.DOC', 'all-hidden-layout-keys')))
            tasks.append((window_check, (work, 'tests/samples/old-demos/NEWSLET.DOC', 'hidden-cancel')))
            tasks.append((window_check, (work, 'tests/samples/old-demos/NEWSLET.DOC', 'hidden-layout-cancel')))
            for path in ('demos/INVOICE.DOC', 'demos/TERMPAPR.DOC'):
                tasks.append((window_check, (work, path, 'print')))
            for seed in ('4', '5', '6'):
                tasks.append((window_check, (work, 'tests/samples/old-demos/NEWSLET.DOC', seed, '1500', 'hidden')))
            # The long document has page numbers of one to three digits.
            for seed in ('1', '2', '3'):
                tasks.append((expect_same, (work / 'pages_check', ['tests/samples/old-demos/SHOPBOOK.DOC', seed, '300'])))
                tasks.append((window_check, (work, 'tests/samples/old-demos/SHOPBOOK.DOC', seed, '700')))
            tasks.append((expect_same, (work / 'style_key_check', [])))
            tasks.append((expect_same, (work / 'preferences_check', [work / 'preferences-home'])))
            second = 'var/samples/word55/NEWS.DOC' if Path('var/samples/word55/NEWS.DOC').exists() else 'tests/samples/old-demos/NEWSLET.DOC'
            for room in (0, 5, 20, 40, 60):
                tasks.append((expect_same, (work / 'edit_check', ['tests/samples/old-demos/REPORT.DOC', second, str(room), '6', 'full'], room)))
            for number, path in enumerate(('tests/samples/old-demos/REPORT.DOC', 'var/samples/word55/NEWS.DOC', 'var/samples/BOOK.DOC')):
                if Path(path).exists():
                    tasks.append((backup, (work, number, path)))
            for path in ('tests/samples/old-demos/HANDBOOK.DOC', 'tests/samples/old-demos/NEWSLET.DOC', 'var/samples/word55/NEWS.DOC',
                         'var/samples/word55/OCTOBER.DOC', 'var/samples/CLAUDE.DOC',
                         'var/samples/word55/PRINTERS.DOC', 'README.md'):
                if Path(path).exists():
                    for seed in ('1', '2'):
                        tasks.append((window_check, (work, path, seed)))
            results, failed = pool_run(pool, tasks)
            leftovers = list(work.glob('EP*.TMP')) + (list((work / 'wine').rglob('EPTMP*.TMP')) if on_windows else [])
            if leftovers:
                print('Scratch files were not released: ' + ', '.join(map(str, leftovers)))
                failed = True
            found = dict(result for result in results if result is not None)
            sums = {path: digest for path, digest in found.items() if isinstance(path, str)}
            looks = {key: digest for key, digest in found.items() if isinstance(key, tuple)}
            if options.new_sums and not failed:
                Path('tests/saved.txt').write_text(''.join('%s  %s\n' % (sums[path], path) for path in sorted(sums)))
                Path('tests/looks.txt').write_text(''.join('%s  %s  %s\n' % (looks[key], *key) for key in sorted(looks)))
                print('Wrote %d sums of saved files and %d of looks.' % (len(sums), len(looks)))
            print('%d checks; %.1f seconds; %s.' % (len(tasks), time.monotonic() - started, 'FAILED' if failed else 'passed'))
            return int(failed)


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except Exception as problem:
        print(problem)
        raise SystemExit(1)
