// Config.hpp — 读取 config/offsets.ini
// 用极简 INI 解析，避免引入额外依赖。格式见 config/offsets.ini。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#pragma once
#include <string>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <cstdint>
#include <shlwapi.h>
#include "SDK.hpp"

// 去掉首尾空白
static inline std::string Trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// 把 "0x1A0" / "416" 解析成 uintptr_t
static inline uintptr_t ParseNum(const std::string& s) {
    std::string t = Trim(s);
    if (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X'))
        return (uintptr_t)std::stoull(t.substr(2), nullptr, 16);
    return (uintptr_t)std::stoull(t, nullptr, 10);
}

class Config {
public:
    // 从文件加载偏移。返回 false 表示文件不存在（用默认值）。
    bool Load(const std::wstring& path) {
        std::ifstream f(path);
        if (!f.is_open()) return false;

        std::string line;
        while (std::getline(f, line)) {
            std::string t = Trim(line);
            if (t.empty() || t[0] == ';' || t[0] == '#') continue;
            size_t eq = t.find('=');
            if (eq == std::string::npos) continue;
            std::string key = Trim(t.substr(0, eq));
            std::string val = Trim(t.substr(eq + 1));
            // 去掉行尾注释
            size_t cc = val.find(';');
            if (cc != std::string::npos) val = Trim(val.substr(0, cc));
            map_[key] = val;
        }
        return true;
    }

    // 填充 Offsets。SDK.hpp 里已带跨版本稳定的默认值；
    // ini 只需覆盖构建相关的项（GWorld、CameraViewTarget 等）。
    // g_or(key, def)：ini 有且非空则解析覆盖，否则用默认。
    void ApplyTo(Offsets& o) const {
        auto g_or = [&](const char* k, uintptr_t def) -> uintptr_t {
            auto it = map_.find(k);
            if (it == map_.end() || it->second.empty()) return def;
            return ParseNum(it->second);
        };
        // 构建相关（运行时扫描会优先覆盖 GWorld）
        o.GWorld           = g_or("GWorld", o.GWorld);
        o.CameraViewTarget = g_or("CameraViewTarget", o.CameraViewTarget);
        o.POVInsideView    = g_or("POVInsideView", o.POVInsideView);

        // UE4 结构偏移（默认已稳定，ini 可覆盖以便调试）
        o.PersistentLevel    = g_or("PersistentLevel", o.PersistentLevel);
        o.OwningGameInstance = g_or("OwningGameInstance", o.OwningGameInstance);
        o.ActorsData         = g_or("ActorsData", o.ActorsData);
        o.ActorsNum          = g_or("ActorsNum", o.ActorsNum);
        o.RootComponent      = g_or("RootComponent", o.RootComponent);
        o.PlayerState        = g_or("PlayerState", o.PlayerState);
        o.RelativeLocation   = g_or("RelativeLocation", o.RelativeLocation);
        o.HealthComp         = g_or("HealthComp", o.HealthComp);
        o.HealthSet          = g_or("HealthSet", o.HealthSet);
        o.HealthAttr         = g_or("HealthAttr", o.HealthAttr);
        o.MaxHealthAttr      = g_or("MaxHealthAttr", o.MaxHealthAttr);
        o.CurValue           = g_or("CurValue", o.CurValue);
        o.PlayerNamePrivate  = g_or("PlayerNamePrivate", o.PlayerNamePrivate);
        o.TeamId             = g_or("TeamId", o.TeamId);
        o.Camp               = g_or("Camp", o.Camp);
        o.BDead              = g_or("BDead", o.BDead);
        o.IsBot              = g_or("IsBot", o.IsBot);
        o.LocalPlayers       = g_or("LocalPlayers", o.LocalPlayers);
        o.PlayerController   = g_or("PlayerController", o.PlayerController);
        o.PlayerCameraMgr    = g_or("PlayerCameraMgr", o.PlayerCameraMgr);
        o.AcknowledgedPawn   = g_or("AcknowledgedPawn", o.AcknowledgedPawn);
    }

    const std::unordered_map<std::string, std::string>& map() const { return map_; }

private:
    std::unordered_map<std::string, std::string> map_;
};