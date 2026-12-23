param(
    [string]$Compiler = '',
    [switch]$SkipShots
)

# build_host.ps1 - 在 PC 上编译"宿主端"：单元测试 + 界面截图
#
# 不碰固件工具链：这里只编译 core/ ui/ host/ 三块（不需要 ESP32 环境），
# 用来在烧录前先确认界面和逻辑是对的。
#
# 用法:  powershell -ExecutionPolicy Bypass -File .\tools\build_host.ps1
#        .\tools\build_host.ps1 -Compiler "C:\path\to\zig.exe"
#
# 注意：PowerShell 的 param() 必须是脚本第一条语句，别在它前面放别的命令。
# 注意：本文件必须保存为 **UTF-8 with BOM**（PowerShell 5.1 才能正确解析中文注释）。

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

function Find-Compiler {
    if ($Compiler) { return $Compiler }
    if ($env:M5SW_CXX) { return $env:M5SW_CXX }

    foreach ($name in @('g++', 'clang++')) {
        $cmd = Get-Command $name -ErrorAction SilentlyContinue
        if ($cmd) { return $cmd.Source }
    }

    $zig = Get-Command zig -ErrorAction SilentlyContinue
    if ($zig) { return $zig.Source }

    $zigCandidates = @(
        (Join-Path $env:LOCALAPPDATA 'Temp\zig-windows-x86_64-0.13.0\zig.exe'),
        (Join-Path $env:LOCALAPPDATA 'Temp\zig\zig.exe')
    )
    foreach ($p in $zigCandidates) { if (Test-Path $p) { return $p } }
    return ''
}

$cxx = Find-Compiler
if (-not $cxx) {
    Write-Host '找不到 C++ 编译器。装一个 g++/clang++，或用 -Compiler 指定 zig.exe 的路径。' -ForegroundColor Red
    exit 1
}

$isZig = (Split-Path -Leaf $cxx) -like 'zig*'
$compilerArgs = if ($isZig) { @('c++') } else { @() }
if ($isZig) {
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $env:LOCALAPPDATA 'Temp\zig-lc'
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $env:LOCALAPPDATA 'Temp\zig-gc'
}

New-Item -ItemType Directory -Force build_host | Out-Null
New-Item -ItemType Directory -Force build_host\shots | Out-Null

$core = @(
    'src\core\canvas.cpp', 'src\core\font.cpp', 'src\core\dyn_glyphs.cpp',
    'src\core\qr_encode.cpp', 'src\core\glass.cpp', 'src\core\i18n.cpp',
    'src\core\html_text.cpp', 'src\ui\widgets.cpp', 'src\ui\screens.cpp',
    'src\ui\shell.cpp'
)
$flags = @('-std=c++17', '-O2', '-Wall', '-Wextra', '-I', 'src', '-I', 'host')

Write-Host "[1/3] 编译单元测试 ($cxx)" -ForegroundColor Cyan
& $cxx @compilerArgs @flags -o build_host\tests.exe host\tests.cpp @core
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host '[2/3] 运行单元测试' -ForegroundColor Cyan
& .\build_host\tests.exe
if ($LASTEXITCODE -ne 0) { Write-Host '测试未通过' -ForegroundColor Red; exit $LASTEXITCODE }

if ($SkipShots) { exit 0 }

Write-Host '[3/3] 渲染界面截图' -ForegroundColor Cyan
& $cxx @compilerArgs @flags -o build_host\render.exe host\render_main.cpp host\canvas_rgba.cpp @core
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& .\build_host\render.exe build_host\shots
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# BMP -> PNG（只有 Windows 有 System.Drawing，其他平台就留 BMP）
try {
    Add-Type -AssemblyName System.Drawing -ErrorAction Stop
    Get-ChildItem build_host\shots\*.bmp | ForEach-Object {
        $img = [System.Drawing.Image]::FromFile($_.FullName)
        $img.Save(($_.FullName -replace '\.bmp$', '.png'), [System.Drawing.Imaging.ImageFormat]::Png)
        $img.Dispose()
    }
    Write-Host '截图: build_host\shots\*.png' -ForegroundColor Green
} catch {
    Write-Host '截图: build_host\shots\*.bmp（无法转 PNG）' -ForegroundColor Yellow
}
