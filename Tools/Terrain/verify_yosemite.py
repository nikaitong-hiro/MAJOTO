"""Independently verify MAJOTO Yosemite MJT1 and coarse elevation bytes."""

from argparse import ArgumentParser
from hashlib import sha256
from math import isclose, isfinite
from pathlib import Path
from struct import unpack_from
from zlib import crc32

ROOT = Path(__file__).resolve().parents[2]
MJTHASH = "cf1c456d3a4a41f9e0f510254f9bac0f0fb2cac4fe454519e89363fc4430a5f3"
LOWHASH = "cb076c25c74b5355cae3723d712c418509d4d4e8930554e0183eea9f9bec3d63"


def check(passed, reason):
    if not passed:
        raise ValueError(reason)


def verify(folder):
    fine = (folder / "Yosemite.mjt").read_bytes()
    low = (folder / "Yosemite.low").read_bytes()
    magic = fine[:4]
    nx, ny, n = unpack_from("<3I", fine, 4)
    south, west, dx, dy = unpack_from("<4d", fine, 16)
    feather, r1, r2, r3 = unpack_from("<4I", fine, 48)
    check((magic, nx, ny, n, feather, r1, r2, r3) == (b"MJT1", 24, 20, 128, 96, 0, 0, 0), "Bad header")
    north, east = south + ny*n*dy, west + nx*n*dx
    check(all(isfinite(v) for v in (south, west, north, east)) and south < 37.745 < north
          and west < -119.595 < east and isclose(dx, 1/10800, rel_tol=2e-9) and isclose(dy, 1/10800, rel_tol=2e-9), "Bad bounds or resolution")
    samples, row_bytes = n + 1, 2*(n + 1)
    tile_bytes = samples*row_bytes
    check(len(fine) == 64 + nx*ny*(4 + tile_bytes), "Bad MJT file size")
    stride = n//8
    low_w, low_h = nx*stride + 1, ny*stride + 1
    check(len(low) == low_w*low_h*2, "Bad low file size")
    min_value, max_value = 32767, -32768
    fine_view = memoryview(fine)
    low_view = memoryview(low)
    prior_north = [None]*nx
    for ty in range(ny):
        prior_east = None
        for tx in range(nx):
            start = 64 + (tx + ty*nx)*(4 + tile_bytes)
            expected_crc, = unpack_from("<I", fine, start)
            payload = fine_view[start+4:start+4+tile_bytes]
            check(crc32(payload) == expected_crc, f"CRC mismatch at {tx},{ty}")
            values = unpack_from(f"<{samples*samples}h", payload)
            min_value, max_value = min(min_value, min(values)), max(max_value, max(values))
            west_edge = tuple(values[y*samples] for y in range(samples))
            south_edge = payload[:row_bytes].tobytes()
            check(prior_east is None or west_edge == prior_east, f"East/west seam mismatch at {tx},{ty}")
            check(prior_north[tx] is None or south_edge == prior_north[tx], f"North/south seam mismatch at {tx},{ty}")
            prior_east = tuple(values[y*samples+n] for y in range(samples))
            prior_north[tx] = payload[-row_bytes:].tobytes()
            for y in range(stride+1):
                for x in range(stride+1):
                    fine_index = (y*8*samples + x*8)*2
                    low_index = ((ty*stride+y)*low_w + tx*stride + x)*2
                    check(payload[fine_index:fine_index+2] == low_view[low_index:low_index+2],
                          f"Coarse sample differs at tile {tx},{ty}, sample {x},{y}")
    check(min_value > 0 and max_value < 32767, "Unexpected missing, saturated, or below-sea sample")
    for name, raw, expected in (("Yosemite.mjt", fine, MJTHASH), ("Yosemite.low", low, LOWHASH)):
        digest = sha256(raw).hexdigest()
        check(digest == expected, f"{name} SHA-256 mismatch")
        print(f"{name}: {len(raw):,} bytes; SHA-256 {digest}")
    print(f"PASS {nx*ny} CRCs, all shared edges, all {low_w}x{low_h} low samples; {min_value/10:.1f}..{max_value/10:.1f} m")


if __name__ == "__main__":
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("--input", type=Path, default=ROOT / "Content/Terrain")
    verify(cli.parse_args().input)
