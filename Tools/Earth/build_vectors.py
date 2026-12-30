"""Build MAJOTO's Natural Earth city and road layers with Python 3.10+."""

from argparse import ArgumentParser
from collections import Counter
from decimal import Decimal
from hashlib import sha256
from itertools import pairwise
from pathlib import Path
from struct import iter_unpack, pack, pack_into, unpack_from
from urllib.request import urlopen
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[2]
BASE_URL = "https://naturalearth.s3.amazonaws.com/10m_cultural/"
PLACES = ("ne_10m_populated_places_simple", "5.1.2",
          "2963ee08f7743f13f37d5243acd77a2f7a510e26a36c7e04b920f1b381f2b251")
NAMES = ("ne_10m_populated_places", "5.1.2",
         "cd149186f03d2603e0410da399b980a4357d0ac32d3a2305a49ed3dffcc41d7b")
ROADS = ("ne_10m_roads", "5.0.0",
         "880b235383a1e1ccf33f4ea6f82b6755a2ffbce07e3974e412b43e88fe954ae9")


def dataset(cache, source, suffixes, offline):
    stem, version, digest = source
    path = cache / (stem + ".zip")
    if not path.exists():
        if offline:
            raise FileNotFoundError(path)
        with urlopen(BASE_URL + path.name, timeout=90) as response:
            payload = response.read()
        if sha256(payload).hexdigest() != digest:
            raise ValueError(f"Mismatched download: {path.name}")
        path.write_bytes(payload)
    if sha256(path.read_bytes()).hexdigest() != digest:
        raise ValueError(f"Mismatched archive: {path}")
    with ZipFile(path) as archive:
        if archive.read(stem + ".VERSION.txt").decode("ascii").strip() != version:
            raise ValueError(f"Wrong version: {path}")
        return tuple(archive.read(stem + suffix) for suffix in suffixes)


def dbf_records(data, names):
    count, header_size, row_size = unpack_from("<IHH", data, 4)
    columns = {}
    offset = 1
    for descriptor in range(32, header_size - 1, 32):
        label = data[descriptor:descriptor + 11].partition(b"\0")[0].decode("ascii").lower()
        size = data[descriptor + 16]
        columns[label] = slice(offset, offset + size)
        offset += size
    if (offset != row_size or data[header_size - 1] != 13 or
            len(data) < header_size + count * row_size):
        raise ValueError("Invalid DBF layout")
    selected = [(name, columns[name]) for name in names]
    for i in range(count):
        start = header_size + i * row_size
        row = data[start:start + row_size]
        if row[0] == 42:
            yield None
        elif row[0] == 32:
            yield {name: row[span].decode("utf-8").strip() for name, span in selected}
        else:
            raise ValueError("Invalid DBF row flag")


def shapefile_records(data, kind):
    code, = unpack_from(">I", data)
    words, = unpack_from(">I", data, 24)
    version, shape_type = unpack_from("<II", data, 28)
    if (code, words * 2, version, shape_type) != (9994, len(data), 1000, kind):
        raise ValueError("Invalid shapefile header")
    remaining = memoryview(data)
    cursor = 100
    while cursor < len(data):
        _, size = unpack_from(">II", data, cursor)
        start = cursor + 8
        cursor = start + size * 2
        if cursor > len(data):
            raise ValueError("Truncated shapefile record")
        record = remaining[start:cursor]
        actual, = unpack_from("<I", record)
        if actual == 0:
            yield None
        elif actual == kind:
            yield record
        else:
            raise ValueError("Unexpected shapefile record type")


def coordinate(lon, lat):
    if not (-180 <= lon <= 180 and -90 <= lat <= 90):
        raise ValueError(f"Invalid WGS84 coordinate: {lon}, {lat}")
    return lon, lat


def text_field(value):
    return " ".join(value.split())


def city_table(simple_shp, simple_dbf, full_dbf):
    labels = {}
    for row in dbf_records(full_dbf, ("ne_id", "name_en", "name_zh")):
        if row is not None:
            key = row["ne_id"]
            if key in labels:
                raise ValueError(f"Duplicate place ID in full data: {key}")
            labels[key] = row
    cities = []
    fields = ("ne_id", "name", "nameascii", "pop_max", "adm0_a3")
    countries = set()
    localized = 0
    source = zip(shapefile_records(simple_shp, 1), dbf_records(simple_dbf, fields), strict=True)
    for point, row in source:
        if point is None or row is None:
            raise ValueError("Missing place geometry or attributes")
        lon, lat = coordinate(*unpack_from("<dd", point, 4))
        localized_row = labels.pop(row["ne_id"])
        english = text_field(localized_row["name_en"] or row["nameascii"] or row["name"])
        chinese = text_field(localized_row["name_zh"]) or english
        if not english:
            raise ValueError(f"Missing name: {row['ne_id']}")
        population = max(0, int(Decimal(row["pop_max"] or "0")))
        countries.add(row["adm0_a3"])
        localized += bool(text_field(localized_row["name_zh"]))
        places = f"{lon:.7f}\t{lat:.7f}\t{population}\t{english}\t{chinese}\n"
        cities.append((population, english.casefold(), row["ne_id"], places))
    if labels:
        raise ValueError("Incomplete Natural Earth place ID match")
    cities.sort(key=lambda row: (-row[0], row[1], row[2]))
    output = "".join(row[-1] for row in cities).encode("utf-8")
    print(f"Cities: {len(cities):,}; Chinese source names: {localized:,}; Natural Earth ADM0 codes: {len(countries):,}")
    return output


