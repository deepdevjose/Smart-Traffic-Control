"""Generate a printable SVG for the Smart Traffic test-plate recogniser."""

import argparse
from pathlib import Path
import re

WIDTH, HEIGHT = 42, 14
BORDER = "#ff00b0"
SOURCE = Path(__file__).resolve().parents[1] / "main" / "plate.c"


def glyphs():
    source = SOURCE.read_text()
    alphabet = re.search(r'symbols\[\] = "([A-Z0-9]+)"', source).group(1)
    block = source.split(" glyphs[][7] = {", 1)[1].split("};", 1)[0]
    rows = [tuple(map(int, item.split(","))) for item in re.findall(r"\{([\d,]+)\}", block)]
    return dict(zip(alphabet, rows, strict=True))


def marks(plate):
    font = glyphs()
    for index, char in enumerate(plate):
        for y, row in enumerate(font[char], start=3):
            for x in range(5):
                if row & (1 << (4 - x)):
                    yield 3 + 6 * index + x, y


def svg(plate):
    pixels = "".join(f'<rect x="{x}" y="{y}" width="1" height="1"/>\n' for x, y in marks(plate))
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="210mm" height="70mm" viewBox="0 0 {WIDTH} {HEIGHT}">
<title>Smart Traffic test plate {plate}</title>
<rect width="{WIDTH}" height="{HEIGHT}" fill="{BORDER}"/>
<rect x="1" y="1" width="{WIDTH - 2}" height="{HEIGHT - 2}" fill="white"/>
<g fill="black">
{pixels}</g>
</svg>
'''


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plate", help="Three letters followed by three digits, for example ABC123")
    parser.add_argument("--output", type=Path, default=Path("test-plate.svg"))
    args = parser.parse_args()
    text = args.plate.strip().upper()
    if not re.fullmatch("[A-Z]{3}[0-9]{3}", text):
        parser.error("Use three letters followed by three digits")
    args.output.write_text(svg(text))
