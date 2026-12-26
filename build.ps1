param(
    [switch]$Install
)

$ErrorActionPreference = "Stop"
$env:JAVA_HOME = "D:\Android\jdk-21"
$env:ANDROID_HOME = "D:\Android\Sdk"
$env:ANDROID_SDK_ROOT = "D:\Android\Sdk"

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
        $adb = "D:\Android\Sdk\platform-tools\adb.exe"
        Write-Host "=== Installing onto connected Android device via ADB ===" -ForegroundColor Cyan
        & $adb install -r $dstRelease
    }
} finally {
    Pop-Location
}
