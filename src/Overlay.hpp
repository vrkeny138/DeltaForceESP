// Overlay.hpp — D3D11 + ImGui 透明置顶窗口，负责把 ESP 画到屏幕上
#ifndef NOMINMAX
#define NOMINMAX
#endif
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <string>
#include <vector>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "Math.hpp"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "dxgi.lib")

// wchar → UTF-8（ImGui 的 AddText 只吃 UTF-8）
inline std::string ToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string s((size_t)len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], len, nullptr, nullptr);
    return s;
}

class Overlay {
public:
    bool Init(HWND hTarget, int width, int height) {
        target_ = hTarget;
        w_ = width; h_ = height;

        // 创建设备与交换链
        DXGI_SWAP_CHAIN_DESC sd{};
        sd.BufferCount = 2;
        sd.BufferDesc.Width = width;
        sd.BufferDesc.Height = height;
        sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow = hTarget;
        sd.SampleDesc.Count = 1;
        sd.Windowed = TRUE;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

        IDXGIFactory* factory = nullptr;
        D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
            nullptr, 0, D3D11_SDK_VERSION, &sd, &swap_, &device_, nullptr, &context_);
        if (!device_) return false;
        if (factory) factory->Release();

        // 渲染目标视图
        ID3D11Texture2D* backBuffer = nullptr;
        swap_->GetBuffer(0, __uuidof(ID3D11Texture2D), (LPVOID*)&backBuffer);
        device_->CreateRenderTargetView(backBuffer, nullptr, &rtv_);
        backBuffer->Release();

        // ImGui
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        ImGui::StyleColorsDark();

        // 加载支持中文的字体（微软雅黑），否则"敌人"等中文显示不出来。
        // 想换字体改这里的路径即可。
        ImFontConfig fontCfg;
        fontCfg.SizePixels = 16.0f;
        const char* fontPath = "C:\\Windows\\Fonts\\msyh.ttc";
        if (GetFileAttributesA(fontPath) != INVALID_FILE_ATTRIBUTES) {
            io.Fonts->AddFontFromFileTTF(fontPath, 16.0f, &fontCfg,
                io.Fonts->GetGlyphRangesChineseFull());
        }
        io.Fonts->Build();

        ImGui_ImplWin32_Init(hTarget);
        ImGui_ImplDX11_Init(device_, context_);

        return true;
    }

    void Shutdown() {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        if (rtv_) rtv_->Release();
        if (swap_) swap_->Release();
        if (context_) context_->Release();
        if (device_) device_->Release();
    }

    // 每帧开始
    void BeginFrame() {
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
    }

    // 每帧结束并呈现（背景清成黑色，配合颜色键透明）
    void EndFrame() {
        ImGui::Render();
        const float clear[4] = { 0.f, 0.f, 0.f, 1.f }; // 黑色（颜色键→透明）
        context_->ClearRenderTargetView(rtv_, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        swap_->Present(1, 0);
    }

    // ---------- 绘制原语（供 ESP 调用） ----------
    // 用背景绘制列表：无需创建 ImGui 窗口即可绘制（后续加菜单时菜单会盖在它上面）。
    ImDrawList* DrawList() { return ImGui::GetBackgroundDrawList(); }

    // 屏幕空间方框
    void DrawBox(Vector2 p1, Vector2 p2, ImU32 color, float thickness = 1.5f) {
        auto* dl = DrawList();
        if (!dl) return;
        float minX = (p1.x < p2.x) ? p1.x : p2.x, minY = (p1.y < p2.y) ? p1.y : p2.y;
        float maxX = (p1.x > p2.x) ? p1.x : p2.x, maxY = (p1.y > p2.y) ? p1.y : p2.y;
        dl->AddRect(ImVec2(minX, minY), ImVec2(maxX, maxY), color, 0.0f, 0, thickness);
    }

    void DrawLine(Vector2 a, Vector2 b, ImU32 color, float thickness = 1.2f) {
        auto* dl = DrawList();
        if (dl) dl->AddLine(ImVec2(a.x, a.y), ImVec2(b.x, b.y), color, thickness);
    }

    // 文字（带阴影提高可读性）。阴影用深灰而非纯黑，避免被颜色键透明掉。
    void DrawText(Vector2 pos, const std::wstring& text, ImU32 color, float size = 15.f) {
        auto* dl = DrawList();
        if (!dl) return;
        std::string utf8 = ToUtf8(text);
        if (utf8.empty()) return;
        ImFont* font = ImGui::GetIO().Fonts->Fonts.Size > 0 ? ImGui::GetIO().Fonts->Fonts[0] : nullptr;
        ImVec2 p1(pos.x + 1, pos.y + 1);
        ImVec2 p2(pos.x, pos.y);
        if (font) {
            dl->AddText(font, size, p1, IM_COL32(25, 25, 25, 210), utf8.c_str());
            dl->AddText(font, size, p2, color, utf8.c_str());
        } else {
            dl->AddText(p1, IM_COL32(25, 25, 25, 210), utf8.c_str());
            dl->AddText(p2, color, utf8.c_str());
        }
    }

    // 血条（画在方框右侧的竖直条）
    void DrawHealthBar(Vector2 boxRightTop, float boxHeight, float ratio, ImU32 fillColor) {
        auto* dl = DrawList();
        if (!dl || ratio <= 0) return;
        float barW = 3.f;
        float x = boxRightTop.x + 2.f;
        float yTop = boxRightTop.y;
        float filled = boxHeight * ratio;
        dl->AddRectFilled(ImVec2(x, yTop), ImVec2(x + barW, yTop + boxHeight), IM_COL32(0, 0, 0, 160));
        dl->AddRectFilled(ImVec2(x, yTop + boxHeight - filled), ImVec2(x + barW, yTop + boxHeight), fillColor);
    }

    int width()  const { return w_; }
    int height() const { return h_; }

private:
    HWND          target_ = nullptr;
    int           w_ = 0, h_ = 0;
    ID3D11Device* device_ = nullptr;
    ID3D11DeviceContext* context_ = nullptr;
    IDXGISwapChain* swap_ = nullptr;
    ID3D11RenderTargetView* rtv_ = nullptr;
};