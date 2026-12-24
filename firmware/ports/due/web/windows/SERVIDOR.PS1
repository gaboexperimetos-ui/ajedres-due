param([int]$Port = 8123)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
if (-not $root) { $root = Split-Path -Parent $MyInvocation.MyCommand.Definition }

$files = @{
  '/'            = @('INDEX.HTM', 'text/html; charset=utf-8')
  '/index.html'  = @('INDEX.HTM', 'text/html; charset=utf-8')
  '/favicon.ico' = @('ICON.SVG', 'image/svg+xml')
  '/app.js'      = @('APP.JS', 'application/javascript; charset=utf-8')
  '/style.css'   = @('STYLE.CSS', 'text/css; charset=utf-8')
  '/icon.svg'    = @('ICON.SVG', 'image/svg+xml')
}

function Find-First([string[]]$paths) {
  foreach ($p in $paths) {
    if ($p -and (Test-Path -LiteralPath $p)) { return $p }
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
    Start-Process $url
    return
  }
  $browserArgs = @(
    "--app=$url",
    "--user-data-dir=`"$profileDir`"",
    '--no-first-run',
    '--no-default-browser-check',
    '--window-size=1120,840'
  )
  Start-Process -FilePath $browser -ArgumentList $browserArgs
}

function Send-Response($stream, [string]$status, [string]$type, [byte[]]$body) {
  $head = "HTTP/1.1 $status`r`nContent-Type: $type`r`nContent-Length: $($body.Length)`r`nCache-Control: no-store`r`nConnection: close`r`n`r`n"
  $hb = [System.Text.Encoding]::ASCII.GetBytes($head)
  $stream.Write($hb, 0, $hb.Length)
  if ($body.Length -gt 0) { $stream.Write($body, 0, $body.Length) }
  $stream.Flush()
}

$serial = $null
function Close-Serial {
  if ($script:serial) {
    try { $script:serial.Close() } catch { }
    $script:serial = $null
  }
}

function Find-ComPorts {
  $ports = New-Object System.Collections.Generic.List[string]
  try {
    $dev = Get-CimInstance Win32_PnPEntity -ErrorAction Stop |
      Where-Object { $_.PNPDeviceID -like 'USB\VID_2341&PID_003E*' -and $_.Name -match '\((COM\d+)\)' } |
      Select-Object -First 1
    if ($dev -and $dev.Name -match '\((COM\d+)\)') { $ports.Add($Matches[1]) }
  } catch { }
  foreach ($n in [System.IO.Ports.SerialPort]::GetPortNames()) {
    if (-not $ports.Contains($n)) { $ports.Add($n) }
  }
  return $ports
}

function Try-Port([string]$com) {
  try {
    $sp = New-Object System.IO.Ports.SerialPort
    $sp.PortName = $com
    $sp.BaudRate = 115200
    $sp.Parity = [System.IO.Ports.Parity]::None
    $sp.DataBits = 8
    $sp.StopBits = [System.IO.Ports.StopBits]::One
    $sp.Handshake = [System.IO.Ports.Handshake]::None
    $sp.NewLine = "`n"
    $sp.ReadTimeout = 1500
    $sp.WriteTimeout = 2000
    $sp.DtrEnable = $true
    $sp.Open()
    $sp.DiscardInBuffer()
    $sp.WriteLine('ping')
    $line = $sp.ReadLine()
    if ($line -and $line.Trim() -eq 'pong') {
      $sp.ReadTimeout = 15000
      $sp.DiscardInBuffer()
      return $sp
    }
    $sp.Close()
  } catch { try { $sp.Close() } catch { } }
  return $null
}

function Ensure-Serial {
  if ($script:serial -and $script:serial.IsOpen) { return $true }
  Close-Serial
  $script:serial = $null
  for ($i = 0; $i -lt 20 -and -not $script:serial; $i++) {
    foreach ($com in Find-ComPorts) {
      $sp = Try-Port $com
      if ($sp) { $script:serial = $sp; break }
    }
    if (-not $script:serial) { Start-Sleep -Milliseconds 300 }
  }
  return $script:serial -ne $null
}

