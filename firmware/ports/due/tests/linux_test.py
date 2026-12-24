#!/usr/bin/env python3
"""Comprueba la lista blanca y los lanzadores Linux de la unidad AJEDREZ."""
import importlib.util
import sys
from importlib.machinery import SourceFileLoader
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import mkfat  # noqa: E402


def load_server():
    path = ROOT / "web" / "linux" / "SERVIDOR.PY"
    loader = SourceFileLoader("servidor_linux", str(path))
    spec = importlib.util.spec_from_loader(loader.name, loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


def main():
    server = load_server()
    for cmd in [
        "ping",
        "new",
        "go 1",
        "go 5",
        "legal e2",
        "move e2e4",
        "move e7e8q",
        "fen rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "fen 8/8/8/8/8/8/8/8 w - - 0 1",
    ]:
        assert server.CMD_RE.fullmatch(cmd), cmd
    for cmd in ["", "kbd off", "go 6", "move e2e4x", "fen bad fen", "new\n"]:
        assert not server.CMD_RE.fullmatch(cmd), cmd

    # Los lanzadores Linux tienen que ir en LF: un CR al final de linea rompe
    # el shebang y "sh ABRIR.SH" falla con errores de sintaxis invisibles.
    for name in ("ABRIR.SH", "SERVIDOR.PY"):
        data = (ROOT / "web" / "linux" / name).read_bytes()
        assert b"\r" not in data, f"{name} tiene CRLF: sh/bash no lo ejecuta"
    assert (ROOT / "web" / "linux" / "ABRIR.SH").read_bytes().startswith(b"#!/bin/sh")
    assert (ROOT / "web" / "linux" / "SERVIDOR.PY").read_bytes().startswith(b"#!/usr/bin/env python3")

    names = dict(mkfat.collect_files())
    for name in ["ABRIR.SH", "SERVIDOR.PY", "INDEX.HTM", "APP.JS", "STYLE.CSS", "ICON.SVG"]:
        assert name in names, name
    assert b"SERVIDOR.PY" in names["ABRIR.SH"]
    assert b"python3" in names["ABRIR.SH"]
    for target in server.FILES.values():
        assert target in names, target

    print("Linux OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
