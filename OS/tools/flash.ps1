param(
    [string]$Port = '',
    [int]$Baud = 921600,

    # 单文件模式：给一个 .bin（应用镜像或合并镜像），配合 -Offset
    [string]$Bin = '',
    [string]$Offset = '0x10000',

    # 构建产物目录，默认 PlatformIO 的 .pio\build\stopwatch
    [string]$BuildDir = '',

    [switch]$Erase,
    [switch]$SkipVerify,
    [switch]$DryRun,
    [switch]$Yes
)

# flash.ps1 - 把 M5SW 固件写进 M5Stack StopWatch
#
#   默认（三分区）：0x0 bootloader / 0x8000 分区表 / 0x10000 应用
#   单文件（-Bin）：只写一个镜像，偏移由 -Offset 指定（合并镜像用 -Offset 0x0）
#
# 用法:
#   powershell -ExecutionPolicy Bypass -File .\tools\flash.ps1                 # 烧 .pio 的构建产物
#   powershell -ExecutionPolicy Bypass -File .\tools\flash.ps1 -DryRun         # 只打印命令，不写设备
#   powershell -ExecutionPolicy Bypass -File .\tools\flash.ps1 -Bin merged.bin -Offset 0x0
#
# 安全约定：本脚本不会自动擦整片；-Erase 需要同时给 -Yes，且会先检查有没有原厂备份。
# 本文件必须保存为 UTF-8 with BOM（PowerShell 5.1 才能正确解析中文）。

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
# 默认与 platformio.ini 的 build_dir 对应（构建输出放在纯 ASCII 路径，
# 因为 xtensa 工具链打不开含中文的路径）
if (-not $BuildDir) { $BuildDir = Join-Path $env:USERPROFILE 'm5sw-build\stopwatch' }

function Write-Step($t) { Write-Host "==> $t" -ForegroundColor Cyan }
function Write-Ok($t) { Write-Host "    $t" -ForegroundColor Green }
function Write-Warn2($t) { Write-Host "    $t" -ForegroundColor Yellow }

# 跑原生程序：PS5.1 会把 stderr 变成 ErrorRecord 并被 EAP=Stop 中断，这里统一放宽。
# 输出必须走 Out-Host，否则会混进函数返回值，$rc 变成数组、判断全错。
$script:nativeOut = ''
function Invoke-Native {
    param([string]$Exe, [string[]]$Argv, [switch]$Capture)
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        if ($Capture) {
            $script:nativeOut = (& $Exe @Argv 2>&1 | Out-String)
        } else {
            & $Exe @Argv 2>&1 | Out-Host
        }
        $script:nativeExit = $LASTEXITCODE
    } catch {
        $script:nativeOut = "$_"
        $script:nativeExit = 1
    } finally {
        $ErrorActionPreference = $old
    }
    return $script:nativeExit
}

# PyInstaller 版的 esptool.exe 需要可写临时目录；受限环境下的 %TEMP% 可能建不了目录。
$script:savedTemp = $null
function Set-EsptoolTemp {
    $dir = Join-Path $root 'tools\bin\.tmp'
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $script:savedTemp = @($env:TEMP, $env:TMP)
    $env:TEMP = $dir
    $env:TMP = $dir
}
function Restore-EsptoolTemp {
    if ($null -ne $script:savedTemp) {
        $env:TEMP = $script:savedTemp[0]
        $env:TMP = $script:savedTemp[1]
        $script:savedTemp = $null
    }
}

$script:subcmdStyle = 'dash'
function Get-SubcmdStyle {
    param([string[]]$Prefix)
    $argv = @()
    if ($Prefix.Count -gt 1) { $argv = $Prefix[1..($Prefix.Count - 1)] }
    $argv += '--help'
    [void](Invoke-Native -Exe $Prefix[0] -Argv $argv -Capture)
    if ($script:nativeOut -match 'write-flash') { return 'dash' }
    if ($script:nativeOut -match 'write_flash') { return 'underscore' }
    return 'dash'
}

function Resolve-Esptool {
    Set-EsptoolTemp
    try {
        $prefixes = New-Object System.Collections.ArrayList
        $bundled = Join-Path $root 'tools\bin\esptool\esptool.exe'
        if (Test-Path $bundled) { [void]$prefixes.Add(@($bundled)) }
        foreach ($name in @('esptool.py', 'esptool')) {
            $cmd = Get-Command $name -ErrorAction SilentlyContinue
            if ($cmd) { [void]$prefixes.Add(@($cmd.Source)) }
        }
        foreach ($p in $prefixes) {
            $argv = @()
            if ($p.Count -gt 1) { $argv = $p[1..($p.Count - 1)] }
            $argv += 'version'
            if ((Invoke-Native -Exe $p[0] -Argv $argv -Capture) -eq 0) {
                $script:subcmdStyle = Get-SubcmdStyle -Prefix $p
                return $p
            }
        }
        return $null
    } finally {
        Restore-EsptoolTemp
    }
}

