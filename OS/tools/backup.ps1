param(
    [ValidateSet('Firmware', 'Project', 'All')]
    [string]$What = 'All',

    # 串口，例如 COM5。留空自动找（优先 VID_303A 的 ESP32-S3 USB）
    [string]$Port = '',

    [int]$Baud = 921600,

    # 备份输出目录，默认 <工程根>\_backups
    [string]$OutDir = '',

    # 跳过回读校验（默认会校验，慢一点但放心）
    [switch]$SkipVerify
)

# backup.ps1 - 备份 M5Stack StopWatch
#
#   Firmware : 通过 USB 把整片 16MB flash 读出来（原厂固件备份，烧本项目前必做）
#   Project  : 把 OS/ 源码打成 zip（排除构建产物），附 MANIFEST 校验清单
#
# 用法:
#   powershell -ExecutionPolicy Bypass -File .\tools\backup.ps1 -What Firmware -Port COM5
#   powershell -ExecutionPolicy Bypass -File .\tools\backup.ps1 -What Project
#   powershell -ExecutionPolicy Bypass -File .\tools\backup.ps1            # 两个都做
#
# 注意：PowerShell 的 param() 必须是脚本第一条语句。本脚本只读取设备，绝不写入设备。
# 注意：本文件必须保存为 **UTF-8 with BOM**。PowerShell 5.1 会把无 BOM 的 UTF-8 当 ANSI 读，
#       中文注释变乱码后连语法都会解析失败（改完记得确认 BOM 还在）。

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
if (-not $OutDir) { $OutDir = Join-Path (Split-Path -Parent $root) '_backups' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'

function Write-Step($text) { Write-Host "==> $text" -ForegroundColor Cyan }
function Write-Ok($text) { Write-Host "    $text" -ForegroundColor Green }
function Write-Warn2($text) { Write-Host "    $text" -ForegroundColor Yellow }

# PyInstaller 打包的 esptool.exe 需要一个可写的临时目录；有些机器（或受限环境）
# 的 %TEMP% 建目录会失败，这里临时指到工程内的 .tmp，跑完还原。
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

# ---------------------------------------------------------------- esptool

# 跑原生程序：PowerShell 5.1 会把子进程的 stderr 变成 ErrorRecord，
# 配合脚本顶部的 $ErrorActionPreference='Stop' 会直接中断。这里统一放宽。
$script:nativeOut = ''
function Invoke-Native {
    param([string]$Exe, [string[]]$Argv, [switch]$Capture)
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        if ($Capture) {
            $script:nativeOut = (& $Exe @Argv 2>&1 | Out-String)
        } else {
            # 必须 Out-Host：否则子进程输出会混进函数返回值，$rc 变成数组，判断全错。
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

# 判断这套 esptool 的子命令风格：v5 用连字符(read-flash)，v4 用下划线(read_flash)。
# 只探测一次，之后调用固定用对的那种，避免"先失败再重试"把设备操作跑两遍。
$script:subcmdStyle = 'dash'
function Get-SubcmdStyle {
    param([string[]]$Prefix)
    $argv = @()
    if ($Prefix.Count -gt 1) { $argv = $Prefix[1..($Prefix.Count - 1)] }
    $argv += '--help'
    [void](Invoke-Native -Exe $Prefix[0] -Argv $argv -Capture)
    if ($script:nativeOut -match 'read-flash') { return 'dash' }
    if ($script:nativeOut -match 'read_flash') { return 'underscore' }
    return 'dash'
}

# 返回"如何调用 esptool 的前缀"（数组），找不到返回 $null。
# 顺序：已在 PATH 的 esptool.py / esptool -> PlatformIO 的包 -> python -m esptool
function Resolve-Esptool {
    # 探测本身要跑 esptool version，所以临时目录得先准备好
    Set-EsptoolTemp
    try {
        $prefixes = New-Object System.Collections.ArrayList

        # 工程内自带的免安装版（tools/bin/esptool/esptool.exe）：没有 Python 也能用，优先用这个
        $bundled = Join-Path $root 'tools\bin\esptool\esptool.exe'
        if (Test-Path $bundled) { [void]$prefixes.Add(@($bundled)) }

        foreach ($name in @('esptool.py', 'esptool')) {
            $cmd = Get-Command $name -ErrorAction SilentlyContinue
            if ($cmd) { [void]$prefixes.Add(@($cmd.Source)) }
        }

        $pio = Get-Command 'pio' -ErrorAction SilentlyContinue
        if ($pio) {
            [void]$prefixes.Add(@($pio.Source, 'pkg', 'exec', '--package', 'platformio/tool-esptoolpy', '--', 'esptool.py'))
        }

        foreach ($pyName in @('python', 'python3', 'py')) {
            $py = Get-Command $pyName -ErrorAction SilentlyContinue
            if (-not $py) { continue }
            # Windows 商店的 python.exe 是个占位符：能启动但跑不了模块，所以用 version 的输出判定
            $code = Invoke-Native -Exe $py.Source -Argv @('-m', 'esptool', 'version') -Capture
            if ($code -eq 0 -and $script:nativeOut -match 'esptool') {
                [void]$prefixes.Add(@($py.Source, '-m', 'esptool'))
            }
        }

        foreach ($p in $prefixes) {
            $argv = @()
            if ($p.Count -gt 1) { $argv = $p[1..($p.Count - 1)] }
            $argv += 'version'
            $code = Invoke-Native -Exe $p[0] -Argv $argv -Capture
            if ($code -eq 0) {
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
    # 全局参数（--chip/-p/-b）必须放在子命令前面，v4/v5 都是这个顺序。
    $name = $Subcmd
    if ($script:subcmdStyle -eq 'dash' -and $Subcmd -match '_') {
        $name = $Subcmd -replace '_', '-'
    }
    $argv = @()
    if ($Prefix.Count -gt 1) { $argv += $Prefix[1..($Prefix.Count - 1)] }
    $argv += $Globals
    $argv += $name
    $argv += $SubArgs
    return (Invoke-Native -Exe $Prefix[0] -Argv $argv)
}

$script:portNote = ''
function Find-EspPort {
    # 两个来源合成：PnP 里带 "(COMx)" 的设备能拿到名字/VID；.NET 的串口列表最可靠。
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
    } catch {
        # 拿不到 WMI 就靠下面的 .NET 列表
    }

    foreach ($p in [System.IO.Ports.SerialPort]::GetPortNames()) {
        $known = $false
        foreach ($f in $found) { if ($f.Port -eq $p) { $known = $true } }
        if (-not $known) {
            $found += [pscustomobject]@{ Port = $p; Name = '(名字未知的串口)'; IsEsp = $false }
        }
    }

    # 1) 明确是 Espressif（303A）
    foreach ($f in $found) {
        if ($f.IsEsp) {
            $script:portNote = $f.Name
            return $f.Port
        }
    }

    # 2) 只有一个串口：用它，但明确说明这是猜测
    if ($found.Count -eq 1) {
        $script:portNote = $found[0].Name
        Write-Warn2 ("没找到 Espressif 设备，先试唯一串口 " + $found[0].Port + "（不对话就用 -Port 指定）")
        return $found[0].Port
    }

    # 3) 多个：列出来让人选
    if ($found.Count -gt 1) {
        Write-Warn2 ("发现多个串口，请用 -Port 指定其中一个:")
        foreach ($f in $found) { Write-Warn2 ("  " + $f.Port + "  " + $f.Name) }
    }
    return ''
}

# ---------------------------------------------------------------- 固件备份

function Backup-Firmware {
    Write-Step '备份原厂固件（整片 16MB flash）'

    $esptool = Resolve-Esptool
    if (-not $esptool) {
        Write-Host ''
        Write-Host '找不到 esptool。任选一种装法：' -ForegroundColor Red
        Write-Host ('  1) 用工程自带的免安装版（不需要 Python）：把 esptool.exe 放到 ' + (Join-Path $root 'tools\bin\esptool\esptool.exe'))
        Write-Host '     下载: https://github.com/espressif/esptool/releases (esptool-*-windows-amd64.zip)'
        Write-Host '  2) 或'
        Write-Host '  pip install esptool'
        Write-Host '  3) 或 pio pkg install -g -p platformio/tool-esptoolpy'
        Write-Host '（装了 PlatformIO 之后重跑本脚本也会自动找到它）'
        return 1
    }
    Write-Ok ("esptool: " + ($esptool -join ' '))
    Set-EsptoolTemp

    if (-not $Port) { $Port = Find-EspPort }
    if (-not $Port) {
        Write-Host ''
        Write-Host '没自动认出串口。请插好手表（用能传数据的 USB-C 线），然后：' -ForegroundColor Red
        Write-Host '  1) 设备管理器 -> 端口(COM & LPT) 看是 COM 几'
        Write-Host '  2) 重跑: .\tools\backup.ps1 -What Firmware -Port COM5'
        return 1
    }
    if ($script:portNote) {
        Write-Ok ("串口: " + $Port + "  (" + $script:portNote + ")")
    } else {
        Write-Ok "串口: $Port"
    }

    $file = Join-Path $OutDir ("stopwatch-stock-" + $stamp + ".bin")
    $size = '0x1000000'  # 16MB

    Write-Step "读取 flash 0 .. $size -> $file"
    Write-Warn2 '如果卡住或报 Failed to connect：按住侧边电源键 + 拔插一次 USB，保持 2 秒再重跑'
    $globals = @('--chip', 'esp32s3', '-p', $Port, '-b', "$Baud")
    $rc = Invoke-Esptool -Prefix $esptool -Globals $globals -Subcmd 'read_flash' -SubArgs @('0', $size, $file)
    Restore-EsptoolTemp
    if ($rc -ne 0 -or -not (Test-Path $file)) {
        Write-Host '读取失败。常见原因：没进下载模式、线只能充电、串口被 monitor 占用。' -ForegroundColor Red
        if (Test-Path $file) {
            Remove-Item $file -Force
            Write-Warn2 '已删掉这次读出来的残文件（半截备份比没有备份更危险）'
        }
        return 1
    }

    $item = Get-Item $file
    # 真伪校验：必须是 16MB，且首字节是 ESP 镜像魔数 0xE9（偏移 0 是二级 bootloader）
    $magic = 0
    $fs = [System.IO.File]::OpenRead($file)
    $magic = $fs.ReadByte()
    $fs.Close()
    if ($item.Length -ne 16777216) {
        Write-Host ("可疑：大小 " + $item.Length + " 字节，应为 16777216。请删掉重读。") -ForegroundColor Red
        return 1
    }
    if ($magic -ne 0xE9) {
        Write-Host ("可疑：首字节 0x" + $magic.ToString('X2') + "，不是 ESP 固件魔数 0xE9。请删掉重读。") -ForegroundColor Red
        return 1
    }
    Write-Ok ("内容检查通过：16MB，首字节 0xE9（ESP 镜像）")
    $hash = (Get-FileHash -Algorithm SHA256 -Path $file).Hash
    Write-Ok ("已写入: " + $item.Name + "  (" + [math]::Round($item.Length / 1MB, 2) + " MB)")
    Write-Ok "SHA256: $hash"

    if (-not $SkipVerify) {
        Write-Step '回读校验（verify）'
        Set-EsptoolTemp
        $rc = Invoke-Esptool -Prefix $esptool -Globals $globals -Subcmd 'verify_flash' -SubArgs @('0', $file)
        Restore-EsptoolTemp
        if ($rc -eq 0) {
            Write-Ok '校验通过：设备内容与备份文件一致'
        } else {
            Write-Host '校验失败！文件可能不完整，请删掉重读一次。' -ForegroundColor Red
        }
    }

    # 附带一张"怎么恢复"的小抄
    $note = Join-Path $OutDir ("stopwatch-stock-" + $stamp + ".txt")
    $exe = $esptool -join ' '
    $restoreV5 = '  ' + $exe + ' --chip esp32s3 -p ' + $Port + ' -b ' + $Baud + ' write-flash 0x0 ' + $item.Name
    $restoreV4 = '  ' + $exe + ' --chip esp32s3 -p ' + $Port + ' -b ' + $Baud + ' write_flash 0x0 ' + $item.Name
    $lines = @(
        'M5Stack StopWatch 原厂固件备份',
        ("时间: " + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss')),
        "端口: $Port  波特率: $Baud",
        # 注意：数组字面量里逗号比 + 结合得更紧，不套括号会被拆成多行
        ("文件: " + $item.Name),
        ("大小: " + $item.Length + " bytes"),
        "SHA256: $hash",
        ('esptool: ' + $exe),
        '',
        '恢复（把 COM 换成实际串口；全局参数要放在子命令前面）：',
        'esptool v5 用连字符:',
        $restoreV5,
        'esptool v4 用下划线:',
        $restoreV4,
        '',
        '注意：write-flash / write_flash 会覆盖整片 flash，包括 NVS 里的配对信息。'
    )
    Set-Content -Path $note -Value $lines -Encoding UTF8
    Write-Ok "恢复说明: $note"
    return 0
}

# ---------------------------------------------------------------- 工程备份

function Backup-Project {
    Write-Step '打包工程源码（排除构建产物）'

    $stage = Join-Path ([System.IO.Path]::GetTempPath()) ("m5sw-snapshot-" + $stamp)
    New-Item -ItemType Directory -Force -Path $stage | Out-Null

    # tools/bin 放的是免安装 esptool（13MB 可执行文件），.tmp 是它每次运行解出来的 _MEI 目录
    # （几百个 DLL）。这些都不该进源码快照。
    $skipDirs = @('.pio', 'build_host', '.zig-cache', 'zig-out', '.git', 'bin', '.tmp')
    $skipExt = @('.exe', '.pdb', '.lib', '.obj', '.ilk', '.bmp', '.bin', '.elf', '.o')

    $files = Get-ChildItem -Path $root -Recurse -File -ErrorAction SilentlyContinue | Where-Object {
        $rel = $_.FullName.Substring($root.Length + 1)
        $parts = $rel -split '\\'
        $badDir = $false
        foreach ($p in $parts) { if ($skipDirs -contains $p) { $badDir = $true } }
        (-not $badDir) -and ($skipExt -notcontains $_.Extension.ToLower())
    }

    $manifest = @()
    foreach ($f in $files) {
        $rel = $f.FullName.Substring($root.Length + 1)
        $target = Join-Path $stage $rel
        $dir = Split-Path -Parent $target
        if (-not (Test-Path $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
        Copy-Item -LiteralPath $f.FullName -Destination $target -Force
        $manifest += ("{0}  {1,8}  {2}" -f (Get-FileHash -Algorithm SHA256 -LiteralPath $f.FullName).Hash, $f.Length, $rel)
    }

    $head = @(
        'M5SW 工程快照',
        ("时间: " + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss')),
        ("文件数: " + $files.Count),
        '',
        'SHA256                                                            字节      相对路径'
    )
    Set-Content -Path (Join-Path $stage 'MANIFEST.txt') -Encoding UTF8 -Value ($head + $manifest)

    $zip = Join-Path $OutDir ("m5sw-OS-" + $stamp + ".zip")
    if (Test-Path $zip) { Remove-Item $zip -Force }

    # 不用 Compress-Archive：PS 5.1 会写成一堆反斜杠路径，换到 macOS/Linux 解压会变成怪文件名。
    # 这里手动写 entry，路径统一用 '/'。
    Add-Type -AssemblyName System.IO.Compression | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem | Out-Null
    $zipStream = [System.IO.File]::Open($zip, [System.IO.FileMode]::Create)
    $archive = New-Object System.IO.Compression.ZipArchive(
        $zipStream, [System.IO.Compression.ZipArchiveMode]::Create, $true)
    try {
        foreach ($f in (Get-ChildItem -Path $stage -Recurse -File)) {
            $rel = $f.FullName.Substring($stage.Length + 1) -replace '\\', '/'
            [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                $archive, $f.FullName, $rel, [System.IO.Compression.CompressionLevel]::Optimal)
        }
    } finally {
        $archive.Dispose()
        $zipStream.Dispose()
    }
    Remove-Item $stage -Recurse -Force

    $item = Get-Item $zip
    Write-Ok ("已打包: " + $item.Name + "  (" + [math]::Round($item.Length / 1KB, 1) + " KB, " + $files.Count + " 个文件)")
    Write-Ok ("SHA256: " + (Get-FileHash -Algorithm SHA256 -Path $zip).Hash)
    return 0
}

# ---------------------------------------------------------------- main

Write-Host ''
Write-Host 'M5SW 备份工具' -ForegroundColor White
Write-Host ("输出目录: " + $OutDir)
Write-Host ''

$rc = 0
if ($What -eq 'Firmware' -or $What -eq 'All') { $rc = Backup-Firmware }
if ($What -eq 'Project' -or $What -eq 'All') { if ((Backup-Project) -ne 0) { $rc = 1 } }

Write-Host ''
if ($rc -eq 0) {
    Write-Host '完成。' -ForegroundColor Green
} else {
    Write-Host '有步骤没成功，见上面的提示。' -ForegroundColor Yellow
}
exit $rc
