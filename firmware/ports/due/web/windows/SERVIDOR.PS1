# Servidor local del tablero de ajedrez (unidad AJEDREZ de la Arduino Due).
# Solo bucle: PowerShell 5.1 + .NET estandar, sin instalar nada y sin internet.
# Sirve la web que esta en la raiz de la unidad y hace de puente HTTP <-> serie
# para que el tablero se conecte solo.
#
# ASCII puro a proposito: Windows PowerShell lee los .ps1 sin BOM con la
# pagina de codigo del sistema, y un acento mal interpretado puede romper el
# parseo del script. Los mensajes que ve el usuario van sin tildes.
param([int]$Port = 8123, [switch]$Stop)

$ErrorActionPreference = 'Stop'
$idPath = Join-Path $env:TEMP 'ajedrez-due.pid'
$t0 = Get-Date
function Elapsed() { return [int](((Get-Date) - $t0).TotalMilliseconds) }

# PARAR.CMD llama aqui: cierra el servidor que dejo ABRIR.CMD. Primero por el
# archivo de pid y, si falta, por la linea de mando (una reconexion de la placa
# puede haber dejado mas de una instancia con el COM ocupado).
if ($Stop) {
  $muertos = 0
  try {
    if (Test-Path -LiteralPath $idPath) {
      $otro = (Get-Content -LiteralPath $idPath -First 1).Split(' ')[0]
      if ($otro -match '^\d+$') {
        Stop-Process -Id ([int]$otro) -Force -ErrorAction SilentlyContinue
        $muertos++
      }
      Remove-Item -LiteralPath $idPath -Force -ErrorAction SilentlyContinue
    }
  } catch { }
  try {
    Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" -ErrorAction SilentlyContinue |
      Where-Object { $_.CommandLine -like '*SERVIDOR.PS1*' -and $_.ProcessId -ne $PID } |
      ForEach-Object {
        Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue
        $muertos++
      }
  } catch { }
  Write-Output "detenidos $muertos"
  exit 0
}
$root = $PSScriptRoot
if (-not $root) { $root = Split-Path -Parent $MyInvocation.MyCommand.Definition }

$logPath = Join-Path $env:TEMP 'ajedrez-due.log'
function Write-Log([string]$msg) {
  try {
    Add-Content -LiteralPath $logPath -Value ("{0} {1}" -f (Get-Date -Format 'HH:mm:ss'), $msg) -Encoding ASCII
  } catch { }
}

# Nombre en la unidad (8.3, todo en la raiz) y tipo MIME.
$files = @{
  '/'            = @('INDEX.HTM', 'text/html; charset=utf-8')
  '/index.html'  = @('INDEX.HTM', 'text/html; charset=utf-8')
  '/favicon.ico' = @('ICON.SVG', 'image/svg+xml')
  '/app.js'      = @('APP.JS', 'application/javascript; charset=utf-8')
  '/style.css'   = @('STYLE.CSS', 'text/css; charset=utf-8')
  '/icon.svg'    = @('ICON.SVG', 'image/svg+xml')
  '/leeme.txt'   = @('LEEME.TXT', 'text/plain; charset=utf-8')
}

# Comandos que acepta la Due. Cualquier otra cosa se rechaza: el puerto escucha
# en 127.0.0.1 y no se quiere un proxy abierto hacia el puerto serie.
$cmdPattern = '^(ping|new|go [1-5]|legal [a-h][1-8]|move [a-h][1-8][a-h][1-8][qrbn]?|fen [rnbqkpRNBQKP1-8/]+ [wb] (?:-|[KQkq]{1,4}) (?:[a-h][1-8]|-) [0-9]{1,3} [0-9]{1,3})\Z'

function Find-First([string[]]$paths) {
  foreach ($p in $paths) {
    if ($p -and (Test-Path -LiteralPath $p -ErrorAction SilentlyContinue)) { return $p }
  }
  return $null
}

