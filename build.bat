@echo off
rem build.bat — 用 MinGW-w64 (g++) 把程序编译成单个 exe（静态链接，无 DLL 依赖，含图标）
rem 用法：双击运行，或在命令行执行。自动探测下列位置的 g++.exe：
rem   1) PATH 中的 g++
rem   2) Dev-C++ 自带的 MinGW64（E:\Dev-Cpp\MinGW64\bin）
rem   3) _toolchain\mingw64\bin（WinLibs 解压到 _toolchain）
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "GPP="
for /f "delims=" %%A in ('where g++ 2^>nul') do if not defined GPP set "GPP=%%A"
if not defined GPP if exist "E:\Dev-Cpp\MinGW64\bin\g++.exe" set "GPP=E:\Dev-Cpp\MinGW64\bin\g++.exe"
if not defined GPP if exist "%~dp0_toolchain\mingw64\bin\g++.exe" set "GPP=%~dp0_toolchain\mingw64\bin\g++.exe"
if not defined GPP if exist "%~dp0_toolchain\bin\g++.exe" set "GPP=%~dp0_toolchain\bin\g++.exe"

if not defined GPP (
    echo [错误] 未找到 g++ 编译器。
    echo 请安装 MinGW-w64 并把 g++ 加入 PATH，或把 WinLibs 解压到 _toolchain 目录。
    exit /b 1
)

for %%I in ("%GPP%") do set "GD=%%~dpI"
set "WRES=%GD%windres.exe"
if not exist "%WRES%" (
    echo [错误] 未找到 windres.exe（应与 g++ 在同一目录）。
    exit /b 1
)

echo 使用编译器: %GPP%
echo 正在编译资源（图标）...
"%WRES%" -i hzip.rc -O coff -o hzip_res.o
if errorlevel 1 (
    echo [失败] 资源编译出错。
    exit /b 1
)

echo 正在编译程序（静态链接，生成单文件 exe）...
"%GPP%" -std=c++11 -O2 -DUNICODE -D_UNICODE ^
    -static -static-libgcc -static-libstdc++ -mwindows ^
    src\main.cpp src\mainwindow.cpp src\compressor.cpp src\huffman.cpp src\bitstream.cpp src\stroke_table.cpp ^
    hzip_res.o ^
    -o hzip.exe ^
    -lgdiplus -luuid -lcomctl32 -lcomdlg32 -lshell32 -lgdi32 -luser32 -ladvapi32

if errorlevel 1 (
    echo [失败] 编译出错，请检查上面的错误信息。
    exit /b 1
)

echo [成功] 已生成 hzip.exe（单文件，无需任何 DLL，拷到任意 Windows 电脑双击即可运行）。
