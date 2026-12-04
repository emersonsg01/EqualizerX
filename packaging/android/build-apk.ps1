<#
.SYNOPSIS
  Builds the Tesseract Equalizer Android app (phone, tablet, Android TV and Fire TV) as a signed APK.

.DESCRIPTION
  1. Points Gradle at the Android SDK (local.properties).
  2. On first use, creates the release signing key in android\keystore\ (with a random
     password saved in android\keystore.properties). KEEP BOTH: updates of the app must be
     signed with the same key. Neither file goes to git.
  3. gradlew assembleRelease, then copies the APK to dist\.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File packaging\android\build-apk.ps1 -Sdk F:\Android\Sdk
#>
param(
    [string]$Sdk = $(if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { "F:\Android\Sdk" }),
    [string]$JavaHome = $env:JAVA_HOME
)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$android = "$root\android"
if (-not (Test-Path "$Sdk\platforms")) { throw "Android SDK nao encontrado em $Sdk (use -Sdk)." }
if (-not $JavaHome) { throw "Defina JAVA_HOME (JDK 17 ou mais novo)." }
$env:JAVA_HOME = $JavaHome
$env:ANDROID_HOME = $Sdk

$match = Select-String -Path "$root\CMakeLists.txt" -Pattern 'VERSION\s+(\d+\.\d+\.\d+)' | Select-Object -First 1
$version = $match.Matches[0].Groups[1].Value

Set-Content "$android\local.properties" ("sdk.dir=" + ($Sdk -replace '\\', '/')) -Encoding ascii

# Release signing key (created once).
$props = "$android\keystore.properties"
if (-not (Test-Path $props)) {
    Write-Host "==> Criando a chave de assinatura (android\keystore\equalizerx-release.jks)" -ForegroundColor Cyan
    New-Item -ItemType Directory -Force "$android\keystore" | Out-Null
    $bytes = New-Object byte[] 24
    [System.Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($bytes)
    $password = [Convert]::ToBase64String($bytes) -replace '[^A-Za-z0-9]', ''
    & "$JavaHome\bin\keytool.exe" -genkeypair -keystore "$android\keystore\equalizerx-release.jks" `
        -alias equalizerx -keyalg RSA -keysize 3072 -validity 10000 `
        -storepass $password -keypass $password `
        -dname "CN=EqualizerX, O=Tesseract Studio, C=BR" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Falha ao criar a chave" }
    @("storeFile=keystore/equalizerx-release.jks", "storePassword=$password", "keyAlias=equalizerx",
      "keyPassword=$password") | Set-Content $props -Encoding ascii
}

Write-Host "==> Tesseract Equalizer $version para Android: gradle assembleRelease" -ForegroundColor Cyan
Push-Location $android
try {
    & .\gradlew.bat --no-daemon assembleRelease
    if ($LASTEXITCODE -ne 0) { throw "Falha no build Android" }
} finally { Pop-Location }

$apk = "$android\app\build\outputs\apk\release\app-release.apk"
New-Item -ItemType Directory -Force "$root\dist" | Out-Null
$out = "$root\dist\TesseractEqualizer-$version-android.apk"
Copy-Item $apk $out -Force
Write-Host ("==> Pronto: {0} ({1:N1} MB)" -f $out, ((Get-Item $out).Length / 1MB)) -ForegroundColor Green
