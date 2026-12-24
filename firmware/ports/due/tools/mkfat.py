#!/usr/bin/env python3
"""Genera la imagen FAT12 (lectura) y la cabecera C++ con la web y el lanzador."""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WEB = ROOT / "web"
WINDOWS = WEB / "windows"
DEFAULT_HEADER = ROOT / "chess" / "msc_image.h"
DEFAULT_IMAGE = ROOT / "web" / "ajedrez.img"

IMAGE_SIZE = 64 * 1024
SECTOR = 512
SECTORS_PER_CLUSTER = 1
RESERVED = 1
NUM_FATS = 2
ROOT_ENTRIES = 32
ROOT_SECTORS = (ROOT_ENTRIES * 32 + SECTOR - 1) // SECTOR
VOLUME_LABEL = "AJEDREZ"
DOS_TIME = 0x6000  # 12:00:00
DOS_DATE = 0x5D93  # 2026-12-19

FILES = [
    ("INDEX.HTM", WEB / "index.html"),
    ("APP.JS", WEB / "app.js"),
    ("STYLE.CSS", WEB / "style.css"),
    ("ICON.SVG", WEB / "icon.svg"),
    ("ABRIR.CMD", WINDOWS / "ABRIR.CMD"),
    ("SERVIDOR.PS1", WINDOWS / "SERVIDOR.PS1"),
    ("ABRIR.SH", WEB / "linux" / "ABRIR.SH"),
    ("SERVIDOR.PY", WEB / "linux" / "SERVIDOR.PY"),
    ("LEEME.TXT", WINDOWS / "LEEME.TXT"),
]


def _name83(name: str) -> tuple[bytes, bytes]:
    base, dot, ext = name.partition(".")
    if dot and "." in ext:
        raise ValueError(f"nombre no 8.3: {name}")
    if not base or not ext or len(base) > 8 or len(ext) > 3:
        raise ValueError(f"nombre no 8.3: {name}")
    if not all(c.isalnum() for c in base + ext):
        raise ValueError(f"nombre no 8.3: {name}")
    return name[: len(base)].upper().ljust(8).encode("ascii"), ext.upper().ljust(3).encode("ascii")