def road_parts(record):
    parts, points = unpack_from("<II", record, 36)
    offset = 44 + parts * 4
    if not parts or len(record) != offset + points * 16:
        raise ValueError("Invalid polyline record size")
    starts = [n for n, in iter_unpack("<I", record[44:offset])]
    if starts[0] != 0:
        raise ValueError("Invalid first polyline part")
    for start, end in pairwise(starts + [points]):
        if not start < end <= points:
            raise ValueError("Invalid polyline part range")
        yield (coordinate(*xy) for xy in iter_unpack("<dd", record[offset + start * 16:offset + end * 16]))


def antimeridian_parts(points):
    """Split a line at ±180°, preserving a matching endpoint at each edge."""
    points = iter(points)
    last = next(points)
    out = [last]
    for current in points:
        if current == last:
            continue
        delta = current[0] - last[0]
        if abs(delta) > 180:
            edge = 180.0 if delta < 0 else -180.0
            unwrapped = current[0] + 2 * edge
            width = unwrapped - last[0]
            ratio = (edge - last[0]) / width if width else 0
            latitude = last[1] + ratio * (current[1] - last[1])
            if out[-1] != (edge, latitude):
                out.append((edge, latitude))
            if len(out) >= 2:
                yield out
            out = [(-edge, latitude)]
        if out[-1] != current:
            out.append(current)
        last = current
    if len(out) >= 2:
        yield out


def road_table(shp, dbf):
    output = bytearray(b"MJR1\0\0\0\0")
    regions = Counter()
    line_count = vertex_count = breaks = 0
    source = zip(shapefile_records(shp, 3), dbf_records(dbf, ("featurecla", "type", "continent")), strict=True)
    for record, row in source:
        if record is None or row is None:
            raise ValueError("Missing road geometry or attributes")
        if row["featurecla"] != "Road" or "ferry" in row["type"].lower() or row["type"] == "Track":
            continue
        regions[row["continent"]] += 1
        for part in road_parts(record):
            fragments = list(antimeridian_parts(part))
            breaks += max(0, len(fragments) - 1)
            for fragment in fragments:
                # Remove vertices that become identical after conversion to the format's float32.
                encoded = [pack("<ff", *xy) for xy in fragment]
                unique = [encoded[0]] + [right for left, right in pairwise(encoded) if right != left]
                if len(unique) < 2:
                    continue
                output.extend(pack("<I", len(unique)))
                output.extend(b"".join(unique))
                line_count += 1
                vertex_count += len(unique)
    pack_into("<I", output, 4, line_count)
    print(f"Roads: {sum(regions.values()):,} features; {line_count:,} polylines; {vertex_count:,} vertices; "
          f"{breaks:,} antimeridian splits; {len(output):,} bytes")
    print("Source regions:", dict(sorted(regions.items())))
    return output


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("--cache", type=Path, default=ROOT / "out/sol-earth")
    cli.add_argument("--output", type=Path, default=ROOT / "Content/Earth")
    cli.add_argument("--offline", action="store_true", help="Require verified ZIP files already in the cache")
    args = cli.parse_args()
    args.cache.mkdir(parents=True, exist_ok=True)
    args.output.mkdir(parents=True, exist_ok=True)
    simple_shp, simple_dbf = dataset(args.cache, PLACES, (".shp", ".dbf"), args.offline)
    (full_dbf,) = dataset(args.cache, NAMES, (".dbf",), args.offline)
    roads_shp, roads_dbf = dataset(args.cache, ROADS, (".shp", ".dbf"), args.offline)
    cities = city_table(simple_shp, simple_dbf, full_dbf)
    roads = road_table(roads_shp, roads_dbf)
    for name, data in (("Cities.tsv", cities), ("Roads.bin", roads)):
        temporary = args.output / (name + ".tmp")
        temporary.write_bytes(data)
        temporary.replace(args.output / name)
        print(f"{name}: {sha256(data).hexdigest()}")


if __name__ == "__main__":
    main()
