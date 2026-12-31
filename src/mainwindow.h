// mainwindow.h — Win32 原生主窗口（无 Qt 依赖，单 exe 拎包带走）

#pragma once

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>  // HDROP, DragQueryFile, DragAcceptFiles

#include <cstdint>
#include <string>

class MainWindow {
public:
    MainWindow() = default;
    ~MainWindow();

    bool create(HINSTANCE hInstance, int nCmdShow);
    int  run();

    // 打开命令行传入的文件（双击 .hzip 关联启动时用）
    void openFile(const std::wstring& path);

private:
    static LRESULT CALLBACK sWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    void onCreate(HWND hwnd);
    void onSize(int w, int h);
    void layout(int w, int h);
    void onCommand(int id);
    void onDrop(HDROP drop);

    void setInputFile(const std::wstring& path);
    void chooseFile();
    void startProcessing();
    void pump();

    void generateKey();
    void copyKey();
    void clearKey();
    std::string currentKeyUtf8();
    void updateKeyVisibility();
    void updateModeButtons();
    void associateHzip();
    void unassociateHzip();
    void finishSuccess();
    void paintMain(HDC dc);

    void log(const std::wstring& msg);
    void updateStats(uint64_t orig, uint64_t comp);

    // 宽字符路径的文件读写（用 Windows API，避免窄路径中文乱码）
    static std::string readFileBytes(const std::wstring& path);
    static bool writeFileBytes(const std::wstring& path, const std::string& data);

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HBRUSH cardBrush_ = nullptr;   // 白色卡片底
    HBRUSH keyBrush_ = nullptr;    // 密钥输入框浅灰底
    HBRUSH statsBrush_ = nullptr;  // 统计浅蓝底
    HICON iconBig_ = nullptr;
    HICON iconSmall_ = nullptr;
    ULONG_PTR gdiplusToken_ = 0;
    bool gdiplusReady_ = false;
    RECT leftCard_ = { 0, 0, 0, 0 };
    RECT rightCard_ = { 0, 0, 0, 0 };
    RECT statsBanner_ = { 0, 0, 0, 0 };
    RECT keyEditRect_ = { 0, 0, 0, 0 };

    // 左侧
    HWND dropZone_ = nullptr;
    HWND chooseBtn_ = nullptr;
    HWND fileInfoTitle_ = nullptr;
    HWND fileInfo_ = nullptr;

    // 右侧
    HWND modeTitle_ = nullptr;
    HWND modeCompress_ = nullptr;
    HWND modeDecompress_ = nullptr;
    HWND encryptCheck_ = nullptr;
    HWND keyLabel_ = nullptr;
    HWND keyEdit_ = nullptr;
    HWND startBtn_ = nullptr;
    HWND progress_ = nullptr;
    HWND logTitle_ = nullptr;
    HWND logView_ = nullptr;
    HWND statsLabel_ = nullptr;

    bool compressMode_ = true;
    std::wstring inputPath_;
    std::wstring logText_;
    uint64_t origBytes_ = 0;
    uint64_t hanChars_ = 0;
    uint64_t nonHanChars_ = 0;
};
