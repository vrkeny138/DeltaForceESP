// ESP.hpp — 核心透视逻辑：遍历 Actor → 找敌人 → 读坐标/血量/名字 → 画
#ifndef NOMINMAX
#define NOMINMAX
#endif
#pragma once
#include <vector>
#include <string>
#include <cwchar>
#include <cmath>
#include "Memory.hpp"
#include "SDK.hpp"
#include "Overlay.hpp"
#include "Math.hpp"

// 透视配置（可在菜单里改，这里先用默认值）
struct EspSettings {
    bool  showBox     = true;
    bool  showName    = true;
    bool  showHealth  = true;
    bool  showDistance= true;
    float boxHeightCm = 180.f;    // 角色高度（厘米），用于估算方框上下
    float boxWidthRatio= 0.38f;   // 方框宽 = 高 * 该比例
    float maxDistMeters= 300.f;   // 最远显示距离（米）
    bool  teamCheck   = true;     // 敌我过滤（按 Camp/TeamId）
    bool  hideDead    = true;     // 隐藏倒地/死亡
    ImU32 enemyColor  = IM_COL32(255, 60, 60, 230);   // 敌人：红
    ImU32 nameColor   = IM_COL32(255, 255, 255, 230);
    ImU32 distColor   = IM_COL32(120, 220, 120, 230);
    ImU32 healthHigh  = IM_COL32(80, 220, 80, 230);
    ImU32 healthLow   = IM_COL32(230, 60, 60, 230);
};

// ---- 三角洲指针解密（独立启动版）：右移4位 + 清低4位 ----
static inline uintptr_t DfDec(uintptr_t p) {
    return (p >> 4) & 0xFFFFFFFFFFFFFFF0ULL;
}

// 读 GWorld 槽（base + GWorldRVA）得到 UWorld*
static inline uintptr_t ReadUWorld(Memory& mem, const Offsets& off) {
    if (!off.GWorld || !mem.base()) return 0;
    return mem.Read<uintptr_t>(mem.base() + off.GWorld);
}

// 读 FString（TArray<wchar_t>：Data@0x00, Num@0x08）
static inline std::wstring ReadFStringAt(Memory& mem, uintptr_t addr) {
    uintptr_t data = mem.Read<uintptr_t>(addr + 0x00);
    int32_t num = mem.Read<int32_t>(addr + 0x08);
    if (!data || num <= 0 || num > 4096) return L"";
    std::vector<wchar_t> w((size_t)num);
    if (!mem.ReadRaw(w.data(), (size_t)num * sizeof(wchar_t), data)) return L"";
    if (!w.empty() && w.back() == 0) w.pop_back();
    return std::wstring(w.data(), w.size());
}

// ---------- 读取本地相机 ----------
// 链路：GWorld -> OwningGameInstance -> LocalPlayers[0] -> PlayerController
//       -> PlayerCameraManager(解密) -> POV(PCM + ViewTarget + POVInsideView)
inline bool ReadLocalCamera(Memory& mem, const Offsets& off, CameraCache& cam) {
    cam = CameraCache{};
    uintptr_t uWorld = ReadUWorld(mem, off);
    if (!uWorld) return false;

    // UWorld -> UGameInstance
    uintptr_t gInstance = mem.Read<uintptr_t>(uWorld + off.OwningGameInstance);
    if (!gInstance) return false;

    // GameInstance -> LocalPlayers[0]（TArray：Data@0, Num@8）
    uintptr_t lpArray = gInstance + off.LocalPlayers;
    int32_t lpNum = mem.Read<int32_t>(lpArray + 0x08);
    uintptr_t lpData = mem.Read<uintptr_t>(lpArray + 0x00);
    if (lpNum <= 0 || !lpData) return false;
    uintptr_t localPlayer = mem.Read<uintptr_t>(lpData);
    if (!localPlayer) return false;

    // LocalPlayer -> PlayerController
    uintptr_t controller = mem.Read<uintptr_t>(localPlayer + off.PlayerController);
    if (!controller) return false;

    // PlayerController -> PlayerCameraManager（加密指针，解密）
    uintptr_t camMgr = DfDec(mem.Read<uintptr_t>(controller + off.PlayerCameraMgr));
    if (!camMgr) return false;

    // POV = PCM + ViewTarget + POVInsideView
    uintptr_t pov = camMgr + off.CameraViewTarget + off.POVInsideView;
    FMinimalViewInfo mvi{};
    mvi.Location.X = mem.Read<float>(pov + 0x00);
    mvi.Location.Y = mem.Read<float>(pov + 0x04);
    mvi.Location.Z = mem.Read<float>(pov + 0x08);
    mvi.Rotation.Pitch = mem.Read<float>(pov + 0x0C);
    mvi.Rotation.Yaw   = mem.Read<float>(pov + 0x10);
    mvi.Rotation.Roll  = mem.Read<float>(pov + 0x14);
    mvi.FOV = mem.Read<float>(pov + 0x18);

    // 合法性：FOV 应在合理范围，坐标非离谱值
    if (mvi.FOV < 10.f || mvi.FOV > 150.f) return false;
    if (std::fabs(mvi.Location.X) > 1e7f || std::fabs(mvi.Location.Z) > 1e7f) return false;

    cam.Location = { mvi.Location.X, mvi.Location.Y, mvi.Location.Z };
    cam.Rotation = { mvi.Rotation.Pitch, mvi.Rotation.Yaw, mvi.Rotation.Roll };
    cam.FOV = mvi.FOV;
    cam.valid = true;
    return true;
}

