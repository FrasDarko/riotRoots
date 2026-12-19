#!/usr/bin/env python3
"""Generate the seamless linear tone and height PNGs for Foundry's cast ceramic.

Run python3 tools/generateCeramicTile.py from the checkout. Add --preview /tmp/ceramic
to also write map, crop and lighting studies outside it. The tile contract lives in
assets/materials/ceramic/README.md. Only the Python standard library is needed.
"""

import argparse
import math
import random
import statistics
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FOLDER = ROOT / "assets/materials/ceramic"
SEED = 7301  # Reproducible stream for gradients, pore placement and dither.
N = 512  # Texels on either side.
SIZE = 1.28  # Metres per repeat.
STEP = SIZE / N  # Metres per texel.
ZERO = 128  # Neutral code for both maps.
SPAN = 127  # Codes from neutral to either limit.
UNIT = 0.0015 / SPAN  # Metres of relief per height code.
TONE_SHARE = 0.05  # Fractional change in linear pigment at either tone limit.
SLOPE_RANGE = 0.5  # Metres per metre at full deflection in CeramicTile.
DITHER = 0.5  # Half-width of the uniform dither in codes.

WARP_CELLS = (9, 10)  # Cells per repeat for the two components of the displacement.
WARP = 0.020  # Smooth upper bound on the grain displacement in metres.
WARP_KNEE = 0.25  # Noise magnitude at which displacement reaches 1/sqrt(2) of its bound.
MINERAL = ((8, 0.000795), (14, 0.00052))  # Cells per repeat and metres per unit of noise.
GRAIN = ((24, 0.000325, 10), (43, 0.000315, 58), (71, 0.00027, 145))  # Cells, metres and tone codes.
SATURATION = 0.427  # Maximum absolute grain signal in noise units, before scaling by band.
GAIN = 4.0  # Inverse noise units for the roll-off of grain peaks.
MINERAL_TONE = 3800  # Tone codes per metre of low-frequency relief.

GROUPS = 50  # Pore clusters per repeat.
COUNT = (3, 10)  # Pores per cluster, inclusive.
SPREAD = 0.045  # Outer radius of a loose cluster in metres.
GAP = 0.086  # Minimum distance between cluster centres in metres.
SEPARATION = 0.018  # Minimum pore centre spacing in metres, including room for the rim samples.
RADIUS = (0.0025, 0.007)  # Bounds on both semi-axes in metres.
ASPECT = 0.81  # Smallest minor/major axis ratio.
DEPTH = (0.00036, 0.00080)  # Metres removed at the centre, varying with the radius.
DIRT = (50, 80)  # Tone codes lost at the centre from settled dirt.
RING = 1.5  # Sample the original surface out to this multiple of the pore radius.
DROP_LIMITS = (40, 90)  # Allowed centre-to-rim tone difference in codes.
DEPTH_LIMITS = (0.0003, 0.0009)  # Allowed centre-to-rim depth in metres.
TONE_MARGIN = 2  # Codes reserved for dithering of the centre and the rim.
DEPTH_MARGIN = 0.00003  # Metres reserved for quantisation at the centre and rim.
ATTEMPTS = 500  # Trial locations per centre before reporting an impossible packing.

REPEATS = 3  # Tiles per axis of a repeat preview.
CROP = 0.4  # Side of the central detail in metres.
ZOOM = 4  # Screen pixels per texel in the detail.
RESOLUTION = 100  # Screen pixels per metre in the lighting studies.
LIGHTS = (("upper-left", -1, -1), ("right", 1, 0))  # Light directions in image coordinates.
RAKE = 2.5  # Horizontal/vertical light ratio for inspecting shallow relief.


