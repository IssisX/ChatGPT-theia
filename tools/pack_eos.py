#!/usr/bin/env python3
"""Pack the pinned ANEOS tables without resampling their thermodynamic axes.

See docs/eos.md for sources, license and format. Standard library only.
"""
import argparse
import array
import hashlib
import math
from pathlib import Path
import struct
import sys
import urllib.request

RECORD = "https://zenodo.org/records/12732259/files/"
SOURCES = (
    ("ANEOS_forsterite_S19.txt", "63c42060f9261bd59778e38d945a61f0ebf85cb2fcfa7102055739931cce9136", 273970618),
    ("ANEOS_iron_S20.txt", "8a486141d2b634bff64dc2f9dd04fd2e8649f76e18bc7438cd17591daaf85910", 55992753),
)
R = 6_371_000.0
M = 5.972e24
G = 6.67430e-11
DENSITY = M / R**3
ENERGY = G*M/R
PRESSURE = DENSITY*ENERGY
SPEED = math.sqrt(ENERGY)
MAGIC = 0x314f4541  # AEO1
HEADER_WORDS = 16


def checksum(path, expected, size):
    if path.stat().st_size != size:
        raise ValueError(f"Wrong source file size: {path.name}")
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    if h.hexdigest() != expected:
        raise ValueError(f"Wrong source checksum: {path.name}")


def load_source(path):
    with path.open() as f:
        version = next(s for s in f if not s.startswith("#")).strip()
        if version != "20220714":
            raise ValueError(f"Unsupported table version {version}")
        nr, nt = map(int, f.readline().split())
        rho = array.array("f", (float(x)/DENSITY for x in f.readline().split()))
        temp = array.array("f", map(float, f.readline().split()))
        if len(rho) != nr or len(temp) != nt or any(not math.isfinite(x) or x <= 0 for x in (*rho, *temp)):
            raise ValueError("Invalid table axes")
        if any(a >= b for axis in (rho, temp) for a, b in zip(axis, axis[1:])):
            raise ValueError("Non-increasing table axes")
        data = array.array("f")
        last = [-math.inf]*nr
        for ti in range(nt):
            for ri in range(nr):
                u, p, c, _ = map(float, f.readline().split())
                if not all(map(math.isfinite, (u,p,c))) or c < 0 or p < 0 or u < 0 or u < last[ri]:
                    raise ValueError(f"Invalid table state {ri}, {ti}: {u}, {p}, {c}")
                last[ri] = u
                data.extend((u/ENERGY, p/PRESSURE, c/SPEED))
        if f.read().strip():
            raise ValueError("Unexpected trailing table data")
    return nr, nt, rho, temp, data


def write_array(f, values):
    if sys.byteorder != "little":
        values.byteswap()
    values.tofile(f)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sources", type=Path, required=True, help="cache directory")
    ap.add_argument("--output", type=Path, required=True)
    args = ap.parse_args()
    args.sources.mkdir(parents=True, exist_ok=True)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    header = [MAGIC, 1, HEADER_WORDS, 0] + [0]*12
    offset = HEADER_WORDS
    tempout = args.output.with_suffix(".tmp")
    with tempout.open("wb") as dst:
        dst.write(bytes(HEADER_WORDS*4))
        for mat, (name, digest, size) in enumerate(SOURCES):
            path = args.sources/name
            if not path.exists():
                tmp = path.with_suffix(".download")
                urllib.request.urlretrieve(RECORD+name+"?download=1", tmp)
                checksum(tmp, digest, size)
                tmp.replace(path)
            checksum(path, digest, size)
            nr, nt, rho, temp, data = load_source(path)
            start = 4+mat*6
            header[start:start+6] = [nr, nt, offset, offset+nr, offset+nr+nt, len(data)]
            for values in (rho, temp, data):
                write_array(dst, values)
                offset += len(values)
            print(f"{name}: {nr} x {nt} exact source nodes", flush=True)
        header[3] = offset
        dst.seek(0)
        dst.write(struct.pack("<16I", *header))
    tempout.replace(args.output)
    print(f"{args.output}: {args.output.stat().st_size:,} bytes")


if __name__ == "__main__":
    main()