function Open-Board([string]$url) {
  $pf = $env:ProgramFiles
  $pf86 = [Environment]::GetEnvironmentVariable('ProgramFiles(x86)')
  if (-not $pf86) { $pf86 = $pf }
  $local = $env:LOCALAPPDATA
  $edge = Find-First @(
    (Join-Path $pf86 'Microsoft\Edge\Application\msedge.exe'),
    (Join-Path $pf 'Microsoft\Edge\Application\msedge.exe')
  )
  $chrome = Find-First @(
    (Join-Path $pf 'Google\Chrome\Application\chrome.exe'),
    (Join-Path $pf86 'Google\Chrome\Application\chrome.exe'),
    (Join-Path $local 'Google\Chrome\Application\chrome.exe')
  )
  if ($edge) {
    $browser = $edge
    $profileDir = Join-Path $local 'AjedrezDue\Edge'
  } elseif ($chrome) {
    $browser = $chrome
    $profileDir = Join-Path $local 'AjedrezDue\Chrome'
  } else {
    # Sin Edge ni Chrome: navegador por defecto, en pestana normal.
    Start-Process $url
    return
  }
  try { New-Item -ItemType Directory -Force -Path $profileDir | Out-Null } catch { }
  # Start-Process entrecomilla solo los argumentos con espacios: no meter
  # comillas a mano, o un perfil en C:\Users\Nombre Apellido\... se corta.
  $browserArgs = @(
    "--app=$url",
    "--user-data-dir=$profileDir",
    '--no-first-run',
    '--no-default-browser-check',
    '--disable-session-crashed-bubble',
    '--window-size=1120,840',
    '--window-position=48,48'
  )
  try {
    Start-Process -FilePath $browser -ArgumentList $browserArgs | Out-Null
  } catch {
    Write-Log "browser fallo: $($_.Exception.Message)"
    try { Start-Process $url } catch { }
  }
}

function Send-Response($stream, [string]$status, [string]$type, [byte[]]$body) {
  $head = "HTTP/1.1 $status`r`nContent-Type: $type`r`nContent-Length: $($body.Length)`r`nCache-Control: no-store`r`nConnection: close`r`n`r`n"
  $hb = [System.Text.Encoding]::ASCII.GetBytes($head)
  $stream.Write($hb, 0, $hb.Length)
  if ($body.Length -gt 0) { $stream.Write($body, 0, $body.Length) }
  $stream.Flush()
}

function Send-Text($stream, [string]$status, [string]$text) {
  Send-Response $stream $status 'text/plain; charset=utf-8' ([System.Text.Encoding]::UTF8.GetBytes($text))
}

$serial = $null

function Close-Serial {
  if ($script:serial) {
    try { $script:serial.Close() } catch { }
    $script:serial = $null
  }
}

# El USB nativo de la Due es 2341:003e. Si WMI lo ve, la busqueda se limita a
# ese puerto: abrir otros puertos serie manda DTR y puede resetear otras placas
# conectadas (un Arduino UNO se reinicia al tocar su puerto).
function Find-ComPorts {
  $ports = New-Object System.Collections.Generic.List[string]
  try {
    $devs = Get-CimInstance Win32_PnPEntity -ErrorAction Stop |
      Where-Object { $_.PNPDeviceID -like 'USB\VID_2341&PID_003E*' }
    foreach ($dev in $devs) {
      if ($dev.Name -match '\((COM\d+)\)') {
        if (-not $ports.Contains($Matches[1])) { $ports.Add($Matches[1]) }
      }
    }
  } catch {
    Write-Log "wmi no disponible"
  }
  return $ports
}

function Find-AllComPorts {
  $ports = New-Object System.Collections.Generic.List[string]
  try {
    foreach ($n in [System.IO.Ports.SerialPort]::GetPortNames()) {
      if (-not $ports.Contains($n)) { $ports.Add($n) }
    }
  } catch { }
  return $ports
}

# Que primera palabra tiene cada respuesta legitima del firmware. La Due manda
# lineas que no contestan a nada ("DBG kbd ..." al lanzar el tablero) y un "go"
# lento puede dejar caducada la cola de la peticion anterior: si se toma la
# primera linea que llega, el puente ve "pos ..." cuando pidio "pong" y descarta
# el puerto, que en Windows es quedarse sin tablero abierto.
function Get-Expected([string]$cmd) {
  $head = ($cmd.Trim() -split '\s+')[0]
  switch -Regex ($head) {
    '^ping$'  { return @('pong') }
    '^new$'   { return @('pos') }
    '^fen$'   { return @('pos') }
    '^legal$' { return @('moves') }
    '^move$'  { return @('ok', 'err') }
    '^go$'    { return @('best', 'err') }
    default   { return @('pong', 'pos', 'moves', 'best', 'ok', 'err') }
  }
}