function Invoke-Esptool {
    param([string[]]$Prefix, [string[]]$Globals, [string]$Subcmd, [string[]]$SubArgs)
    $name = $Subcmd
    if ($script:subcmdStyle -eq 'dash' -and $Subcmd -match '_') { $name = $Subcmd -replace '_', '-' }
    $argv = @()
    if ($Prefix.Count -gt 1) { $argv += $Prefix[1..($Prefix.Count - 1)] }
    $argv += $Globals
    $argv += $name
    $argv += $SubArgs
    if ($DryRun) {
        Write-Host ('    [dry-run] ' + $Prefix[0] + ' ' + ($argv -join ' ')) -ForegroundColor DarkGray
        return 0
    }
    Set-EsptoolTemp
    $code = Invoke-Native -Exe $Prefix[0] -Argv $argv
    Restore-EsptoolTemp
    return $code
}

$script:portNote = ''
function Find-EspPort {
    $found = @()
    try {
        foreach ($d in (Get-CimInstance Win32_PnPEntity -ErrorAction Stop |
                        Where-Object { $_.Name -match '\(COM\d+\)' })) {
            $m = [regex]::Match($d.Name, '\((COM\d+)\)')
            if (-not $m.Success) { continue }
            $found += [pscustomobject]@{
                Port  = $m.Groups[1].Value
                Name  = $d.Name
                IsEsp = ($d.DeviceID -match 'VID_303A')
            }
        }
    } catch { }
    foreach ($p in [System.IO.Ports.SerialPort]::GetPortNames()) {
        $known = $false
        foreach ($f in $found) { if ($f.Port -eq $p) { $known = $true } }
        if (-not $known) { $found += [pscustomobject]@{ Port = $p; Name = '(名字未知的串口)'; IsEsp = $false } }
    }
    foreach ($f in $found) {
        if ($f.IsEsp) { $script:portNote = $f.Name; return $f.Port }
    }
    if ($found.Count -eq 1) {
        $script:portNote = $found[0].Name
        Write-Warn2 ("没找到 Espressif 设备，先试唯一串口 " + $found[0].Port + "（不对话就用 -Port 指定）")
        return $found[0].Port
    }
    if ($found.Count -gt 1) {
        Write-Warn2 '发现多个串口，请用 -Port 指定:'
        foreach ($f in $found) { Write-Warn2 ("  " + $f.Port + "  " + $f.Name) }
    }
    return ''
}

# ---------------------------------------------------------------- 收集要写的文件

# 写前检查。注意三类文件魔数不同：
#   应用/bootloader = 0xE9（ESP 镜像）
#   分区表          = 0xAA 0x50（不是镜像，别用 0xE9 判它）
function Test-FlashFile {
    param([string]$Path, [ValidateSet('image', 'parttable')][string]$Kind = 'image')
    $fs = [System.IO.File]::OpenRead($Path)
    $b1 = $fs.ReadByte()
    $b2 = $fs.ReadByte()
    $fs.Close()
    if ($Kind -eq 'image') {
        if ($b1 -ne 0xE9) {
            Write-Host ("    $Path 首字节是 0x" + $b1.ToString('X2') + "，不是 ESP 镜像（应为 0xE9）") -ForegroundColor Red
            return $false
        }
    } else {
        if (-not ($b1 -eq 0xAA -and $b2 -eq 0x50)) {
            Write-Host ("    $Path 不是分区表（应为 AA 50 开头）") -ForegroundColor Red
            return $false
        }
    }
    return $true
}

Write-Host ''
Write-Host 'M5SW 烧录' -ForegroundColor White
Write-Host ''

$esptool = Resolve-Esptool
if (-not $esptool) {
    Write-Host '找不到 esptool。工程内应带一份：tools\bin\esptool\esptool.exe' -ForegroundColor Red
    Write-Host '下载: https://github.com/espressif/esptool/releases (esptool-*-windows-amd64.zip)'
    exit 1
}
Write-Ok ('esptool: ' + ($esptool -join ' '))

# 生成 地址/文件 对
$pairs = @()
if ($Bin) {
    if (-not (Test-Path $Bin)) { Write-Host "找不到 $Bin" -ForegroundColor Red; exit 1 }
    if (-not (Test-FlashFile $Bin 'image')) { exit 1 }
    $pairs = @($Offset, (Resolve-Path $Bin).Path)
    $desc = '单镜像 ' + (Split-Path $Bin -Leaf) + ' -> ' + $Offset
} else {
    $boot = Join-Path $BuildDir 'bootloader.bin'
    $part = Join-Path $BuildDir 'partitions.bin'
    $app  = Join-Path $BuildDir 'firmware.bin'
    $missing = @()
    foreach ($f in @($boot, $part, $app)) { if (-not (Test-Path $f)) { $missing += (Split-Path $f -Leaf) } }
    if ($missing.Count -gt 0) {
        Write-Host ''
        Write-Host ('还没有构建产物: ' + ($missing -join ', ')) -ForegroundColor Red
        Write-Host ("期望目录: " + $BuildDir)
        Write-Host "（这个路径由 platformio.ini 的 build_dir 决定，可用 -BuildDir 改）"
        Write-Host ''
        Write-Host '先编译出 firmware.bin，再回来烧：' -ForegroundColor Yellow
        Write-Host '  1) 装 VS Code + 扩展 "PlatformIO IDE"（它自带 Python，不用你装）'
        Write-Host ("  2) 在 VS Code 里打开 " + $root + '，等它装完依赖')
        Write-Host '  3) pio run        （或点底部状态栏的 ✓）'
        Write-Host '  4) 回到这里重跑本脚本，或直接 pio run -t upload'
        exit 1
    }
    if (-not (Test-FlashFile $boot 'image')) { exit 1 }
    if (-not (Test-FlashFile $part 'parttable')) { exit 1 }
    if (-not (Test-FlashFile $app 'image')) { exit 1 }
    $pairs = @('0x0', $boot, '0x8000', $part, '0x10000', $app)
    $desc = '三个镜像 0x0 bootloader / 0x8000 分区表 / 0x10000 应用'
}

