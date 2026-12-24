#!/usr/bin/env python3
"""Puente HTTP y serie para la unidad AJEDREZ en Linux, sin instalar nada."""
import glob
import os
import re
import select
import shutil
import socket
import subprocess
import sys
import termios
import time
import urllib.parse
import webbrowser

WEB_DIR = os.path.dirname(os.path.abspath(__file__))
PORTS = range(8123, 8131)
IDLE_SECONDS = 3600
FILES = {
    "/": "INDEX.HTM",
    "/index.html": "INDEX.HTM",
    "/favicon.ico": "ICON.SVG",
    "/app.js": "APP.JS",
    "/style.css": "STYLE.CSS",
    "/icon.svg": "ICON.SVG",
}
TYPES = {
    ".HTM": "text/html; charset=utf-8",
    ".JS": "application/javascript; charset=utf-8",
    ".CSS": "text/css; charset=utf-8",
    ".SVG": "image/svg+xml",
}
CMD_RE = re.compile(
    r"ping|new|go [1-5]|legal [a-h][1-8]|move [a-h][1-8][a-h][1-8][qrbn]?|"
    r"fen [rnbqkpRNBQKP1-8/]+ [wb] (?:-|[KQkq]{1,4}) (?:[a-h][1-8]|-) "
    r"[0-9]{1,3} [0-9]{1,3}"
)

ser = None
last = time.time()


def open_port(name):
    try:
        fd = os.open(name, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    except PermissionError:
        return -2
    except OSError:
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


# Que primera palabra tiene cada respuesta legitima del firmware. Sin esto, la
# primera linea que llega se toma por la respuesta: como la Due imprime lineas que
# no contestan a nada ("DBG kbd ..." al lanzar el tablero) y un "go 5" lento puede
# dejar caducada la cola de la peticion anterior, el puente veia "pos ..." cuando
# habia pedido "pong" y descartaba el puerto (en Windows eso es quedarse sin
# tablero, porque Try-Port decide ahi si ese COM es la Due).
REPLY_WORDS = {
    "ping": ("pong",),
    "new": ("pos",),
    "fen": ("pos",),
    "legal": ("moves",),
    "move": ("ok", "err"),
    "go": ("best", "err"),
}
ALL_WORDS = ("pong", "pos", "moves", "best", "ok", "err")


def expected_for(text):
    head = (text or "").strip().split(" ", 1)[0]
    return REPLY_WORDS.get(head, ALL_WORDS)


def pick_reply(lines, expected):
    """Primera linea de la lista que puede ser respuesta del comando."""
    for line in lines:
        line = (line or "").strip()
        if not line:
            continue
        if line.split(" ", 1)[0] in expected:
            return line
    return None


def port_cmd(fd, text, wait):
    """Envia un comando a la Due y devuelve SU respuesta, o None."""
    expected = expected_for(text)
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
    buf = b""
    lines = []
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.05)
        if not r:
            got = pick_reply(lines, expected)
            if got:
                return got
            continue
        try:
            c = os.read(fd, 4096)
        except Exception:
            c = b""
        if not c:
            continue
        buf += c
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            lines.append(raw.decode(errors="replace"))
            got = pick_reply(lines, expected)
            if got:
                return got
    if buf:
        lines.append(buf.decode(errors="replace"))
    return pick_reply(lines, expected)


def fix_permissions(paths):
    # Un CachyOS recien instalado no mete al usuario en dialout: el puerto es
    # root:uucp. Se pide permiso una vez por polkit en vez de dejar la placa muerta.
    if not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
        return
    pkexec = shutil.which("pkexec")
    if not pkexec:
        return
    try:
        subprocess.run([pkexec, "chmod", "a+rw"] + paths, timeout=120, check=False)
    except Exception:
        pass


def find_due(prompt=True):
    denied = []
    for name in sorted(glob.glob("/dev/ttyACM*")):
        fd = open_port(name)
        if fd == -2:
            denied.append(name)
            continue
        if not fd:
            continue
        try:
            hit = False
            for _ in range(3):
                if port_cmd(fd, "ping", 0.8) == "pong":
                    hit = True
                    break
                time.sleep(0.25)
        except Exception:
            hit = False
        if hit:
            return fd
        try:
            os.close(fd)
        except Exception:
            pass
    if denied and prompt:
        fix_permissions(denied)
        return find_due(False)
    return None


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
            ok = ser is not None and port_cmd(ser, "ping", 3) == "pong"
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
            if not text or len(text) > 200 or not CMD_RE.fullmatch(text):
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
                with open(os.path.join(WEB_DIR, name), "rb") as f:
                    body = f.read()
                ctype = TYPES.get(os.path.splitext(name)[1], "application/octet-stream")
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


def existing_board(port):
    try:
        with socket.create_connection(("127.0.0.1", port), timeout=0.5) as s:
            s.settimeout(0.5)
            s.sendall(b"GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n")
            data = b""
            while len(data) < 4096:
                chunk = s.recv(4096)
                if not chunk:
                    break
                data += chunk
        return b"<title>Ajedrez Due</title>" in data
    except OSError:
        return False


def main():
    global ser
    for p in PORTS:
        if existing_board(p):
            webbrowser.open("http://127.0.0.1:%d/" % p)
            return 0
    srv = None
    port = 0
    for p in PORTS:
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            s.bind(("127.0.0.1", p))
            s.listen(8)
            srv = s
            port = p
            break
        except OSError:
            s.close()
    if srv is None:
        return 1
    srv.settimeout(1.0)
    try:
        webbrowser.open("http://127.0.0.1:%d/" % port)
    except Exception:
        pass
    try:
        while True:
            try:
                conn, _ = srv.accept()
            except socket.timeout:
                if time.time() - last > IDLE_SECONDS:
                    break
                continue
            handle(conn)
    finally:
        srv.close()
        if ser is not None:
            try:
                os.close(ser)
            except Exception:
                pass
            ser = None
    return 0


if __name__ == "__main__":
    sys.exit(main())
