"""Generates every sample asset in Game/assets. Needs only Python: python Tools/make_assets.py"""
import json
import math
import random
import struct
import wave
import zlib
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "Game" / "assets"
SIZE = 512


def png(width, height, rows):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    raw = b"".join(b"\0" + bytes(row) for row in rows)
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


def noise(size, cells, seed):
    """Smooth random values from 0 to 1 that repeat at the edges."""
    rng = random.Random(seed)
    grid = [[rng.random() for _ in range(cells)] for _ in range(cells)]
    steps = []
    for i in range(size):
        at = i * cells / size
        a = int(at)
        t = at - a
        steps.append((a % cells, (a + 1) % cells, t * t * (3 - 2 * t)))
    out = []
    for y0, y1, ty in steps:
        row = [grid[y0][x] * (1 - ty) + grid[y1][x] * ty for x in range(cells)]
        out.append([row[x0] * (1 - tx) + row[x1] * tx for x0, x1, tx in steps])
    return out


def layered(size, cells, octaves, seed):
    total = [[0.0] * size for _ in range(size)]
    weight, used = 1.0, 0.0
    for o in range(octaves):
        layer = noise(size, cells * 2 ** o, seed + o)
        for row, extra in zip(total, layer):
            for x in range(size):
                row[x] += extra[x] * weight
        used += weight
        weight *= 0.55
    return [[v / used for v in row] for row in total]


def cells(size, count, seed):
    """Distance to the nearest and second nearest of some scattered points, repeating at the edges."""
    rng = random.Random(seed)
    step = size / count
    points = [[((x + rng.uniform(0.1, 0.9)) * step, (y + rng.uniform(0.1, 0.9)) * step, rng.random())
               for x in range(count)] for y in range(count)]
    out = []
    for y in range(size):
        cy = int(y / step)
        row = []
        for x in range(size):
            cx = int(x / step)
            best = second = 1e9
            shade = 0
            for j in (cy - 1, cy, cy + 1):
                for i in (cx - 1, cx, cx + 1):
                    px, py, tone = points[j % count][i % count]
                    px += (i - i % count) * step
                    py += (j - j % count) * step
                    d = math.hypot(px - x, py - y)
                    if d < best:
                        best, second, shade = d, best, tone
                    elif d < second:
                        second = d
            row.append((best / step, second / step, shade))
        out.append(row)
    return out


def to_color(heights, pick):
    return [[max(0, min(255, int(c * 255))) for x, h in enumerate(row) for c in pick(x, y, h)]
            for y, row in enumerate(heights)]


def to_normals(heights, strength):
    size = len(heights)
    rows = []
    for y in range(size):
        up, here, down = heights[y - 1], heights[y], heights[(y + 1) % size]
        row = []
        for x in range(size):
            dx = (here[x - 1] - here[(x + 1) % size]) * strength
            dy = (down[x] - up[x]) * strength
            scale = 127.5 / math.sqrt(dx * dx + dy * dy + 1)
            row += (int(127.5 + dx * scale), int(127.5 + dy * scale), int(127.5 + scale))
        rows.append(row)
    return rows


def mix(a, b, t):
    return tuple(p + (q - p) * t for p, q in zip(a, b))


def grass():
    base, fine = layered(SIZE, 6, 4, 1), noise(SIZE, 170, 9)
    rng = random.Random(4)
    heights = [[0.55 * b + 0.25 * f for b, f in zip(*rows)] for rows in zip(base, fine)]
    for _ in range(9000):
        x, y, lean = rng.randrange(SIZE), rng.randrange(SIZE), rng.uniform(-0.6, 0.6)
        tall, lift = rng.randrange(7, 17), rng.uniform(0.05, 0.3)
        for i in range(tall):
            heights[(y - i) % SIZE][int(x + lean * i) % SIZE] += lift * i / tall
    color = to_color(heights, lambda x, y, h: mix((0.56, 0.66, 0.5), (1.0, 1.0, 0.82), min(1, h * 1.05)))
    return color, to_normals(heights, 2.2)


