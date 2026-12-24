#!/usr/bin/env python3
"""Comprueba los lanzadores de Windows de la unidad AJEDREZ.

No hace falta un PC con Windows: se verifica lo que rompe la plataforma, que
es lo que hacia que la placa solo funcionara en el Linux del proyecto.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import mkfat  # noqa: E402

WINDOWS_DIR = ROOT / "web" / "windows"
CHESS = ROOT / "chess"

fails = []


def check(name, ok, detail=""):
    if not ok:
        fails.append(f"{name}{': ' + detail if detail else ''}")


def read_text(path):
    return path.read_bytes().decode("utf-8", "replace")


def check_windows_files(names):
    """CRLF, ASCII y fin de linea unificado en lo que ejecuta Windows."""
    for name in mkfat.WINDOWS_STRICT:
        path = WINDOWS_DIR / name
        check(f"{name} existe", path.is_file(), str(path))
        if not path.is_file():
            continue
        data = path.read_bytes()
        check(f"{name} es ASCII", all(b < 128 for b in data),
              "PowerShell lee los .ps1 sin BOM con la pagina ANSI del sistema")
        check(f"{name} usa CRLF", b"\r\n" in data and data.count(b"\n") == data.count(b"\r\n"))
        check(f"{name} esta en la unidad", name in names, "mkfat.py no lo incluye")


def check_server_files(names):
    """Todo lo que SERVIDOR.PS1 dice que sirve tiene que estar en la imagen."""
    text = read_text(WINDOWS_DIR / "SERVIDOR.PS1")
    served = re.findall(r"=\s@\('([A-Z0-9.]+)',", text)
    check("SERVIDOR.PS1 sirve algo", len(served) >= 4, str(served))
    for target in served:
        check(f"SURVE {target}", target in names, "no esta en la unidad FAT12")
    for path in ("/api/connect", "/api/cmd"):
        check(f"ruta {path}", path in text)
    check("perfil de navegador propio", "user-data-dir" in text)
    # El puente no puede fiarse de la primera linea que llega por el COM: la Due
    # imprime DBG kbd ... y puede quedar cola de un "go" caducado.
    check("el puente filtra la respuesta por comando",
          "function Read-Reply" in text and "Get-Expected" in text,
          "si se lee una sola linea, 'DBG kbd' o un 'pos' caducado rompen el ping")
    check("Try-Port usa el filtro", "Read-Reply $sp @('pong') 2500" in text)
    check("Serial-Command usa el filtro", "Read-Reply $script:serial" in text)
    check("Try-Port no confia en ReadLine del serie",
          "$sp.ReadLine()" not in text)
    check("sin comillas manuales en los argumentos del navegador",
          '--user-data-dir=`"' not in text,
          "Start-Process ya entrecomilla; anadir comillas rompe rutas con espacios")
    # Sonda cruda en vez de Invoke-WebRequest (depende del motor de IE y del
    # proxy del sistema: tarda segundos o falla sin internet).
    live = "\n".join(l for l in text.splitlines() if not l.strip().startswith("#"))
    check("sonda con TCP crudo", "System.Net.Sockets.TcpClient" in text and
          "Invoke-WebRequest" not in live,
          "Invoke-WebRequest depende del motor de IE y del proxy del sistema")
    check("cierra el servidor por inactividad", "TotalMinutes" in text)
    check("no abre otros puertos serie primero", "Find-AllComPorts" in text and
          "VID_2341&PID_003E" in text)


def check_stop_and_hidden():
    """El flujo de Windows tiene que poder pararse y no dejar ventana que cuidar."""
    ps = read_text(WINDOWS_DIR / "SERVIDOR.PS1")
    cmd = read_text(WINDOWS_DIR / "ABRIR.CMD")
    stop = WINDOWS_DIR / "PARAR.CMD"
    files = dict(mkfat.collect_files())
    check("PARAR.CMD existe", stop.is_file(), str(stop))
    check("PARAR.CMD esta en la unidad", "PARAR.CMD" in files)
    check("PARAR.CMD invoca SERVIDOR.PS1 -Stop", "-Stop" in read_text(stop) and
          "SERVIDOR.PS1" in read_text(stop))
    check("SERVIDOR.PS1 admite -Stop", "[switch]$Stop" in ps)
    check("SERVIDOR.PS1 guarda el pid", "ajedrez-due.pid" in ps)
    check("SERVIDOR.PS1 borra el pid al salir",
          "Remove-Item -LiteralPath $idPath" in ps)
    check("SERVIDOR.PS1 mide los tiempos de arranque", "Elapsed" in ps)
    check("ABRIR.CMD lanza PowerShell oculto", "-WindowStyle Hidden" in cmd,
          "sin ventana minimizada que el usuario pueda cerrar por error")
    check("ABRIR.CMD no manda mantener la ventana abierta",
          "NO la cierres" not in cmd)
    leeme = read_text(WINDOWS_DIR / "LEEME.TXT")
    check("LEEME no habla de ventana minimizada", "minimizada. NO la cierres" not in leeme)
    check("LEEME menciona PARAR.CMD", "PARAR.CMD" in leeme)
    check("el navegador abre con posicion fija", "--window-position" in ps)


def check_launcher():
    """ABRIR.CMD tiene que invocar PowerShell con una ruta absoluta y sin fiarse del PATH."""
    text = read_text(WINDOWS_DIR / "ABRIR.CMD")
    check("ABRIR.CMD llama a SERVIDOR.PS1", "SERVIDOR.PS1" in text)
    check("ABRIR.CMD usa la ruta de sistema de PowerShell",
          "WindowsPowerShell" in text and "%~dp0" in text)
    check("ABRIR.CMD no abre ventana de consola", re.search(r"start .*\"Ajedrez Due\" /min", text) is not None)
    check("ABRIR.CMD avisa si falta el servidor", "if not exist" in text and "pause" in text)


def check_command_whitelist_parity():
    """La lista blanca de Windows y la de Linux deben aceptar lo mismo."""
    ps = read_text(WINDOWS_DIR / "SERVIDOR.PS1")
    m = re.search(r"\$cmdPattern = '(.*)'", ps)
    check("SERVIDOR.PS1 tiene lista blanca", m is not None)
    if not m:
        return
    pattern = m.group(1)
    # PowerShell ancla con ^..\Z; se compara el patron desnudo con el de Python.
    py = read_text(ROOT / "web" / "linux" / "SERVIDOR.PY")
    py_block = py[py.index("CMD_RE = re.compile("):]
    py_body = "".join(re.findall(r'r"([^"]*)"', py_block.split(")\n")[0] + ")"))
    ps_core = pattern.strip("^$").rstrip("\\Z")
    for cmd in [
        "ping", "new", "go 1", "go 5", "legal e2", "move e2e4", "move e7e8q",
        "fen rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
    ]:
        check(f"windows acepta {cmd}", re.fullmatch(ps_core, cmd) is not None)
        check(f"linux acepta {cmd}", re.fullmatch(py_body, cmd) is not None)
    for cmd in ["", "kbd off", "go 6", "move e2e4x", "go 1\n", "ping\n", "new; rm -rf /"]:
        check(f"windows rechaza {cmd!r}", re.fullmatch(ps_core, cmd) is None)
        check(f"linux rechaza {cmd!r}", re.fullmatch(py_body, cmd) is None)


def check_firmware_matches_disk():
    """Lo que la Due teclea tiene que existir en la unidad y ser coherente."""
    ino = read_text(CHESS / "chess.ino")
    files = dict(mkfat.collect_files())
    for define in ("KBD_OPEN_URL", "KBD_OPEN_ALL"):
        m = re.search(r'#define %s "(.*)"' % define, ino)
        check(f"chess.ino define {define}", m is not None)
        if not m:
            continue
        win = m.group(1).encode().decode("unicode_escape")
        check("busca la letra de unidad en ABRIR.CMD", "ABRIR.CMD" in win,
              "el nombre del lanzador debe coincidir con el de la imagen FAT12")
        check("ABRIR.CMD esta en la unidad", "ABRIR.CMD" in files)
        check("el comando no usa @ (tecla inestable)", "@" not in win)
        check("el comando no usa digitos", not any(c.isdigit() for c in win),
              "en el layout espanol los digitos llevan Shift")
        check("kbd_test valida tecleabilidad y pasos", "kbd_can_type" in
          (ROOT / "tests" / "kbd_test.cpp").read_text(encoding="utf-8"),
          "es el test de C++ quien usa las tablas reales de kbd_core")
    # Autodeteccion de distribucion: la escalera kbdWin/kbdAny prueba la, us y es
    # en el mismo binario, y hay mando para fijarla a mano.
    check("chess.ino tiene escalera de layouts", "kbdWin[]" in ino and "kbdAny[]" in ino)
    check("el layout se pasa en tiempo de ejecucion",
          re.search(r"Kbd\.start\(t\.mode, t\.text, t\.layout\)", ino) is not None,
          "sin tercer argumento seguiria usando el layout de compilacion")
    for mando in ("kbd layout ", "kbd auto", "kbd retry"):
        check(f"consola admite {mando.strip()}", mando in ino)
    check("kbd info dice que layout se esta probando", "kbd guess" in ino)
    check("el plan lo construye kbd_core", "kbd_plan_build(" in ino and
          "uint8_t kbd_plan_build(" in read_text(ROOT / "chess" / "kbd_core.cpp"),
          "la rotacion y el deduplicado tienen que ser puro y testables")
    check("no hay layout duplicado en el plan", "KBD_PLAN_MAX" in ino)
    check("LEEME no manda reflashear por layout", "flashear" not in
          read_text(WINDOWS_DIR / "LEEME.TXT").lower(),
          "la escalera kbdWin/kbdAny ya prueba la/us/es en el mismo binario")
    # El primer intento tiene que ser mas corto que el barrido completo.
    a = re.search(r'#define KBD_OPEN_URL "(.*)"', ino)
    b = re.search(r'#define KBD_OPEN_ALL "(.*)"', ino)
    if a and b:
        check("el primer tecleado es mas corto que el barrido",
              len(a.group(1)) < len(b.group(1)), "se busca acelerar el caso comun")
    lm = re.search(r'#define KBD_LINUX_CMD "(.*)"', ino)
    check("chess.ino define el comando de Linux", lm is not None)
    if lm:
        lin = lm.group(1).encode().decode("unicode_escape")
        check("Linux usa $USER en lugar de *", "$USER" in lin and "*" not in lin,
              "el asterisco cambia de tecla segun la distribucion")
        check("ABRIR.SH esta en la unidad", "ABRIR.SH" in dict(mkfat.collect_files()))
        check("ABRIR.SH busca en /run/media y /media", "run/media" in lin and "/media/$USER" in lin)

    # Geometria SCSI coherente con el BPB de la imagen.
    core = read_text(CHESS / "msc_core.cpp")
    bpb = struct_bpb()
    geo = re.search(r"put_mode_pages\(scratch \+ 12[^)]*?(\d+),\s*(\d+),", core, re.S)
    check("MODE SENSE usa la geometria del BPB", geo is not None)
    if geo:
        heads, sectors = int(geo.group(1)), int(geo.group(2))
        check("cabezales coincidentes", heads == bpb["heads"], f"{heads} vs {bpb['heads']}")
        check("sectores por pista coincidentes", sectors == bpb["sectors"],
              f"{sectors} vs {bpb['sectors']}")
    check("REPORT LUNS anuncia una LUN", re.search(r"put_be32\(scratch \+ 4, 1\)", core) is not None)
    check("el CSW se manda tras la fase de datos", "msc_make_csw" in read_text(CHESS / "msc.cpp"))
    transport = read_text(CHESS / "msc.cpp")
    check("la fase de datos cierra con ZLP", "plan.zlp" in transport and "msc_plan_in" in transport,
          "sin paquete de tamano cero Windows no da por terminada la lectura")
    check("el envio bulk tiene limite de espera", "MSC_SEND_TIMEOUT_MS" in transport)


def struct_bpb():
    image = mkfat.build_fat12(mkfat.collect_files())
    import struct
    boot = image[: mkfat.SECTOR]
    _, _, _, _, _, _, _, _, sectors, heads = struct.unpack_from("<HBHBHHBHHH", boot, 11)
    return {"sectors": sectors, "heads": heads}


def main():
    names = dict(mkfat.collect_files()).keys()
    check_windows_files(names)
    check_server_files(names)
    check_launcher()
    check_stop_and_hidden()
    check_command_whitelist_parity()
    check_firmware_matches_disk()
    if fails:
        for f in fails:
            print("FALLO", f)
        print(f"Windows: {len(fails)} problemas")
        return 1
    print("Windows OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