function Serial-Command([string]$cmd) {
  if (-not (Ensure-Serial)) { return $null }
  try {
    $script:serial.DiscardInBuffer()
    $script:serial.WriteLine($cmd)
    $line = $script:serial.ReadLine()
    if ($null -eq $line) { return $null }
    return $line.Trim()
  } catch {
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

function Test-Board([int]$p) {
  try {
    $r = Invoke-WebRequest -UseBasicParsing -Uri "http://127.0.0.1:$p/" -TimeoutSec 2
    return $r.Content.Contains('<title>Ajedrez Due</title>')
  } catch {
    return $false
  }
}

# Si ya hay un tablero sirviendo (reconexion de la placa), no arrancar otro:
# el segundo proceso no podria abrir el COM que el primero tiene ocupado.
for ($p = $Port; $p -lt $Port + 8; $p++) {
  if (Test-Board $p) {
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
  } catch {
  }
}
if (-not $listener) { exit 1 }
$url = "http://127.0.0.1:$Port/"
Open-Board $url

$last = [DateTime]::UtcNow
try {
  while ($true) {
    if (-not $listener.Pending()) {
      Start-Sleep -Milliseconds 50
      if ((([DateTime]::UtcNow) - $last).TotalMinutes -gt 60) { break }
      continue
    }
    $client = $listener.AcceptTcpClient()
    $last = [DateTime]::UtcNow
    try {
      $client.ReceiveTimeout = 3000
      $client.SendTimeout = 5000
      $stream = $client.GetStream()
      $reader = New-Object System.IO.StreamReader($stream, [System.Text.Encoding]::ASCII, $false, 1024, $true)
      $line = $reader.ReadLine()
      if (-not $line) { continue }
      while ($true) {
        $h = $reader.ReadLine()
        if (-not $h) { break }
      }
      $parts = $line.Split(' ')
      $target = if ($parts.Length -ge 2) { $parts[1] } else { '/' }
      $qpos = $target.IndexOf('?')
      $path = if ($qpos -ge 0) { $target.Substring(0, $qpos) } else { $target }
      $query = if ($qpos -ge 0) { $target.Substring($qpos + 1) } else { '' }
      $path = $path.ToLowerInvariant()

      if ($path -eq '/api/connect') {
        if ((Ensure-Serial) -and ((Serial-Command 'ping') -eq 'pong')) {
          Send-Response $stream '200 OK' 'text/plain' ([System.Text.Encoding]::ASCII.GetBytes('ok'))
        } else {
          Send-Response $stream '503 Service Unavailable' 'text/plain' ([System.Text.Encoding]::ASCII.GetBytes('err sin_due'))
        }
      } elseif ($path -eq '/api/cmd') {
        $cmd = Query-Param $query 'line'
        $okCmd = $cmd -cmatch '^(ping|new|go [1-5]|legal [a-h][1-8]|move [a-h][1-8][a-h][1-8][qrbn]?|fen [rnbqkpRNBQKP1-8/]+ [wb] (?:-|[KQkq]{1,4}) (?:[a-h][1-8]|-) [0-9]{1,3} [0-9]{1,3})$'
        if (-not $cmd -or $cmd.Length -gt 200 -or -not $okCmd) {
          Send-Response $stream '400 Bad Request' 'text/plain' ([System.Text.Encoding]::ASCII.GetBytes('err comando'))
        } else {
          $reply = Serial-Command $cmd
          if ($null -eq $reply) {
            Send-Response $stream '503 Service Unavailable' 'text/plain' ([System.Text.Encoding]::ASCII.GetBytes('err sin_due'))
          } else {
            Send-Response $stream '200 OK' 'text/plain' ([System.Text.Encoding]::ASCII.GetBytes($reply))
          }
        }
      } elseif ($files.ContainsKey($path)) {
        $entry = $files[$path]
        $full = Join-Path $root $entry[0]
        $body = [System.IO.File]::ReadAllBytes($full)
        Send-Response $stream '200 OK' $entry[1] $body
      } else {
        $body = [System.Text.Encoding]::ASCII.GetBytes("404")
        Send-Response $stream '404 Not Found' 'text/plain' $body
      }
    } catch {
    } finally {
      $client.Close()
    }
  }
} finally {
  Close-Serial
  $listener.Stop()
}