def gradient_noise(rng, cells):
    """Make a periodic gradient field. Independent phases keep octave zeroes from lining up."""
    phase_x, phase_y = rng.random(), rng.random()
    angles = (rng.random() * math.tau for _ in range(cells * cells))
    vectors = [(math.cos(a), math.sin(a)) for a in angles]
    scale = cells / SIZE

    def sample(x, y):
        x, y = x * scale + phase_x, y * scale + phase_y
        i, j = math.floor(x), math.floor(y)
        u, v = x - i, y - j
        # The quintic's first two derivatives vanish at both ends of a cell.
        a = u**3 * (u * (6 * u - 15) + 10)
        b = v**3 * (v * (6 * v - 15) + 10)
        left, right = i % cells, (i + 1) % cells
        top, bottom = (j % cells) * cells, ((j + 1) % cells) * cells
        ax, ay = vectors[top + left]
        bx, by = vectors[top + right]
        cx, cy = vectors[bottom + left]
        dx, dy = vectors[bottom + right]
        first = (1 - a) * (ax * u + ay * v) + a * (bx * (u - 1) + by * v)
        last = (1 - a) * (cx * u + cy * (v - 1)) + a * (dx * (u - 1) + dy * (v - 1))
        return (1 - b) * first + b * last

    return sample


def base_surface(rng):
    warp_x, warp_y = (gradient_noise(rng, n) for n in WARP_CELLS)
    mineral = [(gradient_noise(rng, n), m) for n, m in MINERAL]
    grain = [(gradient_noise(rng, n), m, t) for n, m, t in GRAIN]
    tone, height = [], []
    bands = ([], [], [])
    for row in range(N):
        y = (row + 0.5) * STEP
        for col in range(N):
            x = (col + 0.5) * STEP
            u, v = warp_x(x, y), warp_y(x, y)
            factor = WARP / math.sqrt(u * u + v * v + WARP_KNEE**2)
            px, py = x + factor * u, y + factor * v
            low = sum(field(x, y) * m for field, m in mineral)
            colour = low * MINERAL_TONE
            relief = []
            for field, m, t in grain:
                noise = field(px, py)
                colour += noise * t
                # Soften the highest peaks while keeping a readable slope through the middle.
                relief.append(m * SATURATION * math.tanh(GAIN * noise))
            coarse, fine = relief[0] + relief[1], relief[2]
            tone.append(colour)
            height.append(low + coarse + fine)
            bands[0].append(abs(low))
            bands[1].append(abs(coarse))
            bands[2].append(abs(fine))
    amplitudes = [sorted(b)[int(0.95 * (len(b) - 1))] * 1000 for b in bands]
    print("Mineral, coarse and fine grain, p95 absolute height (mm):", *(f"{a:.3f}" for a in amplitudes))
    return tone, height


def separated(x, y, centres, gap):
    """Take the shortest distances on the torus, including across corners."""
    for px, py in centres:
        dx, dy = abs(x - px), abs(y - py)
        if min(dx, SIZE - dx)**2 + min(dy, SIZE - dy)**2 < gap * gap:
            return False
    return True


def footprint(col, row, a, b, angle):
    """Walk the ellipse locally, wrapping only the destination indices."""
    c, s = math.cos(angle), math.sin(angle)
    extent = math.ceil(a * RING / STEP)
    inside, rim = [], []
    for j in range(-extent, extent + 1):
        for i in range(-extent, extent + 1):
            u = (i * c + j * s) * STEP / a
            v = (j * c - i * s) * STEP / b
            r2 = u * u + v * v
            k = ((row + j) % N) * N + (col + i) % N
            if r2 < 1:
                inside.append((k, (1 - r2)**2))
            elif r2 <= RING * RING:
                rim.append(k)
    return inside, rim


def contrast(values, centre, rim):
    return statistics.fmean(values[i] for i in rim) - values[centre]


def cluster_locations(rng):
    clusters = []
    for _ in range(GROUPS):
        for _ in range(ATTEMPTS):
            x, y = rng.random() * SIZE, rng.random() * SIZE
            if separated(x, y, clusters, GAP):
                clusters.append((x, y))
                yield x, y
                break
        else:
            raise ValueError("No free cluster location")


