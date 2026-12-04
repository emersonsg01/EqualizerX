<#
.SYNOPSIS
  Builds the Tesseract Equalizer Windows installer.

.DESCRIPTION
  1. Configures and builds the Release preset with MSVC and Qt.
  2. Installs into build/windows-release/stage (Qt runtime deployed by CMake,
     MSVC runtime copied app-local).
  3. Compiles packaging/windows/TesseractEqualizer.iss with Inno Setup into dist/.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File packaging\windows\build-installer.ps1 -QtDir F:\Qt\6.8.3\msvc2022_64
#>
param(
    [string]$QtDir = $env:EQX_QT_DIR,
    [string]$InnoDir = "",
    [switch]$SkipBuild
)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..\..").Path

if (-not $QtDir) { throw "Informe -QtDir (ex.: F:\Qt\6.8.3\msvc2022_64) ou defina EQX_QT_DIR." }

# Version from the top-level CMakeLists.txt
$match = Select-String -Path "$root\CMakeLists.txt" -Pattern 'VERSION\s+(\d+\.\d+\.\d+)' | Select-Object -First 1
$version = $match.Matches[0].Groups[1].Value

# Inno Setup compiler
$candidates = @($InnoDir, "F:\Tools\InnoSetup6", "$env:LOCALAPPDATA\Programs\Inno Setup 6",
                "${env:ProgramFiles(x86)}\Inno Setup 6", "$env:ProgramFiles\Inno Setup 6") | Where-Object { $_ }
$iscc = $candidates | ForEach-Object { Join-Path $_ "ISCC.exe" } | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw "ISCC.exe (Inno Setup 6) nao encontrado. Use -InnoDir." }

$build = "$root\build\windows-release"
$stage = "$build\stage"
$dist = "$root\dist"

if (-not $SkipBuild) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $vcvars = "$vs\VC\Auxiliary\Build\vcvars64.bat"
    Write-Host "==> Tesseract Equalizer ${version}: build Release" -ForegroundColor Cyan
    $cmd = "`"$vcvars`" >nul && cd /d `"$root`" && " +
           "cmake --preset windows-release -DCMAKE_PREFIX_PATH=`"$QtDir`" -DEQX_BUILD_TESTS=OFF && " +
           "cmake --build --preset windows-release"
    cmd /c $cmd
    if ($LASTEXITCODE -ne 0) { throw "Falha no build" }

    Write-Host "==> Instalando em $stage" -ForegroundColor Cyan
    if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
    cmd /c "`"$vcvars`" >nul && cmake --install `"$build`" --prefix `"$stage`""
    if ($LASTEXITCODE -ne 0) { throw "Falha no cmake --install" }
}

Write-Host "==> Gerando o instalador" -ForegroundColor Cyan
New-Item -ItemType Directory -Force $dist | Out-Null
& $iscc /Q "/DAppVersion=$version" "/DSourceDir=$stage" "/DOutputDir=$dist" `
    "/DIconFile=$root\resources\icons\tesseract_equalizer.ico" "$root\packaging\windows\TesseractEqualizer.iss"
if ($LASTEXITCODE -ne 0) { throw "Falha no Inno Setup" }

$setup = Get-Item "$dist\TesseractEqualizer-$version-windows-x64-setup.exe"
Write-Host ("==> Pronto: {0} ({1:N1} MB)" -f $setup.FullName, ($setup.Length / 1MB)) -ForegroundColor Green
