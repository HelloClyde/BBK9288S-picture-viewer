"""Run the image decoder and viewer checks on the host with GCC and Pillow."""
import argparse
from io import BytesIO
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

from PIL import Image, ImageDraw


ROOT = Path(__file__).resolve().parents[1]


def interlaced_png(image):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))

    raw = bytearray()
    for x0, y0, dx, dy in ((0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4),
                           (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2)):
        for y in range(y0, image.height, dy):
            raw.append(0)
            for x in range(x0, image.width, dx):
                raw.extend(image.getpixel((x, y)))
    header = struct.pack('>IIBBBBB', *image.size, 8, 6, 0, 0, 1)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) +
            chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))


def make_inputs(directory):
    gray = Image.new('L', (320, 424))
    draw = ImageDraw.Draw(gray)
    for y in range(4):
        for x in range(4):
            left, top = 80 * x, 106 * y
            draw.rectangle((left, top, left + 79, top + 105), fill=(4 * y + x) * 17)
    gray.save(directory / 'gray.png')
    gray.save(directory / 'gray.jpg', quality=100)
    gray.convert('RGB').save(directory / 'gray.bmp')
    gray.convert('P').save(directory / 'gray.gif')
    gray.save(directory / 'progressive.jpeg', progressive=True, quality=96)
    gray.convert('RGB').save(directory / 'progressive-rgb.jpeg', progressive=True, quality=96)

    large = Image.new('RGB', (1920, 1080), (24, 48, 90))
    draw = ImageDraw.Draw(large)
    draw.rectangle((0, 0, 420, 520), fill=(207, 18, 95))
    draw.rectangle((490, 240, 1600, 860), fill=(160, 113, 57))
    for extension in ('jpg', 'png', 'bmp'):
        large.save(directory / f'large.{extension}')

    alpha = Image.new('RGBA', (113, 89), (70, 10, 210, 0))
    draw = ImageDraw.Draw(alpha)
    draw.rectangle((11, 9, 90, 71), fill=(200, 60, 122, 119))
    alpha.save(directory / 'alpha.png')
    (directory / 'interlaced.png').write_bytes(interlaced_png(alpha))
    (directory / 'truncated.png').write_bytes((directory / 'alpha.png').read_bytes()[:-10])


def check_pixels(source, output):
    with Image.open(source) as image, Image.open(BytesIO(output.read_bytes())) as decoded:
        large = image.size == (1920, 1080)
        stride = 4 if large else 1
        expected_size = (480, 270) if large else image.size
        assert decoded.size == expected_size, source.name
        rgb = image.convert('RGBA')
        for x, y in ((0, 0), (decoded.width // 2, decoded.height // 2),
                     (decoded.width - 1, decoded.height - 1)):
            r, g, b, a = rgb.getpixel((x * stride, y * stride))
            gray = (77 * r + 150 * g + 29 * b + 128) >> 8
            expected = (gray * a + 255 * (255 - a) + 127) // 255
            tolerance = 4 if image.format == 'JPEG' else 1
            actual = decoded.getpixel((x, y))
            assert abs(actual - expected) <= tolerance, (source.name, x, y, actual, expected)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default=os.environ.get('CC', 'gcc'), help='host C compiler path')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='9288s-viewer-test-') as folder:
        directory = Path(folder)
        program = directory / ('host-test.exe' if os.name == 'nt' else 'host-test')
        subprocess.run([args.cc, '-std=c11', '-O2', 'tests/host.c', '-o', str(program)],
                       cwd=ROOT, check=True)
        make_inputs(directory)
        corrupt = directory / 'truncated.png'
        output = directory / 'decoded.pgm'
        for source in sorted(directory.iterdir()):
            if source in (program, corrupt, output):
                continue
            subprocess.run([str(program), str(source), str(output), str(corrupt)], check=True)
            check_pixels(source, output)
            print(f'PASS {source.name}')


if __name__ == '__main__':
    main()
