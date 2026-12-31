// main.cpp — Win32 程序入口（无 Qt 依赖）

#include "mainwindow.h"

#include <windows.h>
#include <shellapi.h>

// 用 WinMain（ANSI 入口）以兼容老版本 MinGW（无需 -municode）。
// 界面内部全部用宽字符 API（W 系列），与入口点无关。
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPSTR /*lpCmdLine*/, int nCmdShow) {
    MainWindow window;
    if (!window.create(hInstance, nCmdShow)) {
        MessageBoxW(nullptr, L"窗口创建失败", L"错误", MB_ICONERROR);
        return 1;
    }

    // 双击关联的 .hzip（或把文件拖到 exe 上）时，打开命令行传入的路径
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        if (argc >= 2) window.openFile(argv[1]);
        LocalFree(argv);
    }

    return window.run();
}