function Read-Reply($sp, [string[]]$expect, [int]$ms) {
  $end = (Get-Date).AddMilliseconds($ms)
  $acum = ''
  $lineas = New-Object System.Collections.Generic.List[string]
  while ((Get-Date) -lt $end) {
    try { $acum += $sp.ReadExisting() } catch { return $null }
    while ($acum.Contains("`n")) {
      $i = $acum.IndexOf("`n")
      $lineas.Add($acum.Substring(0, $i).Trim())
      $acum = $acum.Substring($i + 1)
    }
    foreach ($l in $lineas) {
      if (-not $l) { continue }
      $head = ($l -split '\s+')[0]
      if ($expect -contains $head) { return $l }
    }
    Start-Sleep -Milliseconds 20
  }
  if ($acum.Trim()) {
    $l = $acum.Trim()
    if ($expect -contains (($l -split '\s+')[0])) { return $l }
  }
  return $null
}

function Try-Port([string]$com) {
  $sp = $null
  try {
    $sp = New-Object System.IO.Ports.SerialPort
    $sp.PortName = $com
    $sp.BaudRate = 115200
    $sp.Parity = [System.IO.Ports.Parity]::None
    $sp.DataBits = 8
    $sp.StopBits = [System.IO.Ports.StopBits]::One
    $sp.Handshake = [System.IO.Ports.Handshake]::None
    $sp.NewLine = "`n"
    $sp.ReadTimeout = 2000
    $sp.WriteTimeout = 3000
    $sp.DtrEnable = $true
    $sp.RtsEnable = $true
    $sp.Open()
    $sp.DiscardInBuffer()
    $sp.WriteLine('ping')
    if (Read-Reply $sp @('pong') 2500) {
      $sp.ReadTimeout = 20000
      return $sp
    }
    try { $sp.Close() } catch { }
  } catch {
    if ($sp) { try { $sp.Close() } catch { } }
  }
  return $null
}

function Ensure-Serial {
  if ($script:serial -and $script:serial.IsOpen) { return $true }
  Close-Serial
  $script:serial = $null
  $preferidos = Find-ComPorts
  for ($i = 0; $i -lt 12 -and -not $script:serial; $i++) {
    foreach ($com in $preferidos) {
      $sp = Try-Port $com
      if ($sp) { $script:serial = $sp; Write-Log "serial $com"; break }
    }
    if (-not $script:serial -and $i -ge 3) {
      # Sin coincidencia por VID/PID (WMI bloqueado o conversor distinto):
      # probar el resto de puertos, y tarde, para no molestar a otros dispositivos.
      foreach ($com in Find-AllComPorts) {
        if ($preferidos.Contains($com)) { continue }
        $sp = Try-Port $com
        if ($sp) { $script:serial = $sp; Write-Log "serial alternativa $com"; break }
      }
    }
    if (-not $script:serial) { Start-Sleep -Milliseconds 250 }
  }
  return $script:serial -ne $null
}

function Serial-Command([string]$cmd) {
  if (-not (Ensure-Serial)) { return $null }
  try {
    $script:serial.DiscardInBuffer()
    $script:serial.WriteLine($cmd)
    $esperada = Get-Expected $cmd
    # go 5 busca hasta 12 s; 20 s de margen para la respuesta.
    return Read-Reply $script:serial $esperada 20000
  } catch {
    Write-Log "serial perdido: $($_.Exception.Message)"
    Close-Serial
    return $null
  }
}

function Query-Param([string]$query, [string]$name) {
  foreach ($pair in $query.Split('&')) {
    $eq = $pair.IndexOf('=')
    if ($eq -ge 0 -and $pair.Substring(0, $eq) -eq $name) {
      return [Uri]::UnescapeDataString($pair.Substring($eq + 1))
    }
  }
  return $null
}

# Sonda cruda: Invoke-WebRequest pasa por el proxy del sistema y por el motor
# de IE, que en algunos PCs tarda segundos o falla sin internet.
function Test-Board([int]$p) {
  try {
    $cli = New-Object System.Net.Sockets.TcpClient
    $cli.ReceiveTimeout = 1500
    $cli.SendTimeout = 1500
    $cli.Connect([System.Net.IPAddress]::Loopback, $p)
    $ns = $cli.GetStream()
    $req = [System.Text.Encoding]::ASCII.GetBytes("GET / HTTP/1.1`r`nHost: 127.0.0.1`r`nConnection: close`r`n`r`n")
    $ns.Write($req, 0, $req.Length)
    $buf = New-Object byte[] 4096
    $txt = ''
    $end = (Get-Date).AddSeconds(2)
    while ((Get-Date) -lt $end) {
      if ($ns.DataAvailable) {
        $n = $ns.Read($buf, 0, $buf.Length)
        if ($n -le 0) { break }
        $txt += [System.Text.Encoding]::ASCII.GetString($buf, 0, $n)
        if ($txt.Length -gt 600) { break }
      } else { Start-Sleep -Milliseconds 20 }
    }
    $cli.Close()
    return $txt.Contains('<title>Ajedrez Due</title>')
  } catch {
    return $false
  }
}

