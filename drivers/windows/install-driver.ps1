<#
.SYNOPSIS
  Installs (or removes) the EqualizerX virtual audio device. Run as administrator.

.DESCRIPTION
  1. Checks that Windows test signing is on (offers to turn it on; needs a restart).
  2. Trusts the EqualizerX test certificate (Root + TrustedPublisher stores).
  3. Creates the device ROOT\EqualizerXAudio with the driver in this folder.

  After installing, "Alto-falantes (EqualizerX)" appears in the Windows sound
  settings. Select it as the output, then route it in EqualizerX
  (Roteamento > loopback "EqualizerX").

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File install-driver.ps1
  powershell -ExecutionPolicy Bypass -File install-driver.ps1 -Uninstall
#>
#Requires -RunAsAdministrator
param([switch]$Uninstall)
$ErrorActionPreference = "Stop"
$here = $PSScriptRoot
$hardwareId = "ROOT\EqualizerXAudio"

function Find-Devcon {
    $local = Join-Path $here "devcon.exe"
    if (Test-Path $local) { return $local }
    $wdk = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\Tools" -Recurse -Filter devcon.exe -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '\\x64\\' } | Select-Object -First 1
    if ($wdk) { return $wdk.FullName }
    throw "devcon.exe nao encontrado (instale o WDK ou copie devcon.exe para esta pasta)"
}

function Test-TestSigning { [bool]((bcdedit /enum '{current}') -match 'testsigning\s+Yes') }

$devcon = Find-Devcon

if ($Uninstall) {
    Write-Host "==> Removendo o dispositivo EqualizerX" -ForegroundColor Cyan
    & $devcon remove $hardwareId | Out-Host
    $drivers = pnputil /enum-drivers | Out-String
    foreach ($block in ($drivers -split "(\r?\n){2,}")) {
        if ($block -match 'equalizerxaudio\.inf' -and $block -match '(oem\d+\.inf)') {
            pnputil /delete-driver $Matches[1] /uninstall /force | Out-Host
        }
    }
    Write-Host "==> EqualizerX removido." -ForegroundColor Green
    return
}

if (-not (Test-TestSigning)) {
    Write-Host ""
    Write-Host "O modo de teste de drivers do Windows esta DESLIGADO." -ForegroundColor Yellow
    Write-Host "O driver EqualizerX ainda e assinado so com certificado de teste; o Windows so o carrega"
    Write-Host "com esse modo ligado (aparece a marca 'Modo de Teste' no canto da tela)."
    Write-Host "Se o Secure Boot estiver ligado, o Windows recusa: desligue-o no BIOS/UEFI antes."
    $answer = Read-Host "Ligar o modo de teste agora? (S/N)"
    if ($answer -notmatch '^[sSyY]') { Write-Host "Nada foi alterado."; return }
    bcdedit /set testsigning on
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Nao foi possivel ligar o modo de teste (Secure Boot ligado?)." -ForegroundColor Red
        return
    }
    Write-Host "Modo de teste ligado. REINICIE o PC e rode este script de novo." -ForegroundColor Green
    return
}

$cer = Join-Path $here "EqualizerXTest.cer"
if (Test-Path $cer) {
    Write-Host "==> Confiando no certificado de teste do EqualizerX" -ForegroundColor Cyan
    certutil -f -addstore Root $cer | Out-Null
    certutil -f -addstore TrustedPublisher $cer | Out-Null
}

$inf = Join-Path $here "EqualizerXAudio.inf"
$existing = & $devcon hwids $hardwareId | Out-String
if ($existing -match 'EqualizerXAudio') {
    Write-Host "==> Atualizando o driver EqualizerX" -ForegroundColor Cyan
    & $devcon update $inf $hardwareId | Out-Host
} else {
    Write-Host "==> Instalando o dispositivo EqualizerX" -ForegroundColor Cyan
    & $devcon install $inf $hardwareId | Out-Host
}
if ($LASTEXITCODE -ne 0) { throw "Falha ao instalar o driver (codigo $LASTEXITCODE)" }

Write-Host ""
Write-Host "Pronto! Abra Configuracoes > Sistema > Som e escolha 'Alto-falantes (EqualizerX)'." -ForegroundColor Green
