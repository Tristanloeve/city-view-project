"""Finds where a real city's street lamps stand, from the pictures of the town, and writes <province>_lamps.txt.

    python lamps.py <folder with the town files> <province> [picture to look at]

Streets are the grey-brown lines in <province>_town.png. Lamps stand along their edges, in turn on either side, about
30 m apart, and never inside a house in <province>.city. The year a lamp goes up and whether it waits for the walls or
for filled-in land is not written down: the game reads that from the mask and the zones, as it does for the ground.
Streets that are missing from the picture can be added in <province>_streets.txt beside this script.
Needs Pillow, NumPy and SciPy.
"""
import struct
import sys
from pathlib import Path

import numpy as np
import scipy.ndimage as nd
from PIL import Image, ImageDraw

if len(sys.argv) not in (3, 4):
    sys.exit(__doc__)
folder, province = Path(sys.argv[1]), sys.argv[2]
HALF, APART = 3400.0, 30.0  # half the width of the ground, and between lamps, in metres

town = np.asarray(Image.open(folder / f"{province}_town.png").convert("RGB")).astype(np.float32)
size = town.shape[0]
metre = size / (2 * HALF)  # pixels
red, green, blue = town[..., 0], town[..., 1], town[..., 2]
light = town.mean(2)

# where houses stand, from every face of a building that looks up
raw = (folder / f"{province}.city").read_bytes()
version, parts, blocks = struct.unpack_from("<3I", raw, 4)
if raw[:4] != b"CITY" or version != 1 or blocks != 7:
    sys.exit("unknown town file")
table = [struct.unpack_from("<2f3I", raw, 16 + 20 * i) for i in range(parts)]
at = 16 + 20 * parts
sizes = struct.unpack_from("<7I", raw, at)
at += 28
corners = np.frombuffer(raw, np.int16, sizes[0] // 2, at).reshape(-1, 14)
upward = np.frombuffer(raw, np.int8, sizes[0], at).reshape(-1, 28)[:, 17]
index = np.frombuffer(raw, np.uint32, sizes[1] // 4, at + sizes[0])
plan = Image.new("1", (size, size))
pen = ImageDraw.Draw(plan)
for x, z, first, count, base in table:
    faces = index[first:first + count].reshape(-1, 3) + base
    faces = faces[upward[faces[:, 0]] > 40]
    spots = (corners[faces][..., [0, 2]] * 0.05 + np.array([x, z]) + HALF) * metre - 0.5
    for face in spots.reshape(-1, 6).tolist():
        pen.polygon(face, fill=1)
houses = np.asarray(plan)

# paved ground around here, and how much darker this spot is. Grass is green and water blue, neither is a street.
plain = (red > green + 6) & (green > blue + 12) & (light > 110)
around = nd.median_filter(light[::4, ::4], size=25)
around = np.kron(around, np.ones((4, 4), np.float32))[:size, :size]
darker = around - light
carriageway = plain & (darker > 14) & (darker < 46)
carriageway = nd.binary_opening(carriageway, np.ones((2, 2)))  # footpaths and yards are thinner than this
# streets closed to wagons today are only a shade darker, but wide
soft = nd.gaussian_filter(np.where(plain, darker, 0), 1.2)
walked = plain & ~houses & (soft > 0.8) & (soft < 9)
walked = nd.binary_opening(walked, nd.generate_binary_structure(2, 1), iterations=2)
walked &= ~nd.binary_dilation(carriageway, iterations=4)
pieces, n = nd.label(walked, np.ones((3, 3)))
spans = nd.find_objects(pieces)
long_enough = np.array([False] + [max(s[0].stop - s[0].start, s[1].stop - s[1].start) > 45 * metre for s in spans])
walked = long_enough[pieces]
street = carriageway | walked
street &= ~nd.binary_opening(street, np.ones((3, 3)), iterations=int(11 * metre))  # a square or a field, not a street

# rails are thin, dark and close together
rails = nd.uniform_filter(((darker > 40) & plain).astype(np.float32), int(24 * metre)) > 0.12
street &= ~rails

# ground the town never reaches, and that nobody fills in
mask, zones = (Image.open(folder / f"{province}_{name}.png") for name in ("mask", "zones"))
year = np.asarray(mask.convert("RGB").resize((size, size), Image.NEAREST))[..., 0]
filled = np.asarray(zones.convert("RGBA").resize((size, size), Image.NEAREST)).max(2)
street &= (year < 250) | (filled > 127)

# streets the picture hardly shows, traced by hand
by_hand = Path(__file__).with_name(f"{province}_streets.txt")
if by_hand.exists():
    extra = Image.new("1", (size, size))
    pen = ImageDraw.Draw(extra)
    for line in by_hand.read_text().splitlines():
        n = [float(v) for v in line.split("#")[0].split()]
        pen.line([((x + HALF) * metre, (HALF - y) * metre) for x, y in zip(n[::2], n[1::2])], fill=1, width=int(6 * metre))
    street |= np.asarray(extra) & ~houses

# the middle of every street, then lamps along it, each moved out to an edge
deep, edge = nd.distance_transform_edt(street, return_indices=True)
middle = street & (deep >= nd.maximum_filter(deep, 3) - 0.25)
taken, lamps = {}, []
cell = APART * metre
for y, x in np.argwhere(middle).tolist():
    near = (q for j in (-1, 0, 1) for i in (-1, 0, 1) for q in taken.get((int(y // cell) + j, int(x // cell) + i), ()))
    if any((y - a) ** 2 + (x - b) ** 2 < cell * cell for a, b in near):
        continue
    out = np.array([edge[0][y, x] - y, edge[1][y, x] - x], float)
    side = 1 if len(lamps) % 2 else -1
    for spot in (np.array([y, x]) + out * side, np.array([y, x]) - out * side, np.array([y, x], float)):
        j, i = np.clip(np.round(spot).astype(int), 0, size - 1)
        if not houses[j, i] and blue[j, i] < red[j, i]:
            taken.setdefault((int(y // cell), int(x // cell)), []).append((y, x))
            lamps.append(((spot[1] + 0.5) / metre - HALF, HALF - (spot[0] + 0.5) / metre))
            break

target = folder / f"{province}_lamps.txt"
with open(target, "w", newline="\n") as f:
    f.write("# Street lamps, metres east and north of the middle. Made by tools/city_lamps/lamps.py.\n")
    f.writelines(f"{x:.0f} {y:.0f}\n" for x, y in lamps)
print(target.name, len(lamps), "lamps")

if len(sys.argv) == 4:
    picture = Image.fromarray(np.where(houses[..., None], town * 0.7, town).astype(np.uint8))
    pen = ImageDraw.Draw(picture)
    for x, y in lamps:
        i, j = (x + HALF) * metre, (HALF - y) * metre
        pen.ellipse([i - 2, j - 2, i + 2, j + 2], fill=(220, 0, 0))
    picture.save(sys.argv[3])