def add_pores(rng, tone, height):
    centres, samples = [], []
    mask = bytearray(N * N)
    for x, y in cluster_locations(rng):
        for _ in range(rng.randint(*COUNT)):
            a = rng.uniform(*RADIUS)
            b = max(RADIUS[0], a * rng.uniform(ASPECT, 1))
            # Narrow pores are shallow so even their steepest walls remain gentle.
            depth = DEPTH[0] + (DEPTH[1] - DEPTH[0]) * (b - RADIUS[0]) / (RADIUS[1] - RADIUS[0])
            dirt = rng.uniform(*DIRT)
            angle = rng.random() * math.pi
            for _ in range(ATTEMPTS):
                dist, theta = SPREAD * math.sqrt(rng.random()), rng.random() * math.tau
                # Put the bottom on a texel so the smallest pores survive sampling at 2.5 mm.
                col = math.floor((x + dist * math.cos(theta)) / STEP) % N
                row = math.floor((y + dist * math.sin(theta)) / STEP) % N
                px, py = (col + 0.5) * STEP, (row + 0.5) * STEP
                if not separated(px, py, centres, SEPARATION):
                    continue
                centre = row * N + col
                inside, rim = footprint(col, row, a, b, angle)
                # Avoid burying pores in dark grain or cutting through an existing crest.
                drop = dirt + contrast(tone, centre, rim)
                relief = depth + contrast(height, centre, rim)
                fits_tone = DROP_LIMITS[0] + TONE_MARGIN <= drop <= DROP_LIMITS[1] - TONE_MARGIN
                fits_depth = DEPTH_LIMITS[0] + DEPTH_MARGIN <= relief <= DEPTH_LIMITS[1] - DEPTH_MARGIN
                if fits_tone and fits_depth and tone[centre] - dirt > -SPAN:
                    break
            else:
                raise ValueError("No free pore location")
            centres.append((px, py))
            samples.append((centre, rim, a, b))
            for k, profile in inside:
                mask[k] = 1
                tone[k] -= dirt * profile
                height[k] -= depth * profile
    return mask, samples


def encode(name, values, rng, unit):
    mean = statistics.fmean(values)
    data = bytearray()
    clipped = 0
    for value in values:
        code = round(ZERO + (value - mean) / unit + rng.uniform(-DITHER, DITHER))
        if not 1 <= code <= 255:
            clipped += 1
        data.append(max(1, min(255, code)))
    deviation = statistics.pstdev(data)
    print(f"{name}: mean {statistics.fmean(data):.4f}, deviation {deviation:.3f}, "
          f"codes {min(data)}..{max(data)}, clipped {clipped}/{len(data)} ({clipped / len(data):.5%})")
    if clipped >= len(data) * 0.001 or (name == "tone" and not 30 <= deviation <= 45):
        raise ValueError(f"{name} exceeds the code budget")
    return data


def check_pores(tone, height, mask, samples):
    coverage = sum(mask) / len(mask)
    area = sum(math.pi * a * b for _, _, a, b in samples) / SIZE**2
    minor = min(b for _, _, _, b in samples)
    major = max(a for _, _, a, _ in samples)
    drops = [contrast(tone, i, rim) for i, rim, _, _ in samples]
    depths = [contrast(height, i, rim) * UNIT for i, rim, _, _ in samples]
    print(f"{len(samples)} pores in {GROUPS} groups, {2000 * minor:.2f}..{2000 * major:.2f} mm across, "
          f"area {area:.3%}, sampled {coverage:.3%}, no scratches")
    print(f"Centre below rim: {min(drops):.2f}..{max(drops):.2f} tone codes, "
          f"{1000 * min(depths):.3f}..{1000 * max(depths):.3f} mm deep")
    if not (0.01 <= area <= 0.02 and 0.01 <= coverage <= 0.02
            and DROP_LIMITS[0] <= min(drops) <= max(drops) <= DROP_LIMITS[1]
            and DEPTH_LIMITS[0] <= min(depths) <= max(depths) <= DEPTH_LIMITS[1]):
        raise ValueError("Pore coverage, contrast or depth outside the contract")
    clean = [i for i, pore in enumerate(mask) if not pore]
    correlation = statistics.correlation([tone[i] for i in clean], [height[i] for i in clean])
    print(f"Tone/height correlation outside pores: {correlation:.3f}")