def build_fat12(files: list[tuple[str, bytes]], size: int = IMAGE_SIZE, label: str = VOLUME_LABEL) -> bytes:
    if size % SECTOR or size < 16 * SECTOR:
        raise ValueError("tamaño de imagen inválido")
    label = label.upper()[:11].ljust(11)
    total_sectors = size // SECTOR

    fat_sectors = 1
    while True:
        data_start = RESERVED + NUM_FATS * fat_sectors + ROOT_SECTORS
        data_sectors = total_sectors - data_start
        if data_sectors <= 0:
            raise ValueError("imagen demasiado pequeña")
        max_clusters = data_sectors // SECTORS_PER_CLUSTER
        capacity = (fat_sectors * SECTOR * 2) // 3
        if max_clusters + 2 <= capacity:
            break
        fat_sectors += 1
    if max_clusters >= 4085:
        raise ValueError("demasiados clusters para FAT12")

    fat = [0] * (max_clusters + 2)
    fat[0] = 0xFF8
    fat[1] = 0xFFF
    next_cluster = 2
    root = bytearray(ROOT_SECTORS * SECTOR)

    def add_entry(name: bytes, attr: int, cluster: int, length: int) -> None:
        nonlocal root_pos
        entry = bytearray(32)
        entry[0:11] = name
        entry[11] = attr
        struct.pack_into("<H", entry, 22, DOS_TIME)
        struct.pack_into("<H", entry, 24, DOS_DATE)
        struct.pack_into("<H", entry, 26, cluster)
        struct.pack_into("<I", entry, 28, length)
        root[root_pos : root_pos + 32] = entry
        root_pos += 32

    root_pos = 0
    add_entry(label.encode("ascii"), 0x08, 0, 0)

    data = bytearray((max_clusters) * SECTOR * SECTORS_PER_CLUSTER)
    for fname, content in files:
        if root_pos // 32 >= ROOT_ENTRIES:
            raise ValueError("directorio raíz lleno")
        base, ext = _name83(fname)
        first = 0
        if content:
            clusters = (len(content) + SECTOR * SECTORS_PER_CLUSTER - 1) // (SECTOR * SECTORS_PER_CLUSTER)
            if next_cluster + clusters > max_clusters + 2:
                raise ValueError("no cabe en la imagen")
            first = next_cluster
            pos = 0
            for i in range(clusters):
                cl = next_cluster
                next_cluster += 1
                fat[cl] = cl + 1 if i + 1 < clusters else 0xFFF
                start = (cl - 2) * SECTOR * SECTORS_PER_CLUSTER
                chunk = content[pos : pos + SECTOR * SECTORS_PER_CLUSTER]
                data[start : start + len(chunk)] = chunk
                pos += len(chunk)
        add_entry(base + ext, 0x20, first, len(content))

    # FAT12 empaquetada.
    fat_bytes = bytearray(fat_sectors * SECTOR)
    for i, value in enumerate(fat):
        off = (i * 3) // 2
        if off + 1 >= len(fat_bytes):
            break
        if i % 2 == 0:
            fat_bytes[off] = value & 0xFF
            fat_bytes[off + 1] = (fat_bytes[off + 1] & 0xF0) | ((value >> 8) & 0x0F)
        else:
            fat_bytes[off] = (fat_bytes[off] & 0x0F) | ((value & 0x0F) << 4)
            fat_bytes[off + 1] = (value >> 4) & 0xFF

    boot = bytearray(SECTOR)
    boot[0:3] = b"\xEB\x3C\x90"
    boot[3:11] = b"AJEDREZ "
    struct.pack_into("<HBHBHHBHHHII", boot, 11,
                     SECTOR, SECTORS_PER_CLUSTER, RESERVED, NUM_FATS, ROOT_ENTRIES,
                     total_sectors, 0xF8, fat_sectors, 32, 2, 0, 0)
    boot[36] = 0x80
    boot[37] = 0x00
    boot[38] = 0x29
    struct.pack_into("<I", boot, 39, 0x414A4544)
    boot[43:54] = label.encode("ascii")
    boot[54:62] = b"FAT12   "
    boot[510:512] = b"\x55\xAA"

    out = bytearray(size)
    out[0:SECTOR] = boot
    fat_off = RESERVED * SECTOR
    for i in range(NUM_FATS):
        out[fat_off + i * fat_sectors * SECTOR : fat_off + (i + 1) * fat_sectors * SECTOR] = fat_bytes
    root_off = (RESERVED + NUM_FATS * fat_sectors) * SECTOR
    out[root_off : root_off + len(root)] = root
    out[data_start * SECTOR : data_start * SECTOR + len(data)] = data
    return bytes(out)


def collect_files() -> list[tuple[str, bytes]]:
    result = []
    for name, path in FILES:
        if not path.is_file():
            raise FileNotFoundError(path)
        result.append((name, path.read_bytes()))
    return result


def write_header(image: bytes, path: Path) -> None:
    lines = [
        "// Generado por tools/mkfat.py; no editar a mano.",
        "#pragma once",
        "#include <stdint.h>",
        "",
        f"static const uint32_t MSC_IMAGE_SIZE = {len(image)}u;",
        "static const uint8_t MSC_IMAGE[MSC_IMAGE_SIZE] = {",
    ]
    for i in range(0, len(image), 16):
        chunk = image[i : i + 16]
        lines.append("  " + ",".join(f"0x{b:02X}" for b in chunk) + ",")
    lines.append("};")
    lines.append("")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines), encoding="ascii")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--header", type=Path, default=DEFAULT_HEADER)
    parser.add_argument("--image", type=Path, default=None)
    args = parser.parse_args()
    image = build_fat12(collect_files())
    write_header(image, args.header)
    if args.image:
        args.image.write_bytes(image)
    used = sum((len(content) + SECTOR - 1) // SECTOR for _, content in collect_files())
    print(f"FAT12 {len(image)} bytes, {used} sectores de datos, cabecera {args.header}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
