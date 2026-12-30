// DfScan.cpp — 三角洲偏移诊断/校准工具（控制台）
// 通过只读驱动 DfReader.sys 读内存，验证 GWorld 扫描、Actor 枚举、
// 坐标/血量/名字/敌我读取，打印报告用于校准 offsets.ini。
//
// 用法：先启动游戏进入训练场/对局，再运行本工具。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <vector>
#include <string>
#include "Memory.hpp"

static const wchar_t* kProc = L"DeltaForceClient-Win64-Shipping.exe";

// GWorld 特征码（来自社区，跨版本稳定）：mov rsi,[rip+disp32] 起始
static const char* kGWorldPattern =
    "48 8B 35 ? ? ? ? EB ? 48 8B 0D ? ? ? ? 0F B6 05 ? ? ? ? 48 89 4D ? 34 ? 80 F1";

// ---- Delta Force 结构偏移（来自社区验证）----
namespace DF {
    constexpr uintptr_t PersistentLevel   = 0xF8;   // UWorld -> ULevel*（加密指针）
    constexpr uintptr_t OwningGameInstance= 0x190;  // UWorld -> UGameInstance*
    constexpr uintptr_t LocalPlayers      = 0x38;   // UGameInstance -> TArray<ULocalPlayer*>
    constexpr uintptr_t PlayerController  = 0x30;   // ULocalPlayer -> APlayerController*
    constexpr uintptr_t AcknowledgedPawn  = 0x3F0;  // APlayerController -> APawn*（加密）
    constexpr uintptr_t PlayerCameraMgr   = 0x408;  // APlayerController -> APlayerCameraManager*（加密）
    constexpr uintptr_t PlayerState       = 0x390;  // APawn -> APlayerState*
    constexpr uintptr_t RootComponent     = 0x180;  // AActor -> USceneComponent*（加密）
    constexpr uintptr_t RelativeLocation  = 0x168;  // USceneComponent -> FVector（明文）
    constexpr uintptr_t HealthComp        = 0xF68;  // ACharacterBase -> UGPHealthDataComponent*
    constexpr uintptr_t HealthSet         = 0x248;  // -> UGPAttributeSetHealth*
    constexpr uintptr_t CurValue          = 0x0C;   // 属性内 CurrentValue
    constexpr uintptr_t HealthAttr        = 0x30;   // Health 属性
    constexpr uintptr_t MaxHealthAttr     = 0x48;   // MaxHealth 属性
    constexpr uintptr_t PlayerNamePrivate = 0x478;  // PlayerState -> FString 名字
    constexpr uintptr_t TeamId            = 0x66C;  // GPPlayerState
    constexpr uintptr_t Camp              = 0x670;  // GPPlayerState
    constexpr uintptr_t BDead             = 0x4B4;  // GPPlayerState
    constexpr uintptr_t IsBot             = 0x39E;  // PlayerState
    // Actor 数组（TArray）在 ULevel 内的位置
    constexpr uintptr_t ActorsData        = 0x98;   // ULevel -> Actors Data 指针
    constexpr uintptr_t ActorsNum         = 0xA0;   // ULevel -> Actors Num
}

// 简单指针解密（独立启动版，非 WeGame）
static inline uintptr_t Dec(uintptr_t p) {
    return (p >> 4) & 0xFFFFFFFFFFFFFFF0ULL;
}

static Memory mem;

static uintptr_t R(uintptr_t a) { return mem.Read<uintptr_t>(a); }
static int32_t   I(uintptr_t a) { return mem.Read<int32_t>(a); }
static float     F(uintptr_t a) { return mem.Read<float>(a); }

// 读 FString（TArray<wchar_t>：Data@0x00, Num@0x08）
static std::wstring ReadFString(uintptr_t addr) {
    uintptr_t data = R(addr + 0x00);
    int32_t num = I(addr + 0x08);
    if (!data || num <= 0 || num > 4096) return L"";
    std::vector<wchar_t> w(num);
    if (!mem.ReadRaw(w.data(), (size_t)num * sizeof(wchar_t), data)) return L"";
    if (!w.empty() && w.back() == 0) w.pop_back();
    return std::wstring(w.data(), w.size());
}

