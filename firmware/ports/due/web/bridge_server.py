#!/usr/bin/env python3
"""Sirve la web en localhost y hace de puente serie HTTP para la Due (cero clics)."""
import os
import sys
import glob
import time
import socket
import select
import termios
import urllib.parse

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8123
WEB_DIR = os.path.dirname(os.path.abspath(__file__))

FILES = {
    "/": "index.html",
    "/index.html": "index.html",
    "/favicon.ico": "icon.svg",
    "/app.js": "app.js",
    "/style.css": "style.css",
    "/icon.svg": "icon.svg",
}
TYPES = {
    ".html": "text/html; charset=utf-8",
    ".js": "application/javascript; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".svg": "image/svg+xml",
}


def open_port(name, timeout_read):
    try:
        fd = os.open(name, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    except Exception:
        return None
    try:
        a = termios.tcgetattr(fd)
        a[0] = 0
        a[1] = 0
        a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        a[3] = 0
        a[4] = termios.B115200
        a[5] = termios.B115200
        a[6][termios.VMIN] = 0
        a[6][termios.VTIME] = 0
        termios.tcsetattr(fd, termios.TCSANOW, a)
    except Exception:
        os.close(fd)
        return None
    return fd


def port_cmd(fd, text, wait):
    # Descartar respuestas viejas (peticiones que expiraron) antes de preguntar.
    try:
        while select.select([fd], [], [], 0)[0]:
            if not os.read(fd, 4096):
                break
    except Exception:
        pass
    try:
        os.write(fd, (text + "\n").encode())
    except Exception:
        return None
    end = time.time() + wait
    out = b""
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.05)
        if r:
            try:
                c = os.read(fd, 4096)
            except Exception:
                c = b""
            if c:
                out += c
                if b"\n" in out:
                    break
    line = out.decode(errors="replace").strip()
    return line or None


def find_due():
    for name in sorted(glob.glob("/dev/ttyACM*")):
        fd = open_port(name, 1.5)
        if fd is None:
            continue
        try:
            hit = port_cmd(fd, "ping", 1.5) == "pong"
        except Exception:
            hit = False
        if hit:
            return fd
        try:
            os.close(fd)
        except Exception:
            pass
    return None


ser = None
last = time.time()


def handle(conn):
    global ser, last
    try:
        req = conn.makefile("rb")
        line = req.readline().decode("latin-1")
        parts = line.split()
        path = parts[1] if len(parts) > 1 else "/"
        while True:
            h = req.readline()
            if not h or h in (b"\r\n", b"\n"):
                break
        req.close()
        base = path.split("?", 1)[0]
        q = urllib.parse.parse_qs(path.split("?", 1)[1]) if "?" in path else {}
        body = b"404"
        ctype = "text/plain"
        status = "404 Not Found"
        if base == "/api/connect":
            if ser is None:
                ser = find_due()
            ok = bool(ser is not None) and port_cmd(ser, "ping", 3) == "pong"
            if not ok:
                try:
                    if ser is not None:
                        os.close(ser)
                except Exception:
                    pass
                ser = None
            body = b"ok" if ok else b"err sin_due"
            status = "200 OK" if ok else "503 Service Unavailable"
        elif base == "/api/cmd":
            text = (q.get("line") or [""])[0]
            if not text or len(text) > 200:
                body = b"err comando"
                status = "400 Bad Request"
            else:
                if ser is None:
                    ser = find_due()
                reply = port_cmd(ser, text, 15) if ser is not None else None
                if reply is None:
                    try:
                        if ser is not None:
                            os.close(ser)
                    except Exception:
                        pass
                    ser = None
                    body = b"err sin_due"
                    status = "503 Service Unavailable"
                else:
                    body = reply.encode()
                    status = "200 OK"
        else:
            name = FILES.get(base)
            if name:
                data = open(os.path.join(WEB_DIR, name), "rb").read()
                ext = os.path.splitext(name)[1]
                body = data
                ctype = TYPES.get(ext, "application/octet-stream")
                status = "200 OK"
        head = (
            "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %d\r\n"
            "Cache-Control: no-store\r\nConnection: close\r\n\r\n" % (status, ctype, len(body))
        ).encode()
        conn.sendall(head + body)
    except Exception:
        pass
    finally:
        try:
            conn.close()
        except Exception:
            pass
    last = time.time()


srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", PORT))
srv.listen(8)
print("bridge on %d" % PORT, flush=True)
while True:
    conn, _ = srv.accept()
    handle(conn)
    if ser is not None and time.time() - last > 3600:
        try:
            os.close(ser)
        except Exception:
            pass
        ser = None
