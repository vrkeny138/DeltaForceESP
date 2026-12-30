// main.cpp — 入口：创建透明置顶点击穿透窗口 + 主循环
// 外部只读透视：独立进程，不注入游戏。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#include <cstdio>
#include "Memory.hpp"
#include "Config.hpp"
#include "SDK.hpp"
#include "Overlay.hpp"
#include "ESP.hpp"
#include "Math.hpp"

// 游戏进程名（三角洲 PC 端）
static const std::wstring kProcName = L"DeltaForceClient-Win64-Shipping.exe";

static Overlay  g_overlay;
static Memory   g_mem;
static Esp*     g_esp = nullptr;
static Offsets  g_offsets;
static bool     g_espOn = true;

// 窗口过程（最小）
static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    return DefWindowProcW(h, msg, w, l);
}

// 取主屏分辨率
static void GetScreenSize(int& w, int& h) {
    w = GetSystemMetrics(SM_CXSCREEN);
    h = GetSystemMetrics(SM_CYSCREEN);
}

int APIENTRY wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int) {
    // 1) 加载配置
    Config cfg;
    cfg.Load(L"config/offsets.ini");
    cfg.ApplyTo(g_offsets);

    // 2) 附加游戏进程
    if (!g_mem.AttachByName(kProcName)) {
        MessageBoxW(nullptr, L"未找到三角洲进程。\n请先启动游戏（进入训练场/对局）再开挂。",
            L"DeltaForceESP", MB_OK | MB_ICONWARNING);
        return 1;
    }
    // 三角洲被 ACE 保护时，RPM 可能读不到；此时按 README 切到读驱动。
    g_mem.SetReaderKind(ReaderKind::kUserRpm);

    // 3) 创建覆盖窗口（透明 + 置顶 + 点击穿透）
    int sw, sh; GetScreenSize(sw, sh);

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"DFEspOverlay";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    // 扩展样式：分层(透明) + 点击穿透 + 置顶 + 不在任务栏
    DWORD exStyle = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW;
    HWND hwnd = CreateWindowExW(exStyle, L"DFEspOverlay", L"DeltaForceESP",
        WS_POPUP, 0, 0, sw, sh, nullptr, nullptr, hInst, nullptr);
    if (!hwnd) return 1;

    // 颜色键透明：把黑色(RGB 0,0,0)设为透明色，背景露出游戏画面，ESP 用非黑颜色绘制故可见。
    // （这是最简单可靠的外部覆盖透明方式；要逐像素半透明可后续换 DWM/UpdateLayeredWindow 方案）
    SetLayeredWindowAttributes(hwnd, RGB(0, 0, 0), 0, LWA_COLORKEY);

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    // 4) 初始化 D3D11 + ImGui 覆盖层
    if (!g_overlay.Init(hwnd, sw, sh)) {
        MessageBoxW(nullptr, L"D3D11 初始化失败。", L"DeltaForceESP", MB_OK);
        return 1;
    }

    // 5) ESP
    Esp esp(g_mem, g_offsets);
    EspSettings st; // 默认设置
    esp.SetSettings(st);
    g_esp = &esp;

    CameraCache cam;
    bool lastInsert = false;

    // 6) 主循环
    MSG msg{};
    while (true) {
        // 处理窗口消息（非阻塞）
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) goto cleanup;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        // 热键（窗口是点击穿透的，用异步键状态）：INSERT 开关透视，END 退出
        bool insertNow = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
        if (insertNow && !lastInsert) g_espOn = !g_espOn;
        lastInsert = insertNow;
        if (GetAsyncKeyState(VK_END) & 0x8000) break;

        // 读取本地相机（供投影用）
        cam = CameraCache{};
        ReadLocalCamera(g_mem, g_offsets, cam);

        g_overlay.BeginFrame();
        if (g_espOn) {
            g_esp->Render(g_overlay, cam);
        }
        g_overlay.EndFrame();

        Sleep(1); // 限制占用（VSync 已在 Present 里）
    }

cleanup:
    g_overlay.Shutdown();
    DestroyWindow(hwnd);
    UnregisterClassW(L"DFEspOverlay", hInst);
    return 0;
}