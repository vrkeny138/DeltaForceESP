// SDK.hpp — UE4 内存结构 + 偏移表
// 结构体字段按 UE4 常见布局排列；三角洲具体偏移在 config/offsets.ini 里配置，
// 游戏更新后只需改 ini，不用重编译。
#pragma once
#include <cstdint>
#include <string>
#include "Math.hpp"

// ---------- UE4 基础结构（只列出透视要用的部分） ----------

// FVector（世界坐标，厘米）
struct FVector { float X, Y, Z; };

// FRotator（度）
struct FRotator { float Pitch, Yaw, Roll; };

// FMatrix（4x4，行主序，UE4 用）
struct FMatrix { float M[4][4]; };

// FMinimalViewInfo —— 相机 POV（位置/旋转/FOV），投影的核心
struct FMinimalViewInfo {
    FVector   Location;
    FRotator  Rotation;
    float     FOV;            // 水平 FOV（度）
    float     ConditionFrame; // 占位，透视不用
    // 后续字段省略
};

// FCameraCacheEntry —— 相机缓存（含 POV），透视要读它拿相机状态
struct FCameraCacheEntry {
    float          Time;
    FMinimalViewInfo POV;
};

// ---------- 偏移表（全部来自 offsets.ini） ----------
// 三角洲（Delta Force）实测结构偏移。UE4 结构内偏移跨版本稳定（社区验证），
// 只有 GWorld 槽位 RVA 和相机 ViewTarget 偏移会随构建漂移 → 运行时扫描/配置。
struct Offsets {
    // 全局：GWorld 槽位（相对模块基址的 RVA；运行时由特征码扫描填充）
    uintptr_t GWorld = 0;          // UWorld* 全局槽 RVA

    // UWorld
    uintptr_t PersistentLevel    = 0xF8;  // UWorld::PersistentLevel（加密指针）
    uintptr_t OwningGameInstance = 0x190; // UWorld::OwningGameInstance

    // ULevel：Actors TArray（Data 指针 / Num）
    uintptr_t ActorsData = 0x98;  // ULevel::Actors.Data
    uintptr_t ActorsNum  = 0xA0;  // ULevel::Actors.Num

    // AActor
    uintptr_t RootComponent    = 0x180; // AActor::RootComponent（加密指针）
    uintptr_t PlayerState      = 0x390; // APawn::PlayerState

    // USceneComponent
    uintptr_t RelativeLocation = 0x168; // RootComponent 内 FVector（明文坐标）

    // 血量链：AActor -> HealthComp -> HealthSet -> Health/MaxHealth + CurrentValue
    uintptr_t HealthComp    = 0xF68; // ACharacterBase::HealthComp
    uintptr_t HealthSet     = 0x248; // HealthDataComponent::HealthSet
    uintptr_t HealthAttr    = 0x30;  // AttributeSet::Health
    uintptr_t MaxHealthAttr = 0x48;  // AttributeSet::MaxHealth
    uintptr_t CurValue      = 0x0C;  // 属性内 CurrentValue

    // 名字 / 敌我（PlayerState）
    uintptr_t PlayerNamePrivate = 0x478; // PlayerState::PlayerNamePrivate (FString)
    uintptr_t TeamId            = 0x66C; // GPPlayerState::TeamId
    uintptr_t Camp              = 0x670; // GPPlayerState::Camp
    uintptr_t BDead             = 0x4B4; // GPPlayerState::bDead
    uintptr_t IsBot             = 0x39E; // PlayerState::bIsABot

    // 本地相机链（GWorld -> GameInstance -> LocalPlayers -> PC -> PCM）
    uintptr_t LocalPlayers     = 0x38;  // UGameInstance::LocalPlayers (TArray)
    uintptr_t PlayerController = 0x30;  // ULocalPlayer::PlayerController
    uintptr_t PlayerCameraMgr  = 0x408; // APlayerController::PlayerCameraManager（加密）
    uintptr_t AcknowledgedPawn = 0x3F0; // APlayerController::AcknowledgedPawn（加密）

    // 相机 POV：APlayerCameraManager 内 ViewTarget/相机缓存偏移（构建相关，需校准）
    uintptr_t CameraViewTarget = 0x2DEC0; // PCM 内 ViewTarget 偏移（POV = +ViewTarget + 0x10）
    uintptr_t POVInsideView    = 0x10;   // ViewTarget 内 POV 偏移

    // 兼容旧字段（保留避免编译错误，透视不再使用）
    uintptr_t GWorldOld = 0;
};

// 一个"实体"（敌人/物品统一用这个）
struct Entity {
    uintptr_t actor = 0;      // AActor*
    Vector3   position;       // 世界坐标（脚底/根组件）
    Vector3   headTop;        // 头顶（position + 高度）
    float     health = -1.f;  // <0 表示读不到
    float     maxHealth = -1.f;
    float     distance = 0.f; // 米
    std::wstring name;        // 显示名（读不到用默认）
    bool      isEnemy = true; // 敌我判断（可后续扩展）
    bool      valid = false;
};