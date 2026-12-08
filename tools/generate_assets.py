"""Generate the launcher icon and a UI-only glyph subset from Fusion Pixel 12px."""
import argparse
from pathlib import Path
import re
from zipfile import ZipFile

from PIL import Image, ImageDraw


ROOT = Path(__file__).resolve().parents[1]


def font(archive):
    viewer = (ROOT / 'src/viewer.c').read_text(encoding='utf-8')
    labels = re.findall(r'"([^"\n]*)"', viewer)
    chars = {ord(char) for char in ''.join(labels)} | {ord(' ')}
    with ZipFile(archive) as fonts:
        path, = (name for name in fonts.namelist() if name.endswith('zh_hans.bdf'))
        bdf = fonts.read(path).decode('utf-8')

    entries = {}
    for item in re.finditer(r'ENCODING (\d+)\n.*?DWIDTH (\d+) 0\nBBX (\d+) (\d+) (-?\d+) (-?\d+)\nBITMAP\n(.*?)ENDCHAR', bdf, re.S):
        code, advance, width, height, left, bottom = map(int, item.groups()[:6])
        if code not in chars:
            continue
        rows = [0] * 12
        top = 11 - height - bottom
        for i, value in enumerate(item[7].splitlines()):
            expanded = int(value, 16) >> ((8 - width % 8) % 8)
            for x in range(width):
                if 0 <= top + i < 12 and 0 <= left + x < advance and expanded & (1 << (width - x - 1)):
                    rows[top + i] |= 0x8000 >> (left + x)
        entries[code] = (advance, rows)

    if chars - entries.keys():
        raise ValueError(f'Missing glyphs: {sorted(chars - entries.keys())}')
    header = [
        '/* Fusion Pixel 12px zh_Hans, SIL OFL 1.1. See assets/Fusion-Pixel-OFL.txt. */',
        'typedef struct { uint16_t code; uint8_t advance; uint16_t rows[12]; } Glyph;',
        'static const Glyph glyphs[] = {',
    ]
    for code, (advance, rows) in sorted(entries.items()):
        header.append(f'    {{0x{code:04x}, {advance:2}, {{{", ".join(f"0x{row:04x}" for row in rows)}}}}},')
    (ROOT / 'src/ui_font.h').write_text('\n'.join(header + ['};', '']), encoding='utf-8', newline='\n')


def icon():
    picture = Image.new('L', (32, 32), 255)
    draw = ImageDraw.Draw(picture)
    draw.rectangle((5, 6, 30, 26), outline=85)
    draw.rectangle((2, 3, 27, 23), fill=255, outline=0)
    draw.rectangle((4, 5, 25, 21), fill=170)
    draw.rectangle((18, 7, 21, 10), fill=255)
    draw.polygon([(4, 21), (14, 10), (25, 21)], fill=85)
    draw.polygon([(4, 21), (9, 14), (17, 21)], fill=0)
    pixels = [pixel // 85 for pixel in picture.tobytes()]
    packed = bytes((a << 6) | (b << 4) | (c << 2) | d for a, b, c, d in zip(
        pixels[0::4], pixels[1::4], pixels[2::4], pixels[3::4]))
    descriptor = bytes.fromhex('10 00 10 00 00 02 00 00 20 00 40 00 00 02 00 00')
    (ROOT / 'assets/viewer.ico.bin').write_bytes(descriptor + packed * 2)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('font_archive', type=Path, help='Fusion Pixel proportional 12px BDF release ZIP')
    args = parser.parse_args()
    font(args.font_archive)
    icon()
