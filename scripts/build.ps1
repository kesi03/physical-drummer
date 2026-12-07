# Build Physical Drummer from Windows. The vendored SDK's build.sh expects
# python3; on Windows that name can be a Microsoft Store alias, so point it at
# the real python.exe. The script then adds licences and the cheat sheet.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$shimDir = Join-Path $root 'tools\shim'
$shim = Join-Path $shimDir 'python3.exe'

$python = (Get-Command python -ErrorAction SilentlyContinue).Source
if (-not $python) {
  throw 'python was not found on PATH. Install Python 3 first.'
}
$sh = (Get-Command sh -ErrorAction SilentlyContinue).Source
if (-not $sh) {
  throw 'sh was not found on PATH. Install Git for Windows or MSYS2 first.'
}
$zig = (Get-Command zig -ErrorAction SilentlyContinue).Source
if (-not $zig) {
  throw 'zig was not found on PATH. Install Zig 0.13.0 first.'
}

# the firmware id is the folder under firmware/ that carries a firmware.json
$fwRoot = Join-Path $root 'firmware'
$fwDir = Get-ChildItem -Path $fwRoot -Directory -ErrorAction SilentlyContinue |
  Where-Object { Test-Path (Join-Path $_.FullName 'firmware.json') } |
  Select-Object -First 1
if (-not $fwDir) { throw "no firmware folder with firmware.json under $fwRoot" }
$fid = $fwDir.Name
$firmwareRel = "firmware/$fid"

$icon = Join-Path $fwDir.FullName 'icon.png'
if (-not (Test-Path $icon)) {
  & $python (Join-Path $root 'tools\make_icon.py')
  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

New-Item -ItemType Directory -Force $shimDir | Out-Null
Copy-Item $python $shim -Force

$env:PATH = "$shimDir;$env:PATH"
$env:ZIG = $zig
Push-Location (Join-Path $root 'sdk')
try {
  sh tools/build.sh "../$firmwareRel"
  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} finally {
  Pop-Location
}
& $python (Join-Path $root 'scripts\package.py') $fid
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
