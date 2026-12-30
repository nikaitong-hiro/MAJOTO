"""Validate the pinned MAJOTO vector release independently of its builder."""

from argparse import ArgumentParser
from hashlib import sha256
from itertools import pairwise
from pathlib import Path
from struct import iter_unpack, unpack_from

ROOT = Path(__file__).resolve().parents[2]
CITY_HASH = "9c7cd6bab11ca8e55bd41e79d40a8e84fcebf4be759e0eb1503c21c8ca0d039e"
ROAD_HASH = "c0bbd8c4fe53be62199040371794ff0d00f8b1fab8fe66a647640e72687023b2"
SPOT_CHECKS = {
    ("Tokyo", "东京"), ("New York City", "纽约"), ("Beijing", "北京"),
    ("Cape Town", "开普敦"), ("Buenos Aires", "布宜诺斯艾利斯"), ("Sydney", "悉尼"),
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def valid_coordinate(lon, lat):
    return -180 <= lon <= 180 and -90 <= lat <= 90


def check_cities(data):
    require(not data.startswith(b"\xef\xbb\xbf"), "Unexpected UTF-8 BOM")
    require(b"\r" not in data and data.endswith(b"\n"), "Expected LF-separated TSV rows")
    prior = float("inf")
    names = set()
    lines = data.decode("utf-8").splitlines()
    for number, line in enumerate(lines, 1):
        lon, lat, population, english, chinese = line.split("\t")
        require(valid_coordinate(float(lon), float(lat)), f"Bad coordinate at city row {number}")
        require(population.isascii() and population.isdecimal(), f"Invalid population at row {number}")
        population = int(population)
        require(population <= prior and english and chinese, f"Bad sort order or name at row {number}")
        names.add((english, chinese))
        prior = population
    require(len(lines) == 7342, "Wrong city count")
    require(SPOT_CHECKS <= names, f"Missing city name pairs: {SPOT_CHECKS - names}")
    require(sha256(data).hexdigest() == CITY_HASH, "City checksum mismatch")
    print(f"Cities.tsv PASS: {len(lines):,} UTF-8 rows, exact SHA-256 {CITY_HASH}")


def check_roads(data):
    require(data[:4] == b"MJR1", "Missing MJR1 road magic")
    count, = unpack_from("<I", data, 4)
    require(count == 56290, "Wrong polyline count")
    position = 8
    vertices = 0
    largest_jump = 0.
    longitudes, latitudes = [], []
    for number in range(count):
        points, = unpack_from("<I", data, position)
        position += 4
        end = position + points * 8
        require(points >= 2 and end <= len(data), f"Invalid road part size at index {number}")
        line = list(iter_unpack("<ff", memoryview(data)[position:end]))
        require(all(valid_coordinate(*point) for point in line), f"Invalid road coordinate at index {number}")
        for left, right in pairwise(line):
            jump = abs(left[0] - right[0])
            require(jump <= 180 and left != right, f"Invalid road edge at index {number}")
            largest_jump = max(largest_jump, jump)
        left, low = map(min, zip(*line))
        right, high = map(max, zip(*line))
        longitudes.extend((left, right))
        latitudes.extend((low, high))
        vertices += points
        position = end
    require(position == len(data) == 5849272 and vertices == 703013, "Wrong road size or vertex count")
    require(sha256(data).hexdigest() == ROAD_HASH, "Road checksum mismatch")
    print(f"Roads.bin PASS: {count:,} lines, {vertices:,} vertices, {position:,} bytes, SHA-256 {ROAD_HASH}")
    print(f"Extent: {min(longitudes):.3f} .. {max(longitudes):.3f} lon, "
          f"{min(latitudes):.3f} .. {max(latitudes):.3f} lat; largest longitude edge: {largest_jump:.3f}°")


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("--input", type=Path, default=ROOT / "Content/Earth")
    args = cli.parse_args()
    check_cities((args.input / "Cities.tsv").read_bytes())
    check_roads((args.input / "Roads.bin").read_bytes())


if __name__ == "__main__":
    main()
