#!/usr/bin/env python3
"""Draws the icon of the Windows version, the typewriter of the start screen on Word's blue: make_icon.py OUTPUT.ico"""
from pathlib import Path
import struct
import sys
import zlib

GRID = 16   # The drawing is made of these squares, so that it is sharp at 16, 32, 48, 64 and 256 dots.
FINE = 4    # At other sizes a dot is the average of so many points across and down.
SIZES = (16, 20, 24, 32, 40, 48, 64, 256)
BLUE, WHITE, LETTERS, BLACK, KNOB, BODY, EDGE = '0000AA', 'FFFFFF', '5555AA', '202020', '888888', 'CCCCCC', 'AAAAAA'
# Left, top, right, bottom and color. Later ones cover earlier ones.
PARTS = [(1, 0, 15, 16, BLUE), (0, 1, 16, 15, BLUE),                                       # Its corners are cut off.
         (4, 1, 12, 7, WHITE), (5, 2, 11, 3, LETTERS), (5, 4, 9, 5, LETTERS),              # The paper.
         (1, 6, 2, 9, KNOB), (14, 6, 15, 9, KNOB), (2, 7, 14, 8, BLACK),                   # The platen and its knobs.
         (3, 8, 13, 10, BODY), (2, 10, 14, 15, BODY), (2, 14, 14, 15, EDGE),
         *[(column, 10, column + 1, 11, BLACK) for column in (3, 5, 7, 9, 11)],            # The keys.
         *[(column, 12, column + 1, 13, BLACK) for column in (4, 6, 8, 10, 12)]]


def point(across, down):
    """The color at a place of the grid as red, green, blue and how solid it is."""
    for left, top, right, bottom, color in reversed(PARTS):
        if left <= across < right and top <= down < bottom:
            return (*bytes.fromhex(color), 255)
    return (0, 0, 0, 0)


def picture(size):
    """The rows of dots of the icon in one size."""
    places = [(number + .5) * GRID / (size * FINE) for number in range(size * FINE)]
    rows = []
    for row in range(size):
        dots = []
        for column in range(size):
            points = [point(across, down) for down in places[row * FINE:(row + 1) * FINE]
                      for across in places[column * FINE:(column + 1) * FINE]]
            solid = sum(part[3] for part in points)
            colors = [sum(part[number] * part[3] for part in points) // solid if solid else 0 for number in range(3)]
            dots.append((*colors, solid // len(points)))
        rows.append(dots)
    return rows


def as_png(rows):
    """Windows takes the largest size as PNG."""
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    size = len(rows)
    data = b''.join(b'\0' + bytes(value for dot in row for value in dot) for row in rows)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(data, 9)) + chunk(b'IEND', b''))


def as_bitmap(rows):
    """The smaller sizes are bitmaps, from the bottom up, with a mask for programs that don't know transparency."""
    size = len(rows)
    width = (size + 31) // 32 * 4
    dots = b''.join(bytes((blue, green, red, solid)) for row in reversed(rows) for red, green, blue, solid in row)
    mask = b''.join(int(''.join('0' if dot[3] else '1' for dot in row).ljust(width * 8, '0'), 2).to_bytes(width, 'big')
                    for row in reversed(rows))
    return struct.pack('<IiiHHIIiiII', 40, size, size * 2, 1, 32, 0, len(dots) + len(mask), 0, 0, 0, 0) + dots + mask


def main():
    images = [as_png(picture(size)) if size == 256 else as_bitmap(picture(size)) for size in SIZES]
    place = 6 + 16 * len(images)
    header = struct.pack('<HHH', 0, 1, len(images))
    for size, image in zip(SIZES, images):
        header += struct.pack('<BBBBHHII', size % 256, size % 256, 0, 0, 1, 32, len(image), place)
        place += len(image)
    Path(sys.argv[1]).write_bytes(header + b''.join(images))


main()
