# 日迹 · 构建脚本
# 用法：  pwsh -File .\build.ps1            （自动查找 MSYS2 ucrt64 工具链）
#         pwsh -File .\build.ps1 -Toolchain "D:\msys64\ucrt64\bin"
# 依赖：  MSYS2（ucrt64 环境的 g++ / gcc / windres），无需额外第三方库。
# 产物：  直接生成到项目根目录的「日迹.exe」（单文件、静态链接，可用 -ExeName 改名，如发布包用 Riji.exe）；中间文件放在系统临时目录并在构建成功后清除。
param([string]$Toolchain = "", [string]$ExeName = "日迹.exe")

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location -LiteralPath $root
$outDir = Split-Path -Parent $root

if (-not $Toolchain) {
    $candidates = @(
        "C:\msys64\ucrt64\bin",
        "D:\msys64\ucrt64\bin",
        (Join-Path $env:USERPROFILE "msys64\ucrt64\bin")
    )
    if ($env:MSYS2_UCRT64_BIN) { $candidates = @($env:MSYS2_UCRT64_BIN) + $candidates }
    foreach ($c in $candidates) {
        if (Test-Path (Join-Path $c "g++.exe")) { $Toolchain = $c; break }
    }
}
if (-not $Toolchain -or -not (Test-Path (Join-Path $Toolchain "g++.exe"))) {
    throw "未找到 MSYS2 ucrt64 工具链（g++.exe）。请安装 MSYS2 并执行 pacman -S mingw-w64-ucrt-x86_64-gcc，或用 -Toolchain 指定 bin 目录。"
}
$env:PATH = "$Toolchain;$env:PATH"

$obj = Join-Path $env:TEMP "riji-build-obj"
if (Test-Path $obj) { Remove-Item $obj -Recurse -Force }
New-Item -ItemType Directory -Force -Path $obj | Out-Null

$cxx = @("-std=c++20", "-O2", "-DUNICODE", "-D_UNICODE", "-D_WIN32_WINNT=0x0A00", "-DWINVER=0x0A00", "-municode", "-mwindows", "-Isrc")
$units = @("util", "ui", "theme", "db", "wallpaper", "main", "widget", "main_window")

Write-Host "[1/4] 编译 C++ 源码 ..."
foreach ($u in $units) {
    & g++ @cxx -c "src\$u.cpp" -o "$obj\$u.o"
    if ($LASTEXITCODE -ne 0) { throw "编译 src\$u.cpp 失败" }
}

Write-Host "[2/4] 编译静态链接垫片 ..."
& gcc -O2 -c "src\toolchain_compat.c" -o "$obj\toolchain_compat.o"
if ($LASTEXITCODE -ne 0) { throw "编译 toolchain_compat.c 失败" }

Write-Host "[3/4] 编译资源（图标与清单）..."
& windres -i "src\app.rc" -o "$obj\app.res" -O coff
if ($LASTEXITCODE -ne 0) { throw "windres 编译 app.rc 失败" }

Write-Host "[4/4] 链接 $ExeName ..."
$objs = @($units | ForEach-Object { "$obj\$_.o" }) + @("$obj\toolchain_compat.o", "$obj\app.res")
$libs = @("-lgdiplus", "-lole32", "-luuid", "-lshell32", "-luser32", "-lgdi32", "-ladvapi32", "-ldwmapi", "-lcomdlg32", "-lwtsapi32")
& g++ -municode -mwindows -static -static-libgcc -static-libstdc++ -s @objs -o "$obj\Riji.exe" @libs
if ($LASTEXITCODE -ne 0) { throw "链接失败" }

$out = Join-Path $outDir $ExeName
Copy-Item -LiteralPath "$obj\Riji.exe" -Destination $out -Force
Remove-Item $obj -Recurse -Force -ErrorAction SilentlyContinue

$exe = Get-Item -LiteralPath $out
Write-Host ("构建完成：{0}（{1:N0} 字节）" -f $exe.FullName, $exe.Length)