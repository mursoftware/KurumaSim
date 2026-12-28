"""Generate the linear grayscale light map for the selection garage."""

from array import array
from math import exp
from pathlib import Path
import struct


SIZE = 512
HALF_EXTENT = 8.0
LIGHTS = [(x, z) for x in (-4.4, -2.2, 0.0, 2.2, 4.4) for z in (-1.8, 1.8)]


def light_strength(x, z):
    return sum(
        exp(-0.5 * (((x - light_x) / 0.75) ** 2 + ((z - light_z) / 1.05) ** 2))
        for light_x, light_z in LIGHTS
    )


def generate_floor():
    strengths = array("f")
    for row in range(SIZE):
        z = ((row + 0.5) / SIZE * 2.0 - 1.0) * HALF_EXTENT
        for column in range(SIZE):
            x = ((column + 0.5) / SIZE * 2.0 - 1.0) * HALF_EXTENT
            strengths.append(light_strength(x, z))

    peak = max(strengths)
    pixels = bytearray()
    for index, strength in enumerate(strengths):
        # Small deterministic dithering reduces bands in the soft falloff.
        noise = ((index * 1664525 + 1013904223) & 0xFFFF) / 65535.0 - 0.5
        value = (0.025 + 0.975 * strength / peak) * 255.0 + noise
        pixels.append(max(0, min(255, round(value))))

    # Legacy DDS, one mip level, 8-bit luminance (R8_UNORM).
    header = [124, 0x100F, SIZE, SIZE, SIZE, 0, 0] + [0] * 11
    header += [32, 0x20000, 0, 8, 0xFF, 0, 0, 0]
    header += [0x1000, 0, 0, 0, 0]
    output = Path(__file__).with_name("SelectionGarageFloor.dds")
    output.write_bytes(b"DDS " + struct.pack("<31I", *header) + pixels)


if __name__ == "__main__":
    generate_floor()