def slopes(height):
    """Match repeatingSlopes, including the final round trip through two 8-bit channels."""
    scale = UNIT / (2 * STEP) * SPAN / SLOPE_RANGE
    codes = [math.floor(ZERO + max(-SPAN, min(SPAN, d * scale)) + 0.5) for d in range(-255, 256)]
    decoded = [(code - ZERO) / SPAN * SLOPE_RANGE for code in codes]
    result = []
    for y in range(N):
        for x in range(N):
            dx = height[y * N + (x + 1) % N] - height[y * N + (x - 1) % N]
            dy = height[((y + 1) % N) * N + x] - height[((y - 1) % N) * N + x]
            result.append((decoded[dx + 255], decoded[dy + 255]))
    angles = sorted(math.degrees(math.atan(math.hypot(u, v))) for u, v in result)
    median, p95, p999 = (angles[int(q * (len(angles) - 1))] for q in (0.5, 0.95, 0.999))
    print(f"Lean in degrees: median {median:.3f}, p95 {p95:.3f}, p99.9 {p999:.3f}, max {angles[-1]:.3f}")
    if not 1 <= median <= 3.5 or p95 > 8 or p999 > 18:
        raise ValueError("Surface lean outside the contract")
    return result


def grey_png(data, n):
    """Encode linear samples without transfer metadata or a palette."""
    def chunk(tag, payload):
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", zlib.crc32(tag + payload))

    header = struct.pack(">IIBBBBB", n, n, 8, 0, 0, 0, 0)
    rows = b"".join(b"\0" + data[i:i + n] for i in range(0, n * n, n))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows))
            + chunk(b"IEND", b""))


def repeat(data, n):
    tile = b"".join(data[i:i + n] * REPEATS for i in range(0, n * n, n))
    return grey_png(tile * REPEATS, n * REPEATS)


def detail(data):
    size = round(CROP / STEP)
    start = (N - size) // 2
    crop = bytearray()
    for y in range(start, start + size):
        row = data[y * N + start:y * N + start + size]
        crop.extend(bytes(value for value in row for _ in range(ZOOM)) * ZOOM)
    return grey_png(crop, size * ZOOM)


def lighting(folder, gradients):
    # Average slopes over a screen pixel before normalisation, like the engine's mip levels.
    n = round(SIZE * RESOLUTION)
    block = N // n
    filtered = []
    for y in range(0, N, block):
        for x in range(0, N, block):
            u = v = 0.0
            for j in range(y, y + block):
                for du, dv in gradients[j * N + x:j * N + x + block]:
                    u += du
                    v += dv
            filtered.append((u / block**2, v / block**2))
    for label, x, y in LIGHTS:
        light = RAKE / math.hypot(x, y)
        # A flat Lambertian surface stays mid-grey for either light. No pigment or dirt here.
        values = bytearray()
        for u, v in filtered:
            diffuse = (1 - light * (x * u + y * v)) / math.sqrt(1 + u * u + v * v)
            values.append(max(0, min(255, round(ZERO * diffuse))))
        (folder / f"relief-{label}.png").write_bytes(repeat(values, n))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preview", type=Path, help="directory outside the checkout for the eight previews")
    folder = parser.parse_args().preview
    if folder:
        folder = folder.resolve()
        if folder.is_relative_to(ROOT):
            parser.error("Choose a preview directory outside the checkout")
        folder.mkdir(parents=True, exist_ok=True)

    rng = random.Random(SEED)
    tone, height = base_surface(rng)
    mask, samples = add_pores(rng, tone, height)
    tone = encode("tone", tone, rng, 1)
    height = encode("height", height, rng, UNIT)
    print(f"Linear pigment multiplier: {1 + TONE_SHARE * (min(tone) - ZERO) / SPAN:.4f}.."
          f"{1 + TONE_SHARE * (max(tone) - ZERO) / SPAN:.4f}")
    print(f"Relief: {(min(height) - ZERO) * UNIT * 1000:.3f}..{(max(height) - ZERO) * UNIT * 1000:.3f} mm")
    check_pores(tone, height, mask, samples)
    gradients = slopes(height)

    for name, data in (("tone", tone), ("height", height)):
        png = grey_png(data, N)
        (FOLDER / f"{name}.png").write_bytes(png)
        print(f"{name}.png: {N} x {N}, 8-bit greyscale (type 0), {len(png)} bytes")
        if folder:
            (folder / f"{name}.png").write_bytes(png)
            (folder / f"{name}-3x3.png").write_bytes(repeat(data, N))
            (folder / f"{name}-detail.png").write_bytes(detail(data))
    if folder:
        lighting(folder, gradients)
        print(f"Previews in {folder}")


if __name__ == "__main__":
    main()
