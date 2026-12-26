param(
    [string]$Env = "weact_mini_h743_6axis",
    [switch]$BuildOnly,
    [switch]$FlashOnly,
    [int]$Speed = 1000,
    [int]$Jobs = 4
)

$ErrorActionPreference = "Stop"
$RepoRoot = $PSScriptRoot
$SrcDir = Join-Path $RepoRoot "src"
$ElfPath = Join-Path $SrcDir ".pio\build\$Env\firmware.elf"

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

    throw "PlatformIO를 찾을 수 없습니다. (확인 경로: PATH, C:\Python315\python.exe)"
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

$pio = Find-PioCommand

if (-not $FlashOnly) {
    Write-Host "==> Build: $Env (-j $Jobs)" -ForegroundColor Cyan
    & $pio.Exe @($pio.Args) run -d $SrcDir -e $Env -j $Jobs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

if ($BuildOnly) {
    Write-Host "==> Build only complete: $ElfPath" -ForegroundColor Green
    exit 0
}

if (-not (Test-Path -LiteralPath $ElfPath)) {
    throw "펌웨어 ELF 파일이 없습니다: $ElfPath"
}

$openocd = Find-OpenOcd
if (-not $openocd) {
    Write-Host "==> Installing platformio/tool-openocd..." -ForegroundColor Yellow
    & $pio.Exe @($pio.Args) pkg install -d $SrcDir -e $Env --tool platformio/tool-openocd
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    $openocd = Find-OpenOcd
    if (-not $openocd) {
        throw "tool-openocd 설치 후에도 openocd.exe를 찾을 수 없습니다."
    }
}

$ElfOpenOcd = $ElfPath -replace '\\', '/'
Write-Host "==> Flash via Picoprobe (CMSIS-DAP v2, SWD ${Speed} kHz): $ElfOpenOcd" -ForegroundColor Cyan
& $openocd.Exe -s $openocd.Scripts `
    -f interface/cmsis-dap.cfg `
    -c "transport select swd" `
    -f target/stm32h7x.cfg `
    -c "adapter speed $Speed" `
    -c "program {$ElfOpenOcd} verify reset exit"

if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host "==> Flash & verify complete." -ForegroundColor Green