class Esp {
public:
    Esp(Memory& mem, const Offsets& off) : mem_(mem), off_(off) {}

    void SetSettings(const EspSettings& s) { settings_ = s; }

    // 每帧调用：收集实体并绘制（cam 由外部 ReadLocalCamera 读好传入）
    void Render(Overlay& ov, const CameraCache& cam) {
        std::vector<Entity> entities = CollectEntities(cam);
        for (auto& e : entities) {
            if (!e.valid) continue;
            DrawEntity(ov, cam, e);
        }
    }

private:
    // ---------- 收集实体（敌人） ----------
    std::vector<Entity> CollectEntities(const CameraCache& cam) {
        std::vector<Entity> out;
        if (!off_.GWorld || !off_.Actors || !off_.ActorCount || !off_.ActorPtrs) return out;

        uintptr_t gWorld = mem_.Read<uintptr_t>(off_.GWorld);
        if (!gWorld) return out;

        uintptr_t persistentLevel = mem_.ReadPtr(gWorld, { off_.PersistentLevel });
        if (!persistentLevel) return out;

        // Actors 是 TArray<AActor*>：ArrayNum(数量) 和 Data(数组指针)
        uintptr_t actorsBase = persistentLevel + off_.Actors;
        int32_t count = mem_.Read<int32_t>(actorsBase + off_.ActorCount);
        uintptr_t dataArray = mem_.Read<uintptr_t>(actorsBase + off_.ActorPtrs);
        if (count <= 0 || count > 20000 || !dataArray) return out;

        for (int32_t i = 0; i < count; ++i) {
            uintptr_t actor = mem_.Read<uintptr_t>(dataArray + i * sizeof(uintptr_t));
            if (!actor) continue;

            Entity e;
            e.actor = actor;
            if (!ReadActorPosition(e)) continue;   // 读不到坐标就跳过
            e.valid = true;

            // 敌我/类型过滤：最简版——所有读得到坐标的 Actor 都当敌人显示。
            // 进阶：用 StaticClass / 队伍 ID 过滤（见 README）。
            e.isEnemy = true;

            // 头顶 = 脚底 + 高度
            e.headTop = e.position;
            e.headTop.z += settings_.boxHeightCm;

            // 距离（米）
            e.distance = DistanceMeters(cam.valid ? cam.Location : e.position, e.position);

            // 血量（可选）
            ReadHealth(e);

            // 名字（可选）
            ReadName(e);

            out.push_back(std::move(e));
        }
        return out;
    }

