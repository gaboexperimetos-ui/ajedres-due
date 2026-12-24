#!/usr/bin/env python3
"""Comprueba la imagen FAT12 generada y que los archivos se leen intactos."""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import mkfat  # noqa: E402


def fat_entry(fat, i):
    off = (i * 3) // 2
    v = struct.unpack_from("<H", fat, off)[0]
    if i & 1:
        return v >> 4
    return v & 0xFFF


def read_root_file(image, name, fat, data_start):
    root_off = (mkfat.RESERVED + mkfat.NUM_FATS * fat_sectors) * mkfat.SECTOR
    root = image[root_off : root_off + mkfat.ROOT_SECTORS * mkfat.SECTOR]
    for pos in range(0, len(root), 32):
        entry = root[pos : pos + 32]
        if not entry or entry[0] == 0:
            break
        raw = entry[0:11].decode("ascii")
        if entry[11] & 0x18:
            continue
        short = raw[:8].rstrip() + "." + raw[8:].rstrip()
        if short == name:
            chunk = bytearray()
            cluster = struct.unpack_from("<H", entry, 26)[0]
            size = struct.unpack_from("<I", entry, 28)[0]
            while cluster and cluster < 0xFF8:
                start = data_start + (cluster - 2) * mkfat.SECTOR
                chunk += image[start : start + mkfat.SECTOR]
                cluster = fat_entry(fat, cluster)
            return bytes(chunk[:size])
    return None


def main():
    global fat_sectors
    files = mkfat.collect_files()
    image = mkfat.build_fat12(files)
    assert len(image) == mkfat.IMAGE_SIZE
    assert image[510:512] == b"\x55\xaa"
    assert image[43:54] == b"AJEDREZ    "
    assert struct.unpack_from("<H", image, 11)[0] == 512
    assert struct.unpack_from("<H", image, 17)[0] == mkfat.ROOT_ENTRIES

    fat_sectors = struct.unpack_from("<H", image, 22)[0]
    fat_off = mkfat.RESERVED * mkfat.SECTOR
    fat = image[fat_off : fat_off + fat_sectors * mkfat.SECTOR]
    assert fat_entry(fat, 0) == 0xFF8 and fat_entry(fat, 1) == 0xFFF
    data_start = (mkfat.RESERVED + mkfat.NUM_FATS * fat_sectors + mkfat.ROOT_SECTORS) * mkfat.SECTOR

    root_off = (mkfat.RESERVED + mkfat.NUM_FATS * fat_sectors) * mkfat.SECTOR
    assert image[root_off : root_off + 11] == b"AJEDREZ    "
    assert image[root_off + 11] == 0x08
    for name, content in files:
        assert read_root_file(image, name, fat, data_start) == content, name

    print("FAT12 OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