// 在 .text 里扫描 GWorld 特征码，返回 GWorld 槽位的 RVA
static bool ScanGWorld(uintptr_t base, uintptr_t& outSlot, uintptr_t& outRva) {
    uintptr_t textStart = 0; size_t textSize = 0;
    if (!mem.GetTextSection(textStart, textSize)) {
        printf("[!] 读取 .text 段失败\n");
        return false;
    }
    printf("[*] .text 段: 0x%llX, 大小 0x%llX (%.1f MB)\n",
           (unsigned long long)textStart, (unsigned long long)textSize, textSize / 1048576.0);

    std::vector<uintptr_t> hits;
    mem.ScanRange(hits, textStart, textSize, kGWorldPattern, 16);
    printf("[*] 特征码命中 %d 处\n", (int)hits.size());
    if (hits.empty()) return false;

    // 对每个命中：指令 +3 处是 disp32，GWorld = (hit + 7) + disp32
    for (uintptr_t h : hits) {
        int32_t disp = I(h + 3);
        uintptr_t slot = h + 7 + (uintptr_t)(int64_t)disp;
        uintptr_t rva = slot - base;
        // 合理性：slot 应指向已提交内存，rva 应在模块大小内
        if (rva < 0x40000000) { // 粗筛
            outSlot = slot; outRva = rva;
            printf("[+] GWorld 槽位 = 0x%llX (RVA 0x%llX)\n",
                   (unsigned long long)slot, (unsigned long long)rva);
            return true;
        }
    }
    // 没通过粗筛也返回第一个
    uintptr_t h = hits[0];
    int32_t disp = I(h + 3);
    outSlot = h + 7 + (uintptr_t)(int64_t)disp;
    outRva = outSlot - base;
    printf("[+] GWorld 槽位 = 0x%llX (RVA 0x%llX) [未粗筛]\n",
           (unsigned long long)outSlot, (unsigned long long)outRva);
    return true;
}