    // ---------- 读 Actor 坐标（RootComponent -> ComponentToWorld -> Translation） ----------
    bool ReadActorPosition(Entity& e) {
        if (!off_.ActorRootComp || !off_.ComponentToWorld) return false;

        uintptr_t root = mem_.ReadPtr(e.actor, { off_.ActorRootComp });
        if (!root) return false;

        // ComponentToWorld 是 FTransform。用配置的 Translation 偏移读坐标。
        uintptr_t ctw = root + off_.ComponentToWorld;
        float x = mem_.Read<float>(ctw + off_.TransformTranslation + 0x00);
        float y = mem_.Read<float>(ctw + off_.TransformTranslation + 0x04);
        float z = mem_.Read<float>(ctw + off_.TransformTranslation + 0x08);

        // 基本合法性检查（过滤 0 / 超大值 / NaN）
        if (std::fabs(x) > 1e6f || std::fabs(y) > 1e6f || std::fabs(z) > 1e6f) return false;
        if (x == 0 && y == 0 && z == 0) return false;

        e.position = { x, y, z };
        return true;
    }

    // ---------- 读血量 ----------
    void ReadHealth(Entity& e) {
        if (!off_.HealthComp || !off_.HealthSet) return;
        uintptr_t hc = mem_.ReadPtr(e.actor, { off_.HealthComp });
        if (!hc) return;
        uintptr_t hs = hc + off_.HealthSet;
        float cur = mem_.Read<float>(hs + off_.HealthCur);
        float maxv = mem_.Read<float>(hs + off_.HealthMax);
        if (cur > 0.f) { e.health = cur; e.maxHealth = (maxv > 0.f) ? maxv : cur; }
    }

    // ---------- 读名字（可选，读不到用默认标签） ----------
    void ReadName(Entity& e) {
        e.name = L"敌人"; // 默认标签
        if (!off_.NameField) return;
        // 若三角洲把名字存在某字段，这里按偏移读 FString（int32 长度 + wchar 数组）。
        // 示例：uintptr_t p = mem_.Read<uintptr_t>(e.actor + off_.NameField);
    }

    // ---------- 绘制单个实体 ----------
    void DrawEntity(Overlay& ov, const CameraCache& cam, const Entity& e) {
        if (!cam.valid) return;

        // 投影脚底与头顶
        Vector2 foot, head;
        bool okFoot = WorldToScreen(e.position, cam, foot, ov.width(), ov.height());
        bool okHead = WorldToScreen(e.headTop, cam, head, ov.width(), ov.height());
        if (!okFoot && !okHead) return;
        if (!okHead) head = { foot.x, foot.y - 60.f };
        if (!okFoot) foot = { head.x, head.y + 60.f };

        // 方框宽（按高度比例，屏幕空间近似）
        float boxH = std::fabs(foot.y - head.y);
        float boxW = boxH * settings_.boxWidthRatio;
        if (boxW < 8.f) boxW = 8.f;
        float cx = (foot.x + head.x) * 0.5f;

        Vector2 tl{ cx - boxW * 0.5f, std::min(foot.y, head.y) };
        Vector2 br{ cx + boxW * 0.5f, std::max(foot.y, head.y) };

        // 1) 方框
        if (settings_.showBox) {
            ov.DrawBox(tl, br, settings_.enemyColor, 1.5f);
        }

        // 2) 血条（方框右侧）
        if (settings_.showHealth && e.health > 0.f) {
            float ratio = (e.maxHealth > 0.f) ? (e.health / e.maxHealth) : 1.f;
            ratio = ratio < 0 ? 0 : (ratio > 1 ? 1 : ratio);
            ImU32 hc = (ratio > 0.5f) ? settings_.healthHigh : settings_.healthLow;
            ov.DrawHealthBar({ br.x, tl.y }, boxH, ratio, hc);
        }

        // 3) 名字（方框上方）
        if (settings_.showName) {
            ov.DrawText({ tl.x, tl.y - 18.f }, e.name, settings_.nameColor, 15.f);
        }

        // 4) 距离（方框下方）
        if (settings_.showDistance) {
            wchar_t buf[64];
            swprintf(buf, 64, L"%.0fm", e.distance);
            ov.DrawText({ tl.x, br.y + 3.f }, buf, settings_.distColor, 14.f);
        }
    }

    Memory&        mem_;
    Offsets        off_;
    EspSettings    settings_;
};