param(
    [switch]$Install
)

$ErrorActionPreference = "Stop"

if (-not $env:JAVA_HOME -and (Test-Path "D:\Android\jdk-21")) {
    $env:JAVA_HOME = "D:\Android\jdk-21"
}
if (-not $env:ANDROID_HOME -and (Test-Path "D:\Android\Sdk")) {
    $env:ANDROID_HOME = "D:\Android\Sdk"
}
if (-not $env:ANDROID_SDK_ROOT -and $env:ANDROID_HOME) {
    $env:ANDROID_SDK_ROOT = $env:ANDROID_HOME
}

Push-Location $PSScriptRoot
try {
    Write-Host "=== Building Pocket AeroTune (Signed Release APK) ===" -ForegroundColor Cyan
    .\gradlew.bat assembleRelease

    $relDir = Join-Path $PSScriptRoot "release"
    New-Item -ItemType Directory -Force -Path $relDir | Out-Null

    $srcRelease = Join-Path $PSScriptRoot "app\build\outputs\apk\release\app-release.apk"
    $dstRelease = Join-Path $relDir "PocketAeroTune-v2.0.3.apk"
    Copy-Item $srcRelease $dstRelease -Force

    Write-Host "Release APK ready: $dstRelease ($([math]::Round((Get-Item $dstRelease).Length / 1MB, 2)) MB)" -ForegroundColor Green

    if ($Install) {
        $adb = if ($env:ANDROID_HOME) { Join-Path $env:ANDROID_HOME "platform-tools\adb.exe" } else { "adb" }
        Write-Host "=== Installing onto connected Android device via ADB ===" -ForegroundColor Cyan
        & $adb install -r $dstRelease
    }
} finally {
    Pop-Location
}
