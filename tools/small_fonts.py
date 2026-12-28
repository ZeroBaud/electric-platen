#!/usr/bin/env python3
"""Makes the small fonts of Print Preview: small_fonts.py FOLDER_WITH_LIBERATION_FONTS OUTPUT_FOLDER.

It keeps the outlines of the letters that DOS documents can hold, exactly as they are, and leaves out all else: other letters,
the instructions for small sizes, kerning and glyph names. fonts/README.md says where the original fonts come from.
The license, the SIL Open Font License 1.1, allows this under another name than the reserved ones.
"""
from pathlib import Path
import struct
import sys

FAMILIES = {'mono': ('EP Mono', 'Liberation Mono'), 'sans': ('EP Sans', 'Liberation Sans'), 'serif': ('EP Serif', 'Liberation Serif')}
STYLES = {'r': 'Regular', 'b': 'Bold', 'i': 'Italic', 'z': 'Bold Italic'}
COPYRIGHT = 'Digitized data copyright (c) 2010 Google Corporation. Copyright (c) 2012 Red Hat, Inc.'
LICENSE = 'Licensed under the SIL Open Font License, Version 1.1'
LICENSE_ADDRESS = 'https://openfontlicense.org'

# Flags of a glyph that is made of others, such as a letter and its accent.
WORDS, ONE_SCALE, MORE_PARTS, TWO_SCALES, FOUR_SCALES, HAS_INSTRUCTIONS = 1, 8, 32, 64, 128, 256


def word(data, place):
    """An unsigned number of two bytes, the higher one first."""
    return struct.unpack_from('>H', data, place)[0]


def wanted_letters():
    """The letters of the two code pages that Word 5.5 knows, and of Windows' own."""
    letters = set(range(32, 127))
    for page in ('cp437', 'cp850', 'cp1252'):
        letters |= {ord(letter) for letter in bytes(range(128, 256)).decode(page, 'ignore')}
    return sorted(letters)


class Font:
    """A TrueType font with its tables."""

    def __init__(self, data):
        self.tables = {}
        for number in range(word(data, 4)):
            name, _, place, length = struct.unpack_from('>4sIII', data, 12 + number * 16)
            self.tables[name] = data[place:place + length]
        count = word(self.tables[b'maxp'], 4) + 1
        if word(self.tables[b'head'], 50):
            self.places = struct.unpack_from('>%dI' % count, self.tables[b'loca'])
        else:
            self.places = [2 * place for place in struct.unpack_from('>%dH' % count, self.tables[b'loca'])]

    def glyph(self, number):
        """The outline of a glyph."""
        return self.tables[b'glyf'][self.places[number]:self.places[number + 1]]

    def advance(self, number):
        """Its width and left edge, as they are stored."""
        table, wide = self.tables[b'hmtx'], word(self.tables[b'hhea'], 34)
        if number < wide:
            return table[number * 4:number * 4 + 4]
        return table[wide * 4 - 4:wide * 4 - 2] + table[wide * 4 + (number - wide) * 2:][:2]

    def glyph_numbers(self):
        """Which glyph shows each letter (cmap format 4)."""
        table, found = self.tables[b'cmap'], {}
        for number in range(word(table, 2)):
            system, kind, place = struct.unpack_from('>HHI', table, 4 + number * 8)
            if (system, kind) == (3, 1) and word(table, place) == 4:
                break
        else:
            raise SystemExit('This font has no Unicode table of format 4.')
        size = word(table, place + 6)
        for part in range(0, size, 2):
            end, start = word(table, place + 14 + part), word(table, place + 16 + size + part)
            step, range_place = word(table, place + 16 + size * 2 + part), place + 16 + size * 3 + part
            for letter in range(start, min(end, 0xFFFE) + 1):
                glyph = letter
                if word(table, range_place):
                    glyph = word(table, range_place + word(table, range_place) + 2 * (letter - start))
                    if not glyph:
                        continue
                found[letter] = (glyph + step) & 0xFFFF
        return found


def parts_of(glyph):
    """The places in a compound glyph where the numbers of its parts stand, and where the parts end."""
    places, place = [], 10
    while True:
        flags = word(glyph, place)
        places.append(place + 2)
        place += 4 + (4 if flags & WORDS else 2)
        place += 2 if flags & ONE_SCALE else 4 if flags & TWO_SCALES else 8 if flags & FOUR_SCALES else 0
        if not flags & MORE_PARTS:
            return places, place


def is_compound(glyph):
    """Whether a glyph is made of others."""
    return len(glyph) > 0 and struct.unpack_from('>h', glyph)[0] < 0


def without_instructions(glyph, new_numbers):
    """A glyph's outline alone, with the new numbers of its parts."""
    if not glyph:
        return b''
    if is_compound(glyph):
        places, end = parts_of(glyph)
        result = bytearray(glyph[:end])
        for place in places:
            struct.pack_into('>HH', result, place - 2, word(glyph, place - 2) & ~HAS_INSTRUCTIONS, new_numbers[word(glyph, place)])
        result = bytes(result)
    else:
        behind_ends = 10 + 2 * word(glyph, 0)
        result = glyph[:behind_ends] + b'\0\0' + glyph[behind_ends + 2 + word(glyph, behind_ends):]
    return result + b'\0' * (len(result) & 1)


