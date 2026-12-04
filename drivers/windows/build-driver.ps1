<#
.SYNOPSIS
  Builds the EqualizerX virtual audio driver (x64, Release) and test-signs it.

.DESCRIPTION
  Requires Visual Studio 2022 with the "Windows Driver Kit" component and the WDK
  10.0.26100. Output (sys + inf + cat + test certificate) goes to dist\driver.

  The test certificate is created by the WDK ("WDKTestCert <user>"). Windows only
  loads drivers signed with it when test signing is enabled (install-driver.ps1).
  Public distribution needs an EV certificate and Microsoft attestation signing.
#>
$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$solution = "$PSScriptRoot\EqualizerXAudio\SimpleAudioSample.sln"
$dist = "$root\dist\driver"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\amd64\MSBuild.exe" | Select-Object -First 1
if (-not $msbuild) { throw "MSBuild nao encontrado" }

Write-Host "==> Compilando o driver EqualizerX (Release x64, TestSign)" -ForegroundColor Cyan
# /nodeReuse:false: no resident MSBuild nodes left behind (they block VS updates)
& $msbuild $solution /m /nodeReuse:false /nologo /v:minimal /p:Configuration=Release /p:Platform=x64 /p:SignMode=TestSign
if ($LASTEXITCODE -ne 0) { throw "Falha ao compilar o driver" }

$package = Get-ChildItem "$PSScriptRoot\EqualizerXAudio" -Recurse -Directory -Filter "package" |
    Where-Object { Test-Path (Join-Path $_.FullName "EqualizerXAudio.inf") } | Select-Object -First 1
if (-not $package) { throw "Pacote do driver nao encontrado apos o build" }

if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
New-Item -ItemType Directory -Force $dist | Out-Null
Copy-Item "$($package.FullName)\*" $dist
$cer = Get-ChildItem "$PSScriptRoot\EqualizerXAudio" -Recurse -Filter "*.cer" | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($cer) { Copy-Item $cer.FullName "$dist\EqualizerXTest.cer" }
Copy-Item "$PSScriptRoot\install-driver.ps1" $dist

Write-Host "==> Pronto em $dist" -ForegroundColor Green
Get-ChildItem $dist | Select-Object Name, Length | Format-Table -AutoSize
