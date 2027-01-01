#!/usr/bin/env python3
"""Makes a test print from a printer's description, to measure the printer with: printer_test_page.py DESCRIPTION.epf OUTPUT.prn
docs/add-a-printer.md says how to use it. All printer codes come from the description. It only writes a file and never prints."""
from pathlib import Path
import shlex
import sys

LINES = 60                                        # The most lines on a sheet, at 6 to an inch.
WIDTH = 7                                         # No line is longer than this many inches,
STEPS = 420                                       # and no unknown step is taken further than this, so that nothing leaves the paper.
OTHER_ROWS = ('ep-printer-fonts', 'name', 'use', 'shape', 'every-letter', 'widths', 'paper-start')  # Known, but not needed here.


def code(words, place=0):
    """The bytes of a code. `high` and `low` stand for the two bytes of a place or a height."""
    return bytes(place // 256 if word == 'high' else place % 256 if word == 'low' else int(word) for word in words)


def positive(word):
    """A number above 0."""
    if int(word) <= 0:
        raise ValueError
    return int(word)


def read_row(kind, values, found):
    """Keeps one row of the description. Anything that isn't right raises ValueError or IndexError, an unknown row KeyError."""
    if kind == 'font':
        number, name, pitch, _ = values
        name.encode('ascii')
        if int(number) in found['fonts'] or not 0 <= int(number) <= 63 or int(pitch) < 0:
            raise ValueError
        found['fonts'][int(number)] = (name, int(pitch))
    elif kind == 'select':
        found['selects'][int(values[0])] = code(values[1:])
    elif kind == 'look':
        end = values.index('end')
        found['looks'][values[0]] = (code(values[1:end]), code(values[end + 1:]))
    elif kind == 'twice':
        found['twice'].add(int(values[0]))
    elif kind == 'place-step':
        found['steps'][int(values[0])] = positive(values[1])
    elif kind in ('begin', 'finish'):
        found[kind] = code(values)
    elif kind == 'place':
        found[kind] = (int(values[0]), positive(values[1]), values[2:])
        code(values[2:])
    elif kind == 'line-height':
        found[kind] = (positive(values[0]), values[1:])
        code(values[1:])
    elif kind == 'line-width':
        found[kind] = positive(values[0])
    elif kind == 'letters':
        page, first, last = map(int, values)
        if not 128 <= first <= last <= 255:
            raise ValueError
        found[kind] = (page, first, last)
    elif kind not in OTHER_ROWS:
        raise KeyError(kind)


def read_description(path):
    """Reads the rows that the test needs, and says in plain words what is wrong or missing."""
    found = {'fonts': {}, 'selects': {}, 'looks': {}, 'steps': {}, 'twice': set()}
    for number, line in enumerate(path.read_text(encoding='utf-8', errors='replace').splitlines(), 1):
        kind = 'text'
        try:
            words = shlex.split(line, comments=True)
            if words:
                kind = words[0]
                read_row(kind, words[1:], found)
        except KeyError:
            raise ValueError('Line %d: there is no row called "%s".' % (number, kind)) from None
        except (ValueError, IndexError):
            raise ValueError("Line %d: this %s row isn't right. printers/README.md shows how it should look." % (number, kind)) from None
    if not found['fonts']:
        raise ValueError('The file has no font row.')
    if not found.get('begin'):
        raise ValueError('The file has no begin row, so it has no codes to test.')
    for number in found['fonts']:
        if not found['selects'].get(number):
            raise ValueError('Font %d has no select row.' % number)
    if 'place' in found and found['place'][0] not in found['fonts']:
        raise ValueError('The place row names font %d, which has no font row.' % found['place'][0])
    return found


def title(found, number):
    """The line above what a font prints."""
    return ('Font %d: %s' % (number, found['fonts'][number][0]))[:70].encode()


def width_section(found):
    """A ruler in each font, made of its own letters."""
    inches = min(6, found.get('line-width', 6 * 1440) // 1440)
    rows = [b'A. Widths: each mark should be 1 inch from the next.', b'Measure from the first to the last.']
    for number, (_, pitch) in found['fonts'].items():
        ruler = '|' + ''.join('.' * (pitch - 2) + '%d|' % inch for inch in range(1, inches + 1))
        rows += [title(found, number), found['selects'][number] + ruler.encode() if pitch > 1 else b'(Its letters have widths of their own.)']
    return rows


def look_section(found):
    """Each look in each font, between plain words. Wide fonts get short words, to stay on the paper."""
    looks, rows = found['looks'], [b'B. Looks: each word names its own look. The last one must be plain again.']
    mixed = [look for look in ('bold', 'italic', 'underline') if look in looks]
    for number, (_, pitch) in found['fonts'].items():
        words = [('plain', [])] + [(look, [look]) for look in looks] + ([('all', mixed)] if len(mixed) > 1 else []) + [('plain', [])]
        if sum(len(word) + 1 for word, _ in words) > WIDTH * (pitch or 10):
            words = [(word[:3], which) for word, which in words]
        rows += [title(found, number), found['selects'][number] + b' '.join(
            b''.join(looks[look][0] for look in which) + word.encode() + b''.join(looks[look][1] for look in which) for word, which in words)]
        if number in found['twice']:
            once = b'This line is printed twice.'
            rows.append(found['selects'][number] + once + b'\r' + found['selects'][number] + once)
    return rows


def move_sections(found, first):
    """The head is moved to each inch: once in fonts whose steps are known, and with several guesses in the others."""
    place_font, unit, template = found['place']
    selects, sections = found['selects'], []
    if found['fonts'][first][1] == 10:
        ruler = selects[first] + b'0---------1---------2---------3---------4---------5---------6'
    else:
        ruler = selects[place_font] + b'0' + b''.join(code(template, inch * unit) + b'%d' % inch for inch in range(1, 7))
    known = {place_font: unit, **found['steps']}

    def moved(number, step, inches):
        """A row with the number of each inch at the place where it should be."""
        return selects[number] + b'0' + b''.join(code(template, inch * step) + b'%d' % inch for inch in range(1, inches + 1))

    rows = [b'C. Moving the head: the numbers should be under those of the ruler.', ruler]
    for number, step in known.items():
        if number in found['fonts']:
            rows += [title(found, number), moved(number, step, 6)]
    sections.append(rows)
    for number in found['fonts']:
        if number not in known:
            rows = [title(found, number) + b', step not known.', b'The right row has its numbers under those of the ruler.', ruler]
            for step in (60, 72, 90, 120, 144, 180, 240):
                rows += [b'%d steps to an inch:' % step, moved(number, step, min(6, STEPS // step))]
            sections.append(rows)
    return sections


def height_section(found):
    """Pairs of lines at three distances. The height goes in front of the line that it follows."""
    units, template = found['line-height']
    usual = code(template, units // 6) if units % 6 == 0 else b''
    rows = [b'D. Line height: from each line to the one below it.']
    for part in (8, 6, 4):
        if units % part == 0 and units // part < 256:
            rows += [code(template, units // part) + b'From here ...', usual + b'... to here it should be 1/%d inch.' % part]
    return rows


def letter_section(found):
    """All letters above 127 that the description promises, 16 on a line behind the number of the first."""
    page, first, last = found['letters']
    return [b'E. Letters of code page %d: compare them with the table in the manual.' % page] + [
        b'%d: ' % start + bytes(range(start, min(start + 16, last + 1))) for start in range(first, last + 1, 16)]


def make_job(found):
    """Puts the sections on sheets. After each line the first font comes back, so that a bad code spoils only one line."""
    first = next(iter(found['fonts']))
    reset = b''.join(end for _, end in found['looks'].values()) + found['selects'][first]
    sections = [width_section(found), look_section(found)]
    sections += move_sections(found, first) if 'place' in found else []
    sections += [height_section(found)] if 'line-height' in found else []
    sections += [letter_section(found)] if 'letters' in found else []
    job = found['begin'] + reset + b'|<- 1. Measure from here to the left and to the top edge of the paper.\r\n'
    used, sheets = 1, 1
    for section in sections:
        while section:                            # A section goes to a new sheet if it doesn't fit, and is split only if it is longer than one.
            if used + 1 + len(section) > LINES and used:
                job, used, sheets = job + b'\r\f', 0, sheets + 1
            part, section = section[:LINES - 1], section[LINES - 1:]
            job += b'\r\n' + b''.join(row + reset + b'\r\n' for row in part)
            used += 1 + len(part)
    job += b'\r\f|<- 2. This line should be as far from the top edge as line 1 of sheet 1.\r\nEND OF THE TEST\r\f'
    return job + found.get('finish', b''), sheets + 1


def main():
    """Makes the whole test first, so that a mistake in the description leaves no file behind."""
    if len(sys.argv) != 3:
        print('Usage: printer_test_page.py DESCRIPTION.epf OUTPUT.prn')
        return 1
    try:
        job, sheets = make_job(read_description(Path(sys.argv[1])))
        Path(sys.argv[2]).write_bytes(job)
    except (ValueError, OSError) as problem:
        print(problem)
        return 1
    print('%s: %d bytes, %d sheets' % (sys.argv[2], len(job), sheets))
    return 0


if __name__ == '__main__':
    sys.exit(main())
