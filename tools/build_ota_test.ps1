<#
.SYNOPSIS
    소스코드(ota_config.h)를 수정하지 않고 로컬 OTA 실증용 펌웨어 패키지 2종(Base/Target)을 빌드합니다.
.DESCRIPTION
    PLATFORMIO_BUILD_FLAGS로 OTA_FW_VERSION을 주입해 빌드하므로 Git 추적 파일에 전혀 영향을 주지 않습니다.
    산출물은 .gitignore에 등록된 ota-local-test/ 디렉터리에 생성됩니다.
.EXAMPLE
    .\tools\build_ota_test.ps1
    .\tools\build_ota_test.ps1 -BaseVersion 1.0.0 -TargetVersion 1.0.1 -FlashInitial
#>
param(
    [string]$BaseVersion = "1.0.0",
    [string]$TargetVersion = "1.0.1",
    [string]$OutDir = "",
    [int]$Jobs = 4,
    [int]$Speed = 1000,
    [switch]$SkipBootloader,
    [switch]$FlashInitial
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
$SrcDir = Join-Path $RepoRoot "src"
if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = Join-Path $RepoRoot "ota-local-test"
}

$BootEnv = "weact_mini_h743_6axis_bootloader"
$AppEnv  = "weact_mini_h743_6axis_ota"
$SlotSize = 524288
$BootloaderAreaSize = 131072 # 128 KB (0x08000000 - 0x0801FFFF)

function Find-PioCommand {
    $cmd = Get-Command pio -ErrorAction SilentlyContinue
    if ($cmd) { return @{ Exe = $cmd.Source; Args = @() } }

    $candidates = @(
        "C:\Python315\python.exe",
        "$env:USERPROFILE\.platformio\penv\Scripts\python.exe"
    )
    foreach ($py in $candidates) {
        if (Test-Path -LiteralPath $py) {
            & $py -m platformio --version *> $null
            if ($LASTEXITCODE -eq 0) {
                return @{ Exe = $py; Args = @("-m", "platformio") }
            }
        }
    }

    $pyCmd = Get-Command python -ErrorAction SilentlyContinue
    if ($pyCmd) {
        & $pyCmd.Source -m platformio --version *> $null
        if ($LASTEXITCODE -eq 0) {
            return @{ Exe = $pyCmd.Source; Args = @("-m", "platformio") }
        }
    }

    throw "PlatformIO를 찾을 수 없습니다."
}

function Find-OpenOcd {
    $cmd = Get-Command openocd -ErrorAction SilentlyContinue
    if ($cmd) {
        $binDir = Split-Path $cmd.Source -Parent
        $scripts = Join-Path (Split-Path $binDir -Parent) "openocd\scripts"
        return @{ Exe = $cmd.Source; Scripts = $scripts }
    }

    $pkgDir = Join-Path $env:USERPROFILE ".platformio\packages\tool-openocd"
    $exe = Join-Path $pkgDir "bin\openocd.exe"
    $scripts = Join-Path $pkgDir "openocd\scripts"
    if (Test-Path -LiteralPath $exe) {
        return @{ Exe = $exe; Scripts = $scripts }
    }

    return $null
}

