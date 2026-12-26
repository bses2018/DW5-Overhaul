# Builds our menu and the way back to Dynasty Warriors 5 into DW5E-Recomp, and tells Dynasty Warriors 5 where it is.
# Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
#   powershell -NoProfile -ExecutionPolicy Bypass -File install.ps1 -Port <DW5E-Recomp folder> [-Game <Dynasty Warriors 5 folder>] [-Undo]
# The port has to be installed already, by its own launcher, from the player's own disc. Exit code 0: done.
param([Parameter(Mandatory = $true)][string]$Port, [string]$Game = '', [switch]$Undo)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
function Stop-With([string]$why) { Write-Output "FAILED: $why"; exit 1 }
function Get-Sum([string]$file) { (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant() }

$Port = (Resolve-Path -LiteralPath $Port).ProviderPath.TrimEnd('\')
$data = Join-Path $Port 'dw5e-data'
$exe = Join-Path $data 'build\dw5e.exe'
$kept = Join-Path $data 'dw5_original'      # the port's own files, for -Undo and for later versions of ours
foreach ($need in 'build\dw5e.exe', 'build\build.ninja', 'game\files', 'tools\ninja.exe', 'tools\cmake\bin\cmake.exe', 'BUILD_ID') {
  if (-not (Test-Path -LiteralPath (Join-Path $data $need))) { Stop-With "$need is missing: install Empires with its own DW5E.exe first" }
}
if (Get-Process -Name dw5e -ErrorAction SilentlyContinue) { Stop-With 'Empires is running: close it first' }
$ini = ''
if ($Game) {
  $ini = Join-Path (Resolve-Path -LiteralPath $Game).ProviderPath 'dw5empires.ini'
  if (Test-Path -LiteralPath $ini) { Remove-Item -LiteralPath $ini }   # not ready until the end
}

# Only the version these changes were made for: every file is the original, or was replaced by us before.
$files = foreach ($line in Get-Content -LiteralPath (Join-Path $here 'originals.txt')) {
  if ($line -match '^([0-9a-f]{64}) (.+)$') { [pscustomobject]@{ Sum = $Matches[1]; Path = $Matches[2].Replace('/', '\') } }
}
# Files of ours that the port does not have at all: everything else under port, and src for its app\src.
$root = Join-Path $here 'port'
$added = @(foreach ($x in Get-ChildItem -LiteralPath $root -Recurse -File) {
  $rel = $x.FullName.Substring($root.Length + 1)
  if ($files.Path -notcontains $rel) { [pscustomobject]@{ From = $x.FullName; Path = $rel } }
}) + @(foreach ($x in Get-ChildItem -LiteralPath (Join-Path $here 'src') -File) { [pscustomobject]@{ From = $x.FullName; Path = "app\src\$($x.Name)" } })
foreach ($a in $added) {
  if ((Split-Path -Leaf $a.Path) -notlike 'dw5_*') { Stop-With "$($a.Path) is neither in originals.txt nor one of ours" }
}
foreach ($f in $files) {
  $now = Join-Path $data $f.Path; $old = Join-Path $kept $f.Path
  if (-not (Test-Path -LiteralPath $now)) { Stop-With "$($f.Path) is missing" }
  if ((Get-Sum $now) -eq $f.Sum) {
    New-Item -ItemType Directory -Force (Split-Path -Parent $old) | Out-Null
    Copy-Item -LiteralPath $now -Destination $old -Force
  } elseif (-not (Test-Path -LiteralPath $old) -or (Get-Sum $old) -ne $f.Sum) {
    Stop-With "$($f.Path) belongs to another version of DW5E-Recomp"
  }
}

function Restore-Port {
  foreach ($f in $files) { Copy-Item -LiteralPath (Join-Path $kept $f.Path) -Destination (Join-Path $data $f.Path) -Force; (Get-Item -LiteralPath (Join-Path $data $f.Path)).LastWriteTime = Get-Date }
  foreach ($a in $added) {
    $there = Join-Path $data $a.Path
    if (Test-Path -LiteralPath $there) { Remove-Item -LiteralPath $there }
  }
}
function Copy-Changed([string]$from, [string]$to) {   # a file that is the same keeps its date and is not compiled again
  if ((Test-Path -LiteralPath $to) -and (Get-Sum $from) -eq (Get-Sum $to)) { return }
  Copy-Item -LiteralPath $from -Destination $to -Force
  (Get-Item -LiteralPath $to).LastWriteTime = Get-Date
}
function Invoke-Build {
  $env:PATH = "$data\tools;$data\tools\cmake\bin;$data\tools\llvm-mingw\bin;$env:PATH"
  & "$data\tools\cmake\bin\cmake.exe" --build "$data\build" --target dw5e | ForEach-Object { Write-Output $_ }
  $script:built = $LASTEXITCODE
}

if ($Undo) {
  Restore-Port
  Invoke-Build
  if ($script:built -ne 0) { Stop-With 'the port could not be built again' }
  Remove-Item -LiteralPath $kept -Recurse
  Write-Output 'DONE: DW5E-Recomp is as it was'
  exit 0
}

foreach ($f in $files) { Copy-Changed (Join-Path $here "port\$($f.Path)") (Join-Path $data $f.Path) }
foreach ($a in $added) { Copy-Changed $a.From (Join-Path $data $a.Path) }
Invoke-Build
if ($script:built -ne 0) { Restore-Port; Stop-With 'the build ended with an error; the files of the port are the original ones again' }
if ($ini) {
  $version = (Get-Content -LiteralPath (Join-Path $data 'BUILD_ID') -TotalCount 1).Trim()
  $text = "[empires]`r`nfolder=$Port`r`nexe=dw5e-data\build\dw5e.exe`r`nversion=$version`r`nstatus=ready`r`n"
  [IO.File]::WriteAllText($ini, $text, (New-Object Text.UnicodeEncoding($false, $true)))
}
Write-Output 'DONE: Empires is ready'
exit 0