# Ya hay un tablero sirviendo (reconexion de la placa): no arrancar un segundo
# servidor, porque no podria abrir el COM que tiene ocupado el primero.
for ($p = $Port; $p -lt $Port + 8; $p++) {
  if (Test-Board $p) {
    Write-Log "tablero ya activo en $p"
    Open-Board "http://127.0.0.1:$p/"
    exit 0
  }
}

$listener = $null
for ($p = $Port; $p -lt $Port + 8; $p++) {
  try {
    $candidate = New-Object System.Net.Sockets.TcpListener([System.Net.IPAddress]::Loopback, $p)
    $candidate.Start()
    $listener = $candidate
    $Port = $p
    break
  } catch { }
}
if (-not $listener) {
  Write-Log "sin puerto libre"
  exit 1
}

$url = "http://127.0.0.1:$Port/"
try { Set-Content -LiteralPath $idPath -Value "$PID $Port" -Encoding ASCII } catch { }
Write-Log "sirviendo $url desde $root (arranque $(Elapsed) ms)"
Open-Board $url

$last = [DateTime]::UtcNow
$servida = $false
try {
  while ($true) {
    if (-not $listener.Pending()) {
      Start-Sleep -Milliseconds 40
      if ((([DateTime]::UtcNow) - $last).TotalMinutes -gt 60) {
        Write-Log "sin peticiones 60 min: salir"
        break
      }
      continue
    }
    $client = $listener.AcceptTcpClient()
    $last = [DateTime]::UtcNow
    try {
      $client.ReceiveTimeout = 4000
      $client.SendTimeout = 8000
      $stream = $client.GetStream()
      $reader = New-Object System.IO.StreamReader($stream, [System.Text.Encoding]::ASCII, $false, 1024, $true)
      $line = $reader.ReadLine()
      if (-not $line) { continue }
      while ($true) {
        $h = $reader.ReadLine()
        if (-not $h) { break }
      }
      if (-not $servida) {
        $servida = $true
        Write-Log "primera peticion a los $(Elapsed) ms"
      }
      $parts = $line.Split(' ')
      $target = if ($parts.Length -ge 2) { $parts[1] } else { '/' }
      $qpos = $target.IndexOf('?')
      $path = if ($qpos -ge 0) { $target.Substring(0, $qpos) } else { $target }
      $query = if ($qpos -ge 0) { $target.Substring($qpos + 1) } else { '' }
      $path = $path.ToLowerInvariant()

      if ($path -eq '/api/connect') {
        if ((Ensure-Serial) -and ((Serial-Command 'ping') -eq 'pong')) {
          Send-Text $stream '200 OK' 'ok'
        } else {
          Send-Text $stream '503 Service Unavailable' 'err sin_due'
        }
      } elseif ($path -eq '/api/cmd') {
        $cmd = Query-Param $query 'line'
        if (-not $cmd -or $cmd.Length -gt 200 -or $cmd -cnotmatch $cmdPattern) {
          Send-Text $stream '400 Bad Request' 'err comando'
        } else {
          $reply = Serial-Command $cmd
          if ($null -eq $reply) {
            Send-Text $stream '503 Service Unavailable' 'err sin_due'
          } else {
            Send-Text $stream '200 OK' $reply
          }
        }
      } elseif ($files.ContainsKey($path)) {
        $entry = $files[$path]
        $full = Join-Path $root $entry[0]
        try {
          $body = [System.IO.File]::ReadAllBytes($full)
          Send-Response $stream '200 OK' $entry[1] $body
        } catch {
          Write-Log "falta $($entry[0])"
          Send-Text $stream '404 Not Found' '404'
        }
      } else {
        Send-Text $stream '404 Not Found' '404'
      }
    } catch {
      # El navegador corta la conexion a mitad de peticion: es normal.
    } finally {
      try { $client.Close() } catch { }
    }
  }
} finally {
  Close-Serial
  try { $listener.Stop() } catch { }
  try { Remove-Item -LiteralPath $idPath -Force -ErrorAction SilentlyContinue } catch { }
}