def letter_table(numbers):
    """Writes which glyph shows each letter, in runs of letters whose glyphs follow each other."""
    runs = []
    for letter, glyph in sorted(numbers.items()):
        if runs and letter == runs[-1][1] + 1 and (glyph - letter) & 0xFFFF == runs[-1][2]:
            runs[-1][1] = letter
        else:
            runs.append([letter, letter, (glyph - letter) & 0xFFFF])
    runs.append([0xFFFF, 0xFFFF, 1])
    power = len(runs).bit_length() - 1
    row = lambda values: struct.pack('>%dH' % len(runs), *values)
    body = struct.pack('>4H', len(runs) * 2, 2 << power, power, len(runs) * 2 - (2 << power))
    body += row([end for _, end, _ in runs]) + b'\0\0' + row([start for start, _, _ in runs])
    body += row([step for _, _, step in runs]) + row([0] * len(runs))
    return struct.pack('>HHHHI', 0, 1, 3, 1, 12) + struct.pack('>HHH', 4, len(body) + 6, 0) + body


def name_table(family, original, style):
    """Writes the font's names, its copyright and its license."""
    full = family if style == 'Regular' else family + ' ' + style
    names = {0: COPYRIGHT, 1: family, 2: style, 3: 'Electric Platen: ' + full, 4: full, 5: 'Version 2.1.5',
             6: family.replace(' ', '') + '-' + style.replace(' ', ''),
             10: 'Made from %s 2.1.5 for Electric Platen: fewer letters, and no instructions.' % original, 13: LICENSE, 14: LICENSE_ADDRESS}
    records, texts = b'', b''
    for number, text in names.items():
        text = text.encode('utf-16-be')
        records += struct.pack('>6H', 3, 1, 0x409, number, len(text), len(texts))
        texts += text
    return struct.pack('>HHH', 0, len(names), 6 + len(records)) + records + texts


def check_sum(data):
    """The sum that TrueType keeps for each table."""
    data += b'\0' * (-len(data) % 4)
    return sum(struct.unpack('>%dI' % (len(data) // 4), data)) & 0xFFFFFFFF


def font_file(tables):
    """Puts the tables together to a font file."""
    power = len(tables).bit_length() - 1
    start = struct.pack('>IHHHH', 0x10000, len(tables), 16 << power, power, len(tables) * 16 - (16 << power))
    place, folder, body = 12 + 16 * len(tables), b'', b''
    for name, data in sorted(tables.items()):
        folder += struct.pack('>4sIII', name, check_sum(data), place + len(body), len(data))
        body += data + b'\0' * (-len(data) % 4)
    result = bytearray(start + folder + body)
    number = sorted(tables).index(b'head')
    head_place = struct.unpack_from('>I', result, 12 + number * 16 + 8)[0]
    struct.pack_into('>I', result, head_place + 8, (0xB1B0AFBA - check_sum(bytes(result))) & 0xFFFFFFFF)
    return bytes(result)


def small_font(data, family, original, style):
    """Makes the small font from the bytes of the original one."""
    font = Font(data)
    present = font.glyph_numbers()
    letters = {letter: present[letter] for letter in wanted_letters() if letter in present}
    kept = list(dict.fromkeys([0, *letters.values()]))  # Glyph 0 stands for a letter that the font hasn't got.
    for number in kept:  # The list grows while it is read: parts can have parts.
        glyph = font.glyph(number)
        if is_compound(glyph):
            for place in parts_of(glyph)[0]:
                if word(glyph, place) not in kept:
                    kept.append(word(glyph, place))
    new_numbers = {old: new for new, old in enumerate(kept)}
    outlines, places = b'', [0]
    for number in kept:
        outlines += without_instructions(font.glyph(number), new_numbers)
        places.append(len(outlines))
    assert places[-1] < 0x20000, 'Too large for the short table of places.'

    head, measures, most = (bytearray(font.tables[name]) for name in (b'head', b'hhea', b'maxp'))
    struct.pack_into('>I', head, 8, 0)
    struct.pack_into('>H', head, 50, 0)  # Short places.
    struct.pack_into('>H', measures, 34, len(kept))
    struct.pack_into('>H', most, 4, len(kept))
    struct.pack_into('>7H', most, 14, 1, 0, 0, 0, 0, 0, 0)  # One zone, and nothing that instructions need.
    about = bytearray(font.tables[b'OS/2'])
    struct.pack_into('>HH', about, 64, min(letters), max(letters))
    return font_file({
        b'head': bytes(head), b'hhea': bytes(measures), b'maxp': bytes(most), b'OS/2': bytes(about),
        b'hmtx': b''.join(font.advance(number) for number in kept),
        b'cmap': letter_table({letter: new_numbers[old] for letter, old in letters.items()}),
        b'loca': struct.pack('>%dH' % len(places), *(place // 2 for place in places)), b'glyf': outlines,
        b'name': name_table(family, original, style),
        b'post': struct.pack('>I', 0x30000) + font.tables[b'post'][4:32]})


def main():
    source, output = Path(sys.argv[1]), Path(sys.argv[2])
    for short, (family, original) in FAMILIES.items():
        for letter, style in STYLES.items():
            name = '%s-%s.ttf' % (short, letter)
            path = source / name
            if not path.exists():
                path = source / ('%s-%s.ttf' % (original.replace(' ', ''), style.replace(' ', '')))
            data = path.read_bytes()
            result = small_font(data, family, original, style)
            (output / name).write_bytes(result)
            print('%-12s %4d KB, was %d KB' % (name, (len(result) + 1023) // 1024, (len(data) + 1023) // 1024))


if __name__ == '__main__':
    main()