$total = 0
foreach ($p in $pairs) { if (Test-Path $p) { $total += (Get-Item $p).Length } }
Write-Ok ($desc + '  共 ' + [math]::Round($total / 1KB, 1) + ' KB')

if (-not $Port) { $Port = Find-EspPort }
if (-not $Port) {
    Write-Host ''
    Write-Host '没认出串口。插好手表（能传数据的 USB-C 线）后：' -ForegroundColor Red
    Write-Host '  1) 设备管理器 -> 端口(COM & LPT) 看是 COM 几'
    Write-Host '  2) 重跑: .\tools\flash.ps1 -Port COM5'
    exit 1
}
if ($script:portNote) { Write-Ok ('串口: ' + $Port + '  (' + $script:portNote + ')') } else { Write-Ok ('串口: ' + $Port) }

# ---------------------------------------------------------------- 危险操作确认

$backupDir = Join-Path (Split-Path -Parent $root) '_backups'
$hasBackup = $false
if (Test-Path $backupDir) {
    $hasBackup = @(Get-ChildItem $backupDir -Filter 'stopwatch-stock-*.bin').Count -gt 0
}

if ($Erase) {
    if (-not $hasBackup) {
        Write-Host ''
        Write-Host '没有找到原厂固件备份（_backups\stopwatch-stock-*.bin），拒绝整片擦除。' -ForegroundColor Red
        Write-Host '先跑: powershell -ExecutionPolicy Bypass -File .\tools\backup.ps1 -What Firmware'
        exit 1
    }
    if (-not $Yes) {
        Write-Host ''
        Write-Host '你开了 -Erase：会先把整片 16MB flash 擦掉（原厂固件、配对信息全没）。' -ForegroundColor Yellow
        Write-Host '确认要这样，请再加上 -Yes 重跑。'
        exit 1
    }
}

if (-not $Yes -and -not $DryRun) {
    Write-Host ''
    Write-Host ('即将写入 ' + $Port + '。原厂备份: ' + $(if ($hasBackup) { '有' } else { '没有（建议先跑 backup.ps1）' })) -ForegroundColor Yellow
    $ans = Read-Host '继续吗? (y/N)'
    if ($ans -notmatch '^(y|Y)') { Write-Host '已取消。'; exit 1 }
}

# ---------------------------------------------------------------- 写入

$globals = @('--chip', 'esp32s3', '-p', $Port, '-b', "$Baud")

if ($Erase) {
    Write-Step '擦除整片 flash'
    if ((Invoke-Esptool -Prefix $esptool -Globals $globals -Subcmd 'erase_flash' -SubArgs @('--force')) -ne 0) {
        Write-Host '擦除失败。' -ForegroundColor Red
        exit 1
    }
    Write-Ok '已擦除'
}

Write-Step '写入 flash'
Write-Warn2 '卡住或报 Failed to connect：按住侧边电源键 + 拔插一次 USB，保持 2 秒再重跑'
$subArgs = @()
$subArgs += $pairs
if ((Invoke-Esptool -Prefix $esptool -Globals $globals -Subcmd 'write_flash' -SubArgs $subArgs) -ne 0) {
    Write-Host '写入失败。设备可能停在不完整状态，重新进下载模式再烧一次即可（备份还在）。' -ForegroundColor Red
    exit 1
}
Write-Ok '写入完成'

if (-not $SkipVerify -and -not $DryRun) {
    Write-Step '回读校验'
    if ((Invoke-Esptool -Prefix $esptool -Globals $globals -Subcmd 'verify_flash' -SubArgs $pairs) -eq 0) {
        Write-Ok '校验通过：flash 内容与镜像一致'
    } else {
        Write-Host '校验不通过，建议重烧一次。' -ForegroundColor Yellow
    }
}

Write-Host ''
if ($DryRun) {
    Write-Host 'dry-run 完成，没有写设备。' -ForegroundColor Green
} else {
    Write-Host '烧录完成，设备会自动复位。看日志：' -ForegroundColor Green
    Write-Host '  pio device monitor -b 115200     # 期望看到 [m5sw] ready'
}
