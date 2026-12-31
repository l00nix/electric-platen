"""Build the small ELKS paper font tables from Electric Platen's PDF description."""
import sys
from pathlib import Path

# The document engine uses only CP437 or CP850. Keep every represented
# metric and share width tables where a font's italic widths are identical.
letters = sorted({ord(bytes([i]).decode(cp)) for cp in ('cp437', 'cp850') for i in range(32, 256)})
widths = {}
for line in Path(sys.argv[1]).read_text().splitlines():
    if line.startswith("widths "):
        _, font, style, start, *values = line.split()
        widths.setdefault((int(font), style), {}).update(enumerate(map(int, values), int(start)))

extras = [n for n in letters if n >= 256 and any(n in row for row in widths.values())]
indices = list(range(32, 256)) + extras
tables, keys, sizes = [], [], []
for font in (8, 16):
    for style in ("regular", "bold", "italic", "bold-italic"):
        row = widths[font, style]
        data = []
        for n in indices:
            size = row.get(n) or row[48]
            if size not in sizes:
                sizes.append(size)
            data.append(sizes.index(size))
        if data not in tables:
            tables.append(data)
        keys.append(tables.index(data))
assert len(sizes) <= 256

def table(ctype, name, data):
    print(f"static const {ctype} __far {name}[] = {{")
    for i in range(0, len(data), 16):
        print("   ", ", ".join(map(str, data[i:i+16])) + ",")
    print("};")

print("/* Generated from printers/pdf.epf. */")
print(f"enum {{ WIDTH_COUNT = {len(indices)} }};")
table("uint16_t", "extra_letters", extras)
table("uint16_t", "sizes", sizes)
table("uint8_t", "faces", keys)
table("uint8_t", "widths", [entry for row in tables for entry in row])
