"""Build the geographic grid and a bit per surveyed grid point, no GIS packages needed."""
from pathlib import Path
from hashlib import sha256
from math import ceil
import struct
from urllib.request import urlopen
from zipfile import ZipFile

root = Path(__file__).resolve().parents[1]
cache = root / "out" / "relief"
target = root / "Content" / "Planet"
cache.mkdir(parents=True, exist_ok=True)
target.mkdir(parents=True, exist_ok=True)

def data(name, url, expect):
    p = cache / name
    if not p.exists():
        with urlopen(url,timeout=120) as src:
            content = src.read()
        if sha256(content).hexdigest() != expect.lower():
            raise ValueError("Review upstream change: " + url)
        p.write_bytes(content)
    if sha256(p.read_bytes()).hexdigest() != expect.lower():
        raise ValueError("Unexpected source: " + str(p))
    return p

relief = data("earth.bil","https://www.ngdc.noaa.gov/mgg/global/relief/ETOPO5/TOPO/ETOPO5/ETOPO5.DOS",
    "BCB4ED5585E07FFE4244B19CB0D645C0CEB10877A22A71B21370EFA19E6CB792")
w,h = 4320,2160
assert len(relief.read_bytes()) == w*h*2
(target/"Elevation.bin").write_bytes(relief.read_bytes())

def polygons(name, expected):
    file = "ne_50m_" + name
    p = data(name+".zip", "https://naturalearth.s3.amazonaws.com/50m_physical/"+file+".zip",expected)
    with ZipFile(p) as z:
        raw = z.read(file+".shp")
    pos = 100
    while pos<len(raw):
        length, = struct.unpack_from(">I",raw,pos+4)
        chunk = memoryview(raw)[pos+8:pos+8+2*length]
        pos += 8 + 2*length
        kind, = struct.unpack_from("<I",chunk)
        if kind==0: continue
        assert kind==5
        n,m = struct.unpack_from("<II",chunk,36)
        offsets = list(struct.unpack_from(f"<{n}I",chunk,44))+[m]
        points = list(struct.iter_unpack("<dd",chunk[44+4*n:]))
        yield [points[i:j] for i,j in zip(offsets,offsets[1:])]

# Intersect constant-latitude lines using the even-odd rule within each shape.
def classify(geometries, value):
    for polygon in geometries:
        cuts = {}
        for ring in polygon:
            for (x1,y1),(x2,y2) in zip(ring,ring[1:]):
                if y1==y2: continue
                lo,hi = sorted(((90-y1)*12,(90-y2)*12))
                for i in range(max(0,ceil(lo)),min(h,ceil(hi))):
                    lon = x1 + (90-i/12-y1)*(x2-x1)/(y2-y1)
                    cuts.setdefault(i,[]).append(lon)
        for i,segments in cuts.items():
            segments.sort()
            assert len(segments)%2==0
            for a,b in zip(segments[::2],segments[1::2]):
                for col in range(ceil(a*12),ceil(b*12)):
                    index=i*w+col%w
                    bit=1<<(index%8)
                    if value: land[index//8] |= bit
                    else: land[index//8] &= ~bit

land=bytearray(w*h//8)
classify(polygons("land","0B8E670CF80DCE9CBEBE2A193BC44BA5602758C22E1FA603980553646D7FF162"),True)
classify(polygons("lakes","F28D42C286D96B57A17AAC2CBEB432F8C65532C20063495711FBC64E24666DF3"),False)
for lat,lon,expected in [(40,116,1),(0,-160,0),(-89,5,1),(43,20,1),(0,0,0)]:
    idx=(90-lat)*12*w+lon*12%w
    assert ((land[idx//8]>>(idx%8)) & 1)==expected
(target/"Land.bits").write_bytes(land)
print("Relief sample count",w*h,"Land sample count",sum(b.bit_count() for b in land))
