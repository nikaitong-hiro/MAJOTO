"""Build the MAJOTO Yosemite MJT1 native-resolution 3DEP crop and coarse grid."""

from argparse import ArgumentParser
from hashlib import sha256
from pathlib import Path
from struct import Struct
from urllib.request import Request, urlopen
from zlib import crc32
import sys

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_CACHE = ROOT / "out/sol-dem"
URL = ("https://prd-tnm.s3.amazonaws.com/StagedProducts/Elevation/13/TIFF/current/"
       "n38w120/USGS_13_n38w120.tif")
ETAG = '"951230e8ff59a05ae1b3a94eaebe19e7-87"'
CENTER_LAT, CENTER_LON = 37.721, -119.595
TILES_X, TILES_Y, INTERVALS, FEATHER = 24, 20, 128, 96
WIDTH, HEIGHT = TILES_X * INTERVALS + 1, TILES_Y * INTERVALS + 1
CROP_SHA256 = "a1e2d8eb38555965543d7a42bea86c5f56886ad25d1ecf9f9765929f52d81862"
EXTENT = (37.602453703615, -119.737175926480, 9.25925926922017e-05, 9.25925926921964e-05)
HEADER = Struct("<4sIII4dIIII")
CRC = Struct("<I")


def acquire_crop(cache, offline, np):
    cached = cache / "yosemite-n38w120-crop.npz"
    if cached.exists():
        with np.load(cached, allow_pickle=False) as crop:
            return crop["south_up"], tuple(crop["extent"])
    if offline:
        raise FileNotFoundError(cached)
    import rasterio
    from rasterio.windows import Window

    with urlopen(Request(URL, method="HEAD"), timeout=30) as response:
        if response.headers["ETag"] != ETAG:
            raise ValueError("USGS source version changed")
    # Read the native pixels of the needed COG blocks through HTTP byte ranges.
    with rasterio.Env(GDAL_DISABLE_READDIR_ON_OPEN="EMPTY_DIR", GDAL_HTTP_MULTIRANGE="YES"):
        with rasterio.open("/vsicurl/" + URL) as source:
            transform = source.transform
            if (source.crs.to_epsg() != 4269 or source.dtypes != ("float32",) or
                    abs(transform.a - 1/10800) > 1e-11 or abs(transform.e + 1/10800) > 1e-11 or
                    transform.b or transform.d):
                raise ValueError("Unexpected USGS source coordinate system or raster layout")
            row, col = source.index(CENTER_LON, CENTER_LAT)
            x, y = col - WIDTH // 2, row - HEIGHT // 2
            if not (0 <= x <= source.width - WIDTH and 0 <= y <= source.height - HEIGHT):
                raise ValueError("Crop extends outside the USGS source")
            window = Window(x, y, WIDTH, HEIGHT)
            dem = source.read(1, window=window, masked=True)
            if dem.mask.any() or dem.shape != (HEIGHT, WIDTH):
                raise ValueError("The selected USGS window has missing samples")
            west, south = source.xy(y + HEIGHT - 1, x)
            bounds = (south, west, transform.a, -transform.e)
            south_up = dem.data[::-1].astype("<f4", copy=True)
    if sha256(south_up.tobytes()).hexdigest() != CROP_SHA256:
        raise ValueError("USGS native sample hash does not match the pinned crop")
    np.savez(cached, south_up=south_up, extent=bounds)
    return south_up, bounds


def encode(dem, extent, np):
    if dem.shape != (HEIGHT, WIDTH) or not np.isfinite(dem).all():
        raise ValueError("Malformed source crop")
    if not np.allclose(extent, EXTENT, atol=1e-12, rtol=0):
        raise ValueError("Native crop origin or step changed")
    if sha256(dem.astype("<f4", copy=False).tobytes()).hexdigest() != CROP_SHA256:
        raise ValueError("Cached source crop checksum mismatch")
    dm = np.rint(dem.astype(np.float64) * 10)
    if dm.min() < -32768 or dm.max() > 32767:
        raise ValueError(f"Elevation outside signed decimeters: [{dm.min()/10:.1f}, {dm.max()/10:.1f}] m")
    grid = dm.astype("<i2")
    mjt = bytearray(HEADER.pack(b"MJT1", TILES_X, TILES_Y, INTERVALS, *extent, FEATHER, 0, 0, 0))
    for y in range(TILES_Y):
        for x in range(TILES_X):
            row, col = y * INTERVALS, x * INTERVALS
            tile = grid[row:row + INTERVALS + 1, col:col + INTERVALS + 1].tobytes()
            mjt.extend(CRC.pack(crc32(tile)))
            mjt.extend(tile)
    low = grid[::8, ::8].tobytes()
    south, west, dx, dy = extent
    print(f"Crop {WIDTH} × {HEIGHT}: south={south:.12f}, west={west:.12f}; "
          f"north={south+(HEIGHT-1)*dy:.12f}, east={west+(WIDTH-1)*dx:.12f}; "
          f"dx={dx:.15g}, dy={dy:.15g}, elevation={dm.min()/10:.1f}..{dm.max()/10:.1f} m")
    print(f"Native float32 crop SHA-256: {sha256(dem.tobytes()).hexdigest()}")
    return mjt, low


def main():
    cli = ArgumentParser(description=__doc__)
    cli.add_argument("--cache", type=Path, default=DEFAULT_CACHE)
    cli.add_argument("--output", type=Path, default=ROOT / "Content/Terrain")
    cli.add_argument("--offline", action="store_true", help="Use the already downloaded native crop")
    args = cli.parse_args()
    sys.path.insert(0, str((args.cache / "pylib").resolve()))
    import numpy as np

    args.cache.mkdir(parents=True, exist_ok=True)
    args.output.mkdir(parents=True, exist_ok=True)
    dem, extent = acquire_crop(args.cache, args.offline, np)
    mjt, low = encode(dem, extent, np)
    for name, data in (("Yosemite.mjt", mjt), ("Yosemite.low", low)):
        temp = args.output / (name + ".tmp")
        temp.write_bytes(data)
        temp.replace(args.output / name)
        print(f"{name}: {len(data):,} bytes; SHA-256 {sha256(data).hexdigest()}")


if __name__ == "__main__":
    main()
