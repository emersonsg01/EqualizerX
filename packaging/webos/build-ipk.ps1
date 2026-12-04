<#
.SYNOPSIS
  Packages the Tesseract Equalizer app for LG webOS TVs (.ipk).

.DESCRIPTION
  Uses ares-package from the LG webOS CLI (npm package @webos-tools/cli). If it is
  not on the PATH, pass -AresDir (folder with ares-package.cmd), e.g. the local
  install F:\Tools\webos-cli\node_modules\.bin.

  Install on a TV in Developer Mode:
    ares-setup-device          (add the TV: IP + passphrase from the Developer Mode app)
    ares-install -d <tv> dist\TesseractEqualizer-<version>-webos.ipk
    ares-launch  -d <tv> studio.tesseract.equalizerx

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File packaging\webos\build-ipk.ps1 -AresDir F:\Tools\webos-cli\node_modules\.bin
#>
param([string]$AresDir = "")
$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$package = if ($AresDir) { Join-Path $AresDir "ares-package.cmd" } else { "ares-package" }

$app = Get-Content "$root\webos\appinfo.json" -Raw | ConvertFrom-Json
$out = "$root\build\webos"
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
New-Item -ItemType Directory -Force $out | Out-Null

Write-Host "==> Tesseract Equalizer $($app.version) para webOS: ares-package" -ForegroundColor Cyan
& $package "$root\webos" -o $out --no-minify
if ($LASTEXITCODE -ne 0) { throw "Falha no ares-package" }

$ipk = Get-ChildItem $out -Filter *.ipk | Select-Object -First 1
New-Item -ItemType Directory -Force "$root\dist" | Out-Null
$dest = "$root\dist\TesseractEqualizer-$($app.version)-webos.ipk"
Copy-Item $ipk.FullName $dest -Force
Write-Host ("==> Pronto: {0} ({1:N2} MB)" -f $dest, ((Get-Item $dest).Length / 1MB)) -ForegroundColor Green