def rock():
    shapes, rough = cells(SIZE, 5, 21), layered(SIZE, 8, 5, 30)
    heights = []
    for row, grain in zip(shapes, rough):
        heights.append([min(1, (s - b) * 3.2) * 0.55 + tone * 0.2 + g * 0.4 for (b, s, tone), g in zip(row, grain)])
    color = to_color(heights, lambda x, y, h: mix((0.42, 0.4, 0.42), (1.0, 0.97, 0.92), min(1, h)))
    return color, to_normals(heights, 5)


def bricks():
    rough, rng = layered(SIZE, 10, 4, 50), random.Random(7)
    across, down, gap = 4, 8, 7
    wide, tall = SIZE // across, SIZE // down
    tone = [[rng.random() for _ in range(across)] for _ in range(down)]
    heights, tones = [], []
    for y in range(SIZE):
        r = y // tall
        edge_y = min(y % tall, tall - 1 - y % tall)
        line, shade = [], []
        for x in range(SIZE):
            sx = (x + (r % 2) * wide // 2) % SIZE
            edge = min(edge_y, sx % wide, wide - 1 - sx % wide)
            raised = max(0.0, min(1.0, (edge - gap / 2 + (rough[y][x] - 0.5) * 7) / 5))
            line.append(raised * 0.8 + rough[y][x] * 0.25)
            shade.append(0.62 + raised * (0.2 + tone[r][sx // wide] * 0.18))
        heights.append(line)
        tones.append(shade)
    color = to_color(heights, lambda x, y, h: mix((0, 0, 0), (1.0, 0.98, 0.95), tones[y][x] * (0.72 + rough[y][x] * 0.55)))
    return color, to_normals(heights, 2)


def crate():
    size = 256
    rough = layered(size, 4, 4, 70)
    grain = noise(size, 64, 80)
    heights, colors = [], []
    for y in range(size):
        line, row = [], []
        for x in range(size):
            border = min(x, y, size - 1 - x, size - 1 - y)
            diagonal = abs(x - y) < 21
            if border < 34:
                along, seam = (y, x) if min(x, size - 1 - x) < min(y, size - 1 - y) else (x, y)
                level, seam_gap = 1.0, min(border, 34 - border)
                bolt = min(math.hypot(x - a, y - b) for a in (17, size - 18) for b in (17, size - 18))
            elif diagonal:
                along, seam, level, seam_gap, bolt = (x + y) // 2, x - y, 0.8, 21 - abs(x - y), 99
            else:
                along, seam, level, seam_gap, bolt = y, x, 0.45, min((x - 34) % 47, 47 - (x - 34) % 47), 99
            streak = grain[seam % size][(along // 5) % size] * 0.6 + rough[y][x] * 0.4
            groove = min(1.0, max(0.0, seam_gap / 3.5))
            h = level * (0.55 + 0.45 * groove) + streak * 0.12
            shade = (0.5 + 0.5 * groove) * (0.62 + 0.25 * level + 0.35 * (streak - 0.4))
            tint = mix((0.62, 0.38, 0.2), (0.95, 0.68, 0.4), streak)
            if bolt < 7:
                h, shade, tint = 1.15 - bolt * 0.02, 0.8, (0.45, 0.45, 0.5)
            line.append(h)
            row.extend(max(0, min(255, int(c * shade * 255))) for c in tint)
        heights.append(line)
        colors.append(row)
    return colors, to_normals(heights, 3.5)


def metal():
    size = 256
    scratches, heights, colors = noise(size, 90, 91), [], []
    for y in range(size):
        line, row = [], []
        for x in range(size):
            border = min(x, y, size - 1 - x, size - 1 - y)
            bolt = min(math.hypot(x - a, y - b) for a in (38, 128, 217) for b in (38, 217))
            stripe = border < 24
            h = 0.9 if stripe else 0.6
            if not stripe:
                u, v = (x + y) % 32 - 16, (x - y) % 32 - 16
                h += 0.16 if (abs(u) < 3 and abs(v) < 11) else 0
            if bolt < 8:
                h = 1.0
            tone = scratches[y // 3][x] * 0.12
            if stripe:
                color = (1.0, 0.74, 0.16) if (x + y) // 20 % 2 else (0.16, 0.16, 0.19)
            else:
                color = (0.66, 0.7, 0.78) if h < 0.7 else (0.8, 0.84, 0.92)
            line.append(h)
            row.extend(max(0, min(255, int((c * (0.9 + tone)) * 255))) for c in color)
        heights.append(line)
        colors.append(row)
    return colors, to_normals(heights, 4)


def texture(name):
    color, normals = {"grass": grass, "rock": rock, "bricks": bricks, "crate": crate, "metal": metal}[name]()
    return name, png(len(color), len(color), color), png(len(normals), len(normals), normals)


class Builder:
    def __init__(self):
        self.parts = {}
        self.materials = {}
        self.images = []

    def material(self, name, color, roughness=0.85, metallic=0.0, glow=None, images=None):
        linear = [c ** 2.2 for c in color] + [1]
        m = {"name": name, "pbrMetallicRoughness": {
            "baseColorFactor": linear, "roughnessFactor": roughness, "metallicFactor": metallic}}
        if glow:
            m["emissiveFactor"] = [c ** 2.2 for c in glow]
            m["extensions"] = {"KHR_materials_emissive_strength": {"emissiveStrength": 2.5}}
        if images:
            first = len(self.images)
            self.images += images
            m["pbrMetallicRoughness"]["baseColorTexture"] = {"index": first}
            m["normalTexture"] = {"index": first + 1}
        self.materials[name] = m
        self.parts[name] = []

    def polygon(self, name, points, uvs=None, shade=None):
        a, b, c = points[:3]
        u, v = [q - p for p, q in zip(a, b)], [q - p for p, q in zip(a, c)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        length = math.sqrt(sum(k * k for k in n)) or 1
        n = tuple(k / length for k in n)
        uvs = uvs or [(0, 0)] * len(points)
        shade = shade or [1.0] * len(points)
        for i in range(1, len(points) - 1):
            for k in (0, i, i + 1):
                self.parts[name].append((points[k], n, uvs[k], shade[k]))

    def box(self, name, center, size, turn=0.0, tilt=0.0, shade=1.0):
        def place(x, y, z):
            x, y, z = x * size[0] / 2, y * size[1] / 2, z * size[2] / 2
            x, y = x * math.cos(tilt) - y * math.sin(tilt), x * math.sin(tilt) + y * math.cos(tilt)
            x, z = x * math.cos(turn) + z * math.sin(turn), -x * math.sin(turn) + z * math.cos(turn)
            return center[0] + x, center[1] + y, center[2] + z
        faces = [[(1, -1, 1), (1, -1, -1), (1, 1, -1), (1, 1, 1)], [(-1, -1, -1), (-1, -1, 1), (-1, 1, 1), (-1, 1, -1)],
                 [(-1, 1, 1), (1, 1, 1), (1, 1, -1), (-1, 1, -1)], [(-1, -1, -1), (1, -1, -1), (1, -1, 1), (-1, -1, 1)],
                 [(-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)], [(1, -1, -1), (-1, -1, -1), (-1, 1, -1), (1, 1, -1)]]
        for face in faces:
            self.polygon(name, [place(*p) for p in face], [(0, 1), (1, 1), (1, 0), (0, 0)], [shade] * 4)

    def lathe(self, name, rings, sides, wobble=0.0, seed=0, center=(0, 0, 0), shades=None):
        """Joins rings of (radius, height) around the vertical axis."""
        rng = random.Random(seed)
        bumps = [[1 + rng.uniform(-wobble, wobble) for _ in range(sides)] for _ in rings]
        shades = shades or [1.0] * len(rings)

        def point(r, s):
            radius, height = rings[r]
            angle = 2 * math.pi * s / sides
            radius *= bumps[r][s % sides]
            return center[0] + math.sin(angle) * radius, center[1] + height, center[2] + math.cos(angle) * radius
        for r in range(len(rings) - 1):
            low, high = shades[r], shades[r + 1]
            for s in range(sides):
                a, b, c, d = point(r, s), point(r, s + 1), point(r + 1, s + 1), point(r + 1, s)
                if rings[r][0] > 0:
                    self.polygon(name, [a, b, c], shade=[low, low, high])
                if rings[r + 1][0] > 0:
                    self.polygon(name, [a, c, d], shade=[low, high, high])

    def write(self, path):
        binary = bytearray()
        views, accessors, primitives, materials = [], [], [], []

        def view(data):
            while len(binary) % 4:
                binary.append(0)
            views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data)})
            binary.extend(data)
            return len(views) - 1

        def accessor(data, kind, component, count, **extra):
            accessors.append({"bufferView": view(data), "componentType": component, "count": count, "type": kind, **extra})
            return len(accessors) - 1

        for name, corners in self.parts.items():
            if not corners:
                continue
            known, order, unique = {}, [], []
            for corner in corners:
                key = tuple(tuple(round(v, 5) for v in part) if isinstance(part, tuple) else round(part, 3) for part in corner)
                if key not in known:
                    known[key] = len(unique)
                    unique.append(corner)
                order.append(known[key])
            points = [c[0] for c in unique]
            attributes = {
                "POSITION": accessor(b"".join(struct.pack("<3f", *p) for p in points), "VEC3", 5126, len(unique),
                                     min=[min(p[i] for p in points) for i in range(3)],
                                     max=[max(p[i] for p in points) for i in range(3)]),
                "NORMAL": accessor(b"".join(struct.pack("<3f", *c[1]) for c in unique), "VEC3", 5126, len(unique))}
            if "baseColorTexture" in self.materials[name]["pbrMetallicRoughness"]:
                attributes["TEXCOORD_0"] = accessor(b"".join(struct.pack("<2f", *c[2]) for c in unique), "VEC2", 5126, len(unique))
            if any(c[3] != 1 for c in unique):
                shades = (min(255, int(c[3] * 255)) for c in unique)
                attributes["COLOR_0"] = accessor(b"".join(bytes((s, s, s, 255)) for s in shades), "VEC4", 5121,
                                                 len(unique), normalized=True)
            primitives.append({"attributes": attributes, "material": len(materials),
                               "indices": accessor(struct.pack(f"<{len(order)}H", *order), "SCALAR", 5123, len(order))})
            materials.append(self.materials[name])

        document = {"asset": {"version": "2.0", "generator": "Ember make_assets.py"}, "scene": 0,
                    "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0, "name": path.stem}],
                    "meshes": [{"primitives": primitives}], "materials": materials}
        if any("extensions" in m for m in materials):
            document["extensionsUsed"] = ["KHR_materials_emissive_strength"]
        if self.images:
            document["images"] = [{"bufferView": view(data), "mimeType": "image/png"} for data in self.images]
            document["textures"] = [{"source": i} for i in range(len(self.images))]
        while len(binary) % 4:
            binary.append(0)
        document |= {"bufferViews": views, "accessors": accessors, "buffers": [{"byteLength": len(binary)}]}
        text = json.dumps(document, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        total = 12 + 8 + len(text) + 8 + len(binary)
        path.write_bytes(struct.pack("<4sII", b"glTF", 2, total) + struct.pack("<I4s", len(text), b"JSON") + text
                         + struct.pack("<I4s", len(binary), b"BIN\0") + binary)


def tree():
    b = Builder()
    b.material("bark", (0.45, 0.3, 0.2), 0.95)
    b.material("needles", (0.27, 0.62, 0.34), 0.9)
    b.lathe("bark", [(0.3, 0), (0.17, 0.25), (0.13, 1.4), (0.0, 1.5)], 7, 0.12, 1, shades=[0.6, 0.85, 0.7, 0.7])
    for i in range(5):
        y, r = 0.85 + i * 0.6, 1.25 - i * 0.22
        b.lathe("needles", [(0, y + 0.16), (r, y), (r * 0.55, y + 0.42), (0, y + 1.05)], 11, 0.16, 10 + i,
                shades=[0.45, 0.62, 0.85, 1.0 if i == 4 else 0.9])
    b.write(OUT / "models" / "tree.glb")


def crate_model(images):
    b = Builder()
    b.material("crate", (1, 1, 1), 0.8, images=images)
    b.box("crate", (0, 0, 0), (1, 1, 1))
    b.write(OUT / "models" / "crate.glb")


def lantern():
    b = Builder()
    b.material("iron", (0.22, 0.23, 0.28), 0.5, 0.7)
    b.material("glass", (1, 0.85, 0.5), 0.3, glow=(1, 0.72, 0.32))
    b.lathe("iron", [(0.28, 0), (0.28, 0.1), (0.12, 0.2), (0.07, 0.3), (0.06, 1.75), (0.16, 1.85), (0.24, 1.9), (0.0, 1.92)], 8)
    b.lathe("glass", [(0.15, 1.92), (0.21, 2.1), (0.17, 2.36), (0, 2.37)], 8)
    for s in range(4):
        a = math.pi / 4 + s * math.pi / 2
        b.box("iron", (math.sin(a) * 0.21, 2.13, math.cos(a) * 0.21), (0.035, 0.5, 0.035), a)
    b.lathe("iron", [(0.0, 2.36), (0.32, 2.36), (0.1, 2.58), (0.05, 2.7), (0, 2.72)], 8)
    b.write(OUT / "models" / "lantern.glb")


def rocks():
    b = Builder()
    b.material("stone", (0.62, 0.63, 0.68), 0.95)
    b.material("moss", (0.42, 0.62, 0.3), 1.0)
    for i, (x, z, r) in enumerate([(0, 0, 0.55), (0.62, 0.22, 0.32), (-0.4, 0.45, 0.24)]):
        b.lathe("stone", [(r * 0.95, 0), (r, r * 0.45), (r * 0.72, r * 0.9), (r * 0.3, r * 1.1)], 7, 0.16, 40 + i,
                (x, 0, z), [0.55, 0.8, 0.95, 1])
        b.lathe("moss", [(r * 0.36, r * 1.06), (r * 0.2, r * 1.18), (0, r * 1.2)], 7, 0.1, 50 + i, (x, 0, z))
    b.write(OUT / "models" / "rocks.glb")


def flowers():
    b = Builder()
    b.material("stem", (0.35, 0.65, 0.3), 0.9)
    b.material("petal", (1, 1, 1), 0.7)
    b.material("heart", (1, 0.8, 0.2), 0.7)
    rng = random.Random(3)
    for _ in range(5):
        x, z, h = rng.uniform(-0.45, 0.45), rng.uniform(-0.45, 0.45), rng.uniform(0.25, 0.45)
        b.lathe("stem", [(0.018, 0), (0.014, h)], 4, center=(x, 0, z))
        for p in range(5):
            a = 2 * math.pi * p / 5 + h * 9
            b.box("petal", (x + math.sin(a) * 0.07, h + 0.01, z + math.cos(a) * 0.07), (0.07, 0.02, 0.1), a)
        b.lathe("heart", [(0.04, h), (0.035, h + 0.045), (0, h + 0.05)], 6, center=(x, 0, z))
    b.write(OUT / "models" / "flowers.glb")


def windmill():
    b = Builder()
    b.material("wall", (0.95, 0.9, 0.8), 0.95)
    b.material("roof", (0.8, 0.32, 0.25), 0.85)
    b.material("wood", (0.48, 0.31, 0.19), 0.9)
    b.material("window", (1, 0.85, 0.5), 0.4, glow=(1, 0.7, 0.3))
    b.lathe("wall", [(1.25, 0), (1.22, 0.3), (0.85, 3.1), (0.0, 3.1)], 10, shades=[0.7, 0.9, 1, 1])
    b.lathe("wood", [(1.33, 0), (1.33, 0.2), (1.2, 0.2)], 10)
    b.lathe("roof", [(0, 2.95), (1.15, 3.0), (0.55, 3.75), (0, 4.25)], 10, shades=[0.5, 0.75, 0.95, 1])
    b.box("wood", (0, 0.62, 1.1), (0.62, 1.2, 0.2))
    b.box("wood", (0, 2.75, 1.0), (0.24, 0.24, 0.7))
    for x, y, z, turn in [(0, 1.85, 0.98, 0), (1.02, 1.5, 0, math.pi / 2), (-1.02, 1.5, 0, math.pi / 2)]:
        b.box("wood", (x, y, z), (0.44, 0.5, 0.14), turn)
        b.box("window", (x, y, z), (0.3, 0.36, 0.2), turn)
    b.write(OUT / "models" / "windmill.glb")

    b = Builder()
    b.material("wood", (0.48, 0.31, 0.19), 0.9)
    b.material("sail", (0.97, 0.94, 0.88), 0.95)
    b.lathe("wood", [(0, -0.2), (0.2, -0.2), (0.2, 0.2), (0, 0.2)], 8)
    b.parts["wood"] = [((x, -z, y), (nx, -nz, ny), uv, s) for (x, y, z), (nx, ny, nz), uv, s in b.parts["wood"]]
    for i in range(4):
        angle = i * math.pi / 2
        along, side = (-math.sin(angle), math.cos(angle)), (math.cos(angle), math.sin(angle))
        place = lambda out, off: (along[0] * out + side[0] * off, along[1] * out + side[1] * off, 0.08)
        b.box("wood", place(1.0, 0), (0.09, 2.0, 0.07), tilt=angle)
        b.box("sail", place(1.15, 0.24), (0.42, 1.55, 0.03), tilt=angle)
        for k in range(4):
            b.box("wood", place(0.45 + k * 0.47, 0.22), (0.5, 0.045, 0.06), tilt=angle)
    b.write(OUT / "models" / "blades.glb")


def sign():
    points, faces = [], []

    def prism(outline, back, front, material):
        first = len(points) + 1
        points.extend((x, y, z) for z in (back, front) for x, y in outline)
        n = len(outline)
        faces.append(f"usemtl {material}")
        faces.append("f " + " ".join(str(first + n + i) for i in range(n)))
        faces.append("f " + " ".join(str(first + i) for i in reversed(range(n))))
        for i in range(n):
            j = (i + 1) % n
            faces.append(f"f {first + i} {first + j} {first + n + j} {first + n + i}")

    prism([(-0.07, 0), (0.07, 0), (0.07, 1.5), (-0.07, 1.5)], -0.07, 0.07, "post")
    prism([(-0.7, 0.85), (0.45, 0.85), (0.8, 1.1), (0.45, 1.35), (-0.7, 1.35)], 0.07, 0.17, "board")
    prism([(-0.45, 1.05), (0.15, 1.05), (0.15, 0.95), (0.45, 1.1), (0.15, 1.25), (0.15, 1.15), (-0.45, 1.15)], 0.17, 0.2, "arrow")
    folder = OUT / "models"
    lines = ["mtllib sign.mtl"] + [f"v {x:g} {y:g} {z:g}" for x, y, z in points] + faces
    (folder / "sign.obj").write_text("\n".join(lines) + "\n", newline="\n")
    (folder / "sign.mtl").write_text("newmtl post\nKd 0.17 0.08 0.03\nPr 0.9\n\nnewmtl board\nKd 0.55 0.3 0.12\nPr 0.8\n\n"
                                     "newmtl arrow\nKd 0.95 0.9 0.75\nPr 0.7\n", newline="\n")


def write_wave(name, samples, rate):
    peak = max(abs(s) for s in samples)
    data = struct.pack(f"<{len(samples)}h", *(int(s / peak * 26000) for s in samples))
    with wave.open(str(OUT / "sounds" / name), "wb") as file:
        file.setnchannels(1)
        file.setsampwidth(2)
        file.setframerate(rate)
        file.writeframes(data)


def music():
    """A calm 16-second loop. Notes that ring past the end wrap to the start, so it repeats without a gap."""
    rate, beat = 22050, 0.5
    total = int(rate * beat * 32)
    out = [0.0] * total

    def note(start, midi, seconds, volume, partials, attack):
        frequency = 440 * 2 ** ((midi - 69) / 12)
        first, count = int(start * rate), int(seconds * rate)
        for i in range(count):
            t = i / rate
            level = volume * min(1, t / attack) * (1 - i / count) ** 2
            out[(first + i) % total] += level * sum(a * math.sin(2 * math.pi * frequency * k * t) for k, a in partials)

    chords = [(48, 55, 60, 64), (45, 52, 57, 60), (41, 48, 53, 57), (43, 50, 55, 59)]
    melody = [76, None, 79, 76, 72, None, 74, None, 72, None, 76, 72, 69, None, 72, None,
              69, None, 72, 77, 76, None, 72, None, 74, None, 71, 74, 79, None, 74, None]
    for bar, chord in enumerate(chords):
        at = bar * 8 * beat
        for midi in chord:
            note(at, midi, 5.5, 0.1, [(1, 1), (2, 0.25)], 0.6)
        for step in range(16):
            note(at + step * beat / 2, chord[(0, 2, 3, 2, 1, 2, 3, 2)[step % 8]] + 12, 0.7, 0.09, [(1, 1), (2, 0.35), (3, 0.12)], 0.006)
    for step, midi in enumerate(melody):
        if midi:
            note(step * beat, midi, 1.3, 0.2, [(1, 1), (3, 0.16), (4, 0.06)], 0.01)
    write_wave("music.wav", out, rate)


def chime():
    rate = 44100
    out = [0.0] * int(rate * 0.9)
    for start, midi in ((0, 84), (0.07, 88), (0.14, 91)):
        frequency = 440 * 2 ** ((midi - 69) / 12)
        for i in range(int(start * rate), len(out)):
            t = i / rate - start
            out[i] += min(1, t / 0.003) * sum(a * math.exp(-t * d) * math.sin(2 * math.pi * frequency * k * t)
                                              for k, a, d in ((1, 1, 6), (2.76, 0.4, 11), (5.4, 0.18, 20)))
    fade = int(rate * 0.05)
    for i in range(fade):
        out[-1 - i] *= i / fade
    write_wave("gem.wav", out, rate)


if __name__ == "__main__":
    for folder in ("textures", "models", "sounds"):
        (OUT / folder).mkdir(parents=True, exist_ok=True)
    with ProcessPoolExecutor(max_workers=4) as pool:
        sounds = [pool.submit(music), pool.submit(chime)]
        for name, color, normals in pool.map(texture, ("rock", "grass", "bricks", "crate", "metal")):
            if name == "crate":
                crate_model([color, normals])
                continue
            (OUT / "textures" / f"{name}.png").write_bytes(color)
            (OUT / "textures" / f"{name}_normal.png").write_bytes(normals)
        for job in sounds:
            job.result()
    for model in (tree, lantern, rocks, flowers, windmill, sign):
        model()
    for file in sorted(OUT.rglob("*.*")):
        print(f"{file.stat().st_size // 1024:6} KB  {file.relative_to(OUT)}")