function Get-Sha256Lower {
    param([string]$Path)
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function New-FactoryBin {
    param(
        [string]$BootBinPath,
        [string]$AppBinPath,
        [string]$DestPath
    )
    $bootBytes = [System.IO.File]::ReadAllBytes($BootBinPath)
    $appBytes  = [System.IO.File]::ReadAllBytes($AppBinPath)

    if ($bootBytes.Length -gt $BootloaderAreaSize) {
        throw "부트로더 크기가 128 KB 한도를 초과했습니다: $($bootBytes.Length) bytes"
    }
    if ($appBytes.Length -gt $SlotSize) {
        throw "OTA 앱 크기가 512 KB 슬롯 한도를 초과했습니다: $($appBytes.Length) bytes"
    }

    $merged = New-Object byte[] ($BootloaderAreaSize + $appBytes.Length)
    for ($i = 0; $i -lt $merged.Length; $i++) { $merged[$i] = 0xFF }
    [Array]::Copy($bootBytes, 0, $merged, 0, $bootBytes.Length)
    [Array]::Copy($appBytes, 0, $merged, $BootloaderAreaSize, $appBytes.Length)
    [System.IO.File]::WriteAllBytes($DestPath, $merged)
}

function Invoke-OtaAppBuild {
    param(
        [string]$Version,
        [hashtable]$Pio,
        [string]$BootBinPath
    )
    $verDir = Join-Path $OutDir "v$Version"
    New-Item -ItemType Directory -Force -Path $verDir | Out-Null

    Write-Host "==> Build OTA app v$Version ($AppEnv, 소스 파일 무수정)" -ForegroundColor Cyan
    $prevFlags = $env:PLATFORMIO_BUILD_FLAGS
    try {
        # C 전처리기 문자열 리터럴 주입 (git 추적 파일 변경 없음)
        $env:PLATFORMIO_BUILD_FLAGS = "-D OTA_FW_VERSION=\`"$Version\`""
        & $Pio.Exe @($Pio.Args) run -d $SrcDir -e $AppEnv -j $Jobs | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "OTA 앱 v$Version 빌드 실패 (exit=$LASTEXITCODE)" }
    }
    finally {
        if ($null -eq $prevFlags) {
            Remove-Item Env:\PLATFORMIO_BUILD_FLAGS -ErrorAction SilentlyContinue
        } else {
            $env:PLATFORMIO_BUILD_FLAGS = $prevFlags
        }
    }

    $buildDir = Join-Path $SrcDir ".pio\build\$AppEnv"
    $srcBin = Join-Path $buildDir "firmware.bin"
    $srcElf = Join-Path $buildDir "firmware.elf"
    if (-not (Test-Path -LiteralPath $srcBin)) { throw "빌드 산출물 없음: $srcBin" }

    $appBinDst = Join-Path $verDir "firmware-app.bin"
    $appElfDst = Join-Path $verDir "firmware-app.elf"
    Copy-Item -LiteralPath $srcBin -Destination $appBinDst -Force
    Copy-Item -LiteralPath $srcElf -Destination $appElfDst -Force

    $appSize = (Get-Item -LiteralPath $appBinDst).Length
    if ($appSize -gt $SlotSize) {
        throw "firmware-app.bin 크기 초과: $appSize / $SlotSize bytes"
    }
    $appSha = Get-Sha256Lower -Path $appBinDst

    $factoryEntry = $null
    if ($BootBinPath -and (Test-Path -LiteralPath $BootBinPath)) {
        $factoryDst = Join-Path $verDir "firmware-factory.bin"
        New-FactoryBin -BootBinPath $BootBinPath -AppBinPath $appBinDst -DestPath $factoryDst
        $factorySize = (Get-Item -LiteralPath $factoryDst).Length
        $factorySha = Get-Sha256Lower -Path $factoryDst
        $factoryEntry = [ordered]@{
            name = "firmware-factory.bin"
            sizeBytes = $factorySize
            sha256 = $factorySha
        }
    }

    $manifest = [ordered]@{
        schemaVersion = 1
        version = $Version
        boardId = "cnc-controller-6x"
        mcu = "stm32h743"
        minHwRevision = 1
        minAppVersion = "0.2.0"
        minOtaProtocolVersion = 1
        breakingNvsChange = $false
        appBin = [ordered]@{
            name = "firmware-app.bin"
            sizeBytes = $appSize
            sha256 = $appSha
        }
        notes = "로컬 OTA 실증 테스트용 빌드 (v$Version)"
    }
    if ($null -ne $factoryEntry) {
        $manifest["factoryBin"] = $factoryEntry
    }

    $manifestPath = Join-Path $verDir "manifest.json"
    $manifestJson = ($manifest | ConvertTo-Json -Depth 4)
    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($manifestPath, $manifestJson, $utf8NoBom)

    $manifestSha = Get-Sha256Lower -Path $manifestPath
    [System.IO.File]::WriteAllText((Join-Path $verDir "manifest.json.sha256"), "$manifestSha  manifest.json`n", $utf8NoBom)

    Write-Host "    [OK] $verDir (size=$appSize B, sha256=$($appSha.Substring(0, 12))...)" -ForegroundColor Green
    return $verDir
}

$pio = Find-PioCommand
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$bootDir = Join-Path $OutDir "bootloader"
$bootBinPath = Join-Path $bootDir "firmware.bin"
$bootElfPath = Join-Path $bootDir "firmware.elf"

if (-not $SkipBootloader) {
    Write-Host "==> Build Bootloader ($BootEnv)" -ForegroundColor Cyan
    & $pio.Exe @($pio.Args) run -d $SrcDir -e $BootEnv -j $Jobs
    if ($LASTEXITCODE -ne 0) { throw "부트로더 빌드 실패 (exit=$LASTEXITCODE)" }

    New-Item -ItemType Directory -Force -Path $bootDir | Out-Null
    Copy-Item -LiteralPath (Join-Path $SrcDir ".pio\build\$BootEnv\firmware.bin") -Destination $bootBinPath -Force
    Copy-Item -LiteralPath (Join-Path $SrcDir ".pio\build\$BootEnv\firmware.elf") -Destination $bootElfPath -Force
    Write-Host "    [OK] $bootDir" -ForegroundColor Green
}

$baseDir = Invoke-OtaAppBuild -Version $BaseVersion -Pio $pio -BootBinPath $bootBinPath
$targetDir = Invoke-OtaAppBuild -Version $TargetVersion -Pio $pio -BootBinPath $bootBinPath

if ($FlashInitial) {
    $openocd = Find-OpenOcd
    if (-not $openocd) { throw "tool-openocd(openocd.exe)를 찾을 수 없습니다." }

    $bootElfOpenOcd = $bootElfPath -replace '\\', '/'
    $appElfOpenOcd = (Join-Path $baseDir "firmware-app.elf") -replace '\\', '/'

    Write-Host "==> Flash Bootloader + Base App v$BaseVersion via SWD (${Speed} kHz)" -ForegroundColor Cyan
    & $openocd.Exe -s $openocd.Scripts `
        -f interface/cmsis-dap.cfg `
        -c "transport select swd" `
        -f target/stm32h7x.cfg `
        -c "adapter speed $Speed" `
        -c "program {$bootElfOpenOcd} verify" `
        -c "program {$appElfOpenOcd} verify reset exit"
    if ($LASTEXITCODE -ne 0) { throw "SWD 플래시 실패 (exit=$LASTEXITCODE)" }
    Write-Host "==> 초기 부트로더 + v$BaseVersion 플래시 완료." -ForegroundColor Green
}

Write-Host ""
Write-Host "=== 로컬 OTA 테스트 패키지 준비 완료 ===" -ForegroundColor Green
Write-Host "  초기 SWD용  : $baseDir"
Write-Host "  OTA 주입용  : $targetDir"
Write-Host "  펌웨어 CLI  : python tools/test_ota_local.py update --host <BOARD_IP> --package `"$targetDir`""