int main() {
    SetConsoleOutputCP(CP_UTF8);
    printf("==== DeltaForceESP 偏移诊断工具 ====\n\n");

    if (!mem.AttachByName(kProc)) {
        printf("[!] 未找到进程 %ls —— 请先启动游戏进入训练场/对局。\n", kProc);
        return 1;
    }
    mem.SetReaderKind(ReaderKind::kDriver);
    if (!mem.OpenDriver()) {
        printf("[!] 打开驱动 \\\\.\\DfReader 失败（驱动没加载？sc start DfReader）\n");
        return 1;
    }
    printf("[*] PID=%u  模块基址=0x%llX\n", mem.pid(), (unsigned long long)mem.base());
    if (!mem.base()) { printf("[!] 模块基址为 0（Toolhelp 被拦？）\n"); }

    // 测试驱动读：读模块 DOS头
    IMAGE_DOS_HEADER dos{};
    bool dosOk = mem.ReadRaw(&dos, sizeof(dos), mem.base());
    printf("[*] 驱动读 DOS 头: %s (magic=0x%X)\n", dosOk ? "OK" : "FAIL", dos.e_magic);
    if (!dosOk) { printf("[!] 驱动读取失败，退出。\n"); return 1; }

    // 1) 扫描 GWorld
    uintptr_t gWorldSlot = 0, gWorldRva = 0;
    if (!ScanGWorld(mem.base(), gWorldSlot, gWorldRva)) {
        printf("[!] GWorld 扫描失败。\n"); return 1;
    }

    // 2) 读 UWorld
    uintptr_t uWorld = R(gWorldSlot);
    printf("[*] UWorld = 0x%llX\n", (unsigned long long)uWorld);
    if (!uWorld) { printf("[!] UWorld 为空。\n"); return 1; }

    // 3) PersistentLevel（加密指针，需 Dec）
    uintptr_t pLevelEnc = R(uWorld + DF::PersistentLevel);
    uintptr_t pLevel = Dec(pLevelEnc);
    printf("[*] PersistentLevel(加密)=0x%llX -> 解密=0x%llX\n",
           (unsigned long long)pLevelEnc, (unsigned long long)pLevel);

    // 4) Actor 数组
    uintptr_t actorsData = R(pLevel + DF::ActorsData);
    int32_t actorsNum = I(pLevel + DF::ActorsNum);
    printf("[*] Actors: Data=0x%llX  Num=%d\n",
           (unsigned long long)actorsData, actorsNum);

    // 5) 相机链（GWorld -> GameInstance -> LocalPlayers）
    uintptr_t gInstance = R(uWorld + DF::OwningGameInstance);
    printf("[*] OwningGameInstance = 0x%llX\n", (unsigned long long)gInstance);
    uintptr_t lpArray = gInstance + DF::LocalPlayers;
    int32_t lpNum = I(lpArray + 0x08);
    uintptr_t lpData = R(lpArray + 0x00);
    printf("[*] LocalPlayers: Num=%d Data=0x%llX\n", lpNum, (unsigned long long)lpData);
    uintptr_t localPlayer = lpData ? R(lpData) : 0;
    uintptr_t playerCtrl = localPlayer ? R(localPlayer + DF::PlayerController) : 0;
    uintptr_t camMgrEnc = playerCtrl ? R(playerCtrl + DF::PlayerCameraMgr) : 0;
    uintptr_t camMgr = Dec(camMgrEnc);
    printf("[*] LocalPlayer=0x%llX  PlayerController=0x%llX  CameraMgr(解密)=0x%llX\n",
           (unsigned long long)localPlayer, (unsigned long long)playerCtrl,
           (unsigned long long)camMgr);

    // 尝试读相机 POV（Viewtarget 偏移按版本不同，试两个候选）
    if (camMgr) {
        const uintptr_t cand[] = { 0x2DEC0, 0x31DA0, 0x34A0 };
        for (uintptr_t vt : cand) {
            uintptr_t pov = camMgr + vt + 0x10;
            float fov = F(pov + 0x18);
            float px = F(pov + 0x00), py = F(pov + 0x04), pz = F(pov + 0x08);
            printf("    [相机候选 +0x%llX] FOV=%.1f  Loc=(%.0f,%.0f,%.0f)\n",
                   (unsigned long long)vt, fov, px, py, pz);
        }
    }

    // 6) 枚举 Actor，打印前若干样本
    if (actorsData && actorsNum > 0 && actorsNum < 30000) {
        int shown = 0, withPos = 0, withHp = 0;
        printf("\n---- Actor 样本（前 400 个里统计）----\n");
        for (int32_t i = 0; i < actorsNum && shown < 15; ++i) {
            uintptr_t actor = R(actorsData + i * 8);
            if (!actor) continue;

            uintptr_t ps = R(actor + DF::PlayerState);
            bool isBot = ps ? (mem.Read<uint8_t>(ps + DF::IsBot) != 0) : false;
            bool dead  = ps ? (mem.Read<uint8_t>(ps + DF::BDead) != 0) : false;
            int teamId = ps ? I(ps + DF::TeamId) : -1;
            int camp   = ps ? I(ps + DF::Camp) : -1;
            std::wstring name = ps ? ReadFString(ps + DF::PlayerNamePrivate) : L"";

            uintptr_t rootEnc = R(actor + DF::RootComponent);
            uintptr_t root = Dec(rootEnc);
            float x=0,y=0,z=0; bool hasPos=false;
            if (root) {
                x = F(root + DF::RelativeLocation + 0x00);
                y = F(root + DF::RelativeLocation + 0x04);
                z = F(root + DF::RelativeLocation + 0x08);
                if (x*x+y*y+z*z > 1.f && x*x+y*y+z*z < 1e12f) hasPos = true;
            }

            float hp=-1, mhp=-1;
            uintptr_t hc = R(actor + DF::HealthComp);
            if (hc) {
                uintptr_t hs = R(hc + DF::HealthSet);
                if (hs) {
                    hp = F(hs + DF::HealthAttr + DF::CurValue);
                    mhp = F(hs + DF::MaxHealthAttr + DF::CurValue);
                }
            }

            if (hasPos) withPos++;
            if (hp > 0) withHp++;

            if (shown < 15) {
                printf("  [%3d] actor=0x%llX bot=%d dead=%d team=%d camp=%d "
                       "pos=(%.0f,%.0f,%.0f) hp=%.0f/%.0f name=%ls\n",
                       i, (unsigned long long)actor, isBot, dead, teamId, camp,
                       x, y, z, hp, mhp, name.c_str());
                shown++;
            }
        }
        printf("\n[*] 统计: 有坐标 %d, 有血 %d (共扫描 %d)\n", withPos, withHp, shown);
    } else {
        printf("[!] Actor 数组无效（Num=%d）—— PersistentLevel/Actors 偏移可能不对。\n", actorsNum);
    }

    printf("\n==== 诊断完成 ====\n");
    return 0;
}