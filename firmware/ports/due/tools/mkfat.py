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

IMAGE_SIZE = 128 * 1024
SECTOR = 512
SECTORS_PER_CLUSTER = 1
RESERVED = 1
NUM_FATS = 2
ROOT_ENTRIES = 32
ROOT_SECTORS = (ROOT_ENTRIES * 32 + SECTOR - 1) // SECTOR
VOLUME_LABEL = "AJEDREZ"
DOS_TIME = 0x6000  # 12:00:00
DOS_DATE = 0x5D93  # 2026-12-19

# Archivos que ejecuta Windows: tienen que ir en CRLF y sin caracteres no
# ASCII. Windows PowerShell lee los .ps1 sin BOM con la pagina de codigo del
# sistema, y cmd no se lleva bien con lineas sueltas en LF.
WINDOWS_STRICT = ("ABRIR.CMD", "SERVIDOR.PS1", "PARAR.CMD", "LEEME.TXT")

FILES = [
    ("INDEX.HTM", WEB / "index.html"),
    ("APP.JS", WEB / "app.js"),
    ("STYLE.CSS", WEB / "style.css"),
    ("ICON.SVG", WEB / "icon.svg"),
    ("ABRIR.CMD", WINDOWS / "ABRIR.CMD"),
    ("SERVIDOR.PS1", WINDOWS / "SERVIDOR.PS1"),
    ("PARAR.CMD", WINDOWS / "PARAR.CMD"),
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


def validate_sources(files: list[tuple[str, bytes]]) -> list[str]:
    """Comprobaciones de los archivos que van dentro de la unidad."""
    errors: list[str] = []
    names = [n for n, _ in files]
    for name in names:
        if name != name.upper():
            errors.append(f"nombre en minusculas: {name}")
    if len(set(names)) != len(names):
        errors.append("hay nombres duplicados")
    for name, content in files:
        if not content:
            errors.append(f"{name} esta vacio")
        if name in WINDOWS_STRICT:
            try:
                content.decode("ascii")
            except UnicodeDecodeError:
                errors.append(f"{name} tiene bytes no ASCII (Windows lo leeria mal)")
            if b"\r\n" not in content:
                errors.append(f"{name} no usa CRLF")
            if b"\n" in content.replace(b"\r\n", b""):
                errors.append(f"{name} tiene saltos de linea sueltos (LF sin CR)")
    return errors


def validate_image(image: bytes) -> list[str]:
    """Revalida la imagen FAT12: coherencia del BPB, cadenas y directorio raiz.

    Windows es mucho mas estricto que Linux al montar; si algo falla aqui es
    muy probable que la unidad no aparezca en un PC de otra persona.
    """
    errors: list[str] = []
    if len(image) < SECTOR or len(image) % SECTOR:
        return ["tamano de imagen invalido"]
    boot = image[:SECTOR]
    if boot[510:512] != b"\x55\xAA":
        errors.append("falta la firma 0x55AA del sector de arranque")
    if boot[0] != 0xEB:
        errors.append("falta el salto de inicio del sector de arranque")
    byts, spc, rsvd, nfats, rootent, totsec16, media, fatsz, secptrk, heads = struct.unpack_from(
        "<HBHBHHBHHH", boot, 11
    )
    if byts != SECTOR:
        errors.append(f"bytes por sector = {byts}, debe ser 512")
    if spc & (spc - 1) or spc == 0:
        errors.append("sectores por cluster no es potencia de 2")
    if nfats != 2:
        errors.append("NumeroFATs debe ser 2")
    if rootent == 0 or rootent % 16:
        errors.append("entradas del directorio raiz invalidas")
    total = len(image) // SECTOR
    if totsec16 != total:
        errors.append(f"SectoresTotales16 = {totsec16}, la imagen tiene {total}")
    if media not in (0xF0, 0xF5, 0xF8):
        errors.append(f"descriptor de medio 0x{media:02X} inesperado")
    # BS_DrvNum: 0x80 para disco fijo (medio 0xF8), 0x00 para disquete (0xF0).
    expect_drv = 0x80 if media == 0xF8 else 0x00
    if boot[36] != expect_drv:
        errors.append(f"BS_DrvNum = 0x{boot[36]:02X} no concuerda con el medio 0x{media:02X}")
    if boot[38] != 0x29 or boot[54:62] != b"FAT12   ":
        errors.append("faltan el identificador extendido o el sistema FAT12")
    if boot[43:54].decode("ascii", "replace").strip() != VOLUME_LABEL:
        errors.append("el nombre del volumen del BPB no coincide")
    if boot[3:11].decode("ascii", "replace").rstrip() != VOLUME_LABEL:
        errors.append("el OEM name del sector de arranque no coincide")
    if not secptrk or not heads:
        errors.append("geometria (sectores/pista o cabezales) a cero")
    if total % (secptrk * heads):
        errors.append("la geometria no divide exactamente la unidad")

    fat_off = rsvd * SECTOR
    fat = image[fat_off : fat_off + fatsz * SECTOR]
    e0 = struct.unpack_from("<H", fat, 0)[0] & 0xFFF
    e1 = (struct.unpack_from("<H", fat, 1)[0] >> 4) & 0xFFF
    if (e0 & 0xF00) != 0xF00 or (e1 & 0xF00) != 0xF00:
        errors.append("los dos primeros elementos de la FAT no valen 0xFFX")
    if (e0 & 0xFF) != media:
        errors.append(f"FAT[0] = 0x{e0:03X} no coincide con el descriptor de medio")

    def entry(i: int) -> int:
        off = (i * 3) // 2
        v = struct.unpack_from("<H", fat, off)[0]
        return (v >> 4) if i & 1 else (v & 0xFFF)

    data_start = rsvd + nfats * fatsz + ((rootent * 32 + SECTOR - 1) // SECTOR)
    clusters = (total - data_start) // spc
    root_off = (rsvd + nfats * fatsz) * SECTOR
    root = image[root_off : root_off + ((rootent * 32 + SECTOR - 1) // SECTOR) * SECTOR]
    label_seen = False
    used_sectors: set[int] = set()
    for pos in range(0, len(root), 32):
        e = root[pos : pos + 32]
        first = e[0]
        if first == 0x00:
            break
        if first == 0xE5:
            continue
        attr = e[11]
        if attr & 0x18:  # etiqueta de volumen o sistema
            label_seen = True
            if attr != 0x08:
                errors.append("atributo de la etiqueta del volumen inesperado")
            continue
        name = e[0:11].decode("ascii", "replace")
        if not all(c.isalnum() or c == " " for c in name):
            errors.append(f"nombre con caracteres raros: {name!r}")
        size = struct.unpack_from("<I", e, 28)[0]
        cluster = struct.unpack_from("<H", e, 26)[0]
        stamp = struct.unpack_from("<H", e, 24)[0]
        year, month, day = (stamp >> 9) + 1980, (stamp >> 5) & 0xF, stamp & 0x1F
        if not (1980 <= year <= 2107 and 1 <= month <= 12 and 1 <= day <= 31):
            errors.append(f"fecha DOS invalida ({year:04d}-{month:02d}-{day:02d}) en {name}")
        stamp_t = struct.unpack_from("<H", e, 22)[0]
        if (stamp_t >> 11) > 23 or ((stamp_t >> 5) & 0x3F) > 59 or (stamp_t & 0x1F) > 59:
            errors.append(f"hora DOS invalida en {name}")
        if size:
            if cluster < 2 or cluster >= clusters + 2:
                errors.append(f"{name}: cluster inicial {cluster} fuera de rango")
                continue
            seen = set()
            expected = (size + spc * SECTOR - 1) // (spc * SECTOR)
            count = 0
            while cluster and cluster != 0xFFF:
                if cluster in seen:
                    errors.append(f"{name}: bucle en la cadena de clusters")
                    break
                if cluster >= clusters + 2:
                    errors.append(f"{name}: cluster {cluster} fuera de rango")
                    break
                seen.add(cluster)
                used_sectors.update(range((data_start + (cluster - 2) * spc) * SECTOR,
                                         (data_start + (cluster - 1) * spc) * SECTOR))
                count += 1
                cluster = entry(cluster)
            if count != expected:
                errors.append(f"{name}: {count} clusters para {expected} que pide el tamano")
    if not label_seen:
        errors.append("no hay entrada de etiqueta de volumen en el directorio raiz")
    for other in range(1, nfats):
        if image[fat_off : fat_off + fatsz * SECTOR] != image[
            fat_off + other * fatsz * SECTOR : fat_off + (other + 1) * fatsz * SECTOR
        ]:
            errors.append(f"la copia {other + 1} de la FAT no es identica a la primera")
            break
    if len(used_sectors) > (total - data_start) * SECTOR:
        errors.append("los datos desbordan la zona de datos")
    return errors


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
    image = bytes(out)
    problems = validate_image(image)
    if problems:
        raise ValueError("FAT12 invalida: " + "; ".join(problems))
    return image


def collect_files() -> list[tuple[str, bytes]]:
    result = []
    for name, path in FILES:
        if not path.is_file():
            raise FileNotFoundError(path)
        result.append((name, path.read_bytes()))
    errors = validate_sources(result)
    if errors:
        raise ValueError("; ".join(errors))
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
    files = collect_files()
    image = build_fat12(files)
    write_header(image, args.header)
    if args.image:
        args.image.write_bytes(image)
    usado = sum(len(content) for _, content in files)
    sectores = sum((len(content) + SECTOR - 1) // SECTOR for _, content in files)
    # La cabecera C+ incrusta la imagen entera: eso es lo que paga en flash.
    flash = len(image)
    print(f"FAT12 {flash} bytes, {sectores} sectores de datos ({usado} bytes de contenido)")
    print(f"  flash ocupada por la unidad: {flash} bytes")
    print(f"  archivos: {', '.join(name for name, _ in files)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
