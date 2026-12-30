// Math.hpp — 向量 / 矩阵 / 世界坐标→屏幕坐标投影
// 三角洲行动（UE4）外部透视用的基础数学。坐标系为 UE4 左手系：X=前, Y=右, Z=上。
#pragma once
#include <cmath>
#include <cstdint>

#ifndef PI
#define PI 3.14159265358979323846f
#endif
#define DEG2RAD (PI / 180.0f)

// ---------- 2D 向量 ----------
struct Vector2 {
    float x = 0, y = 0;
    Vector2() {}
    Vector2(float _x, float _y) : x(_x), y(_y) {}
};

// ---------- 3D 向量 ----------
struct Vector3 {
    float x = 0, y = 0, z = 0;
    Vector3() {}
    Vector3(float _x, float _y, float _z) : x(_x), y(_y), z(_z) {}

    Vector3 operator+(const Vector3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vector3 operator-(const Vector3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vector3 operator*(float s)        const { return {x * s, y * s, z * s}; }
    float   dot(const Vector3& o)     const { return x * o.x + y * o.y + z * o.z; }
    float   length()                  const { return std::sqrt(x * x + y * y + z * z); }
    Vector3 normalized()             const { float l = length(); return l > 0 ? *this * (1.f / l) : *this; }
};

inline Vector3 cross(const Vector3& a, const Vector3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

// ---------- 相机缓存（UE4 FMinimalViewInfo 的简化） ----------
// 从本地玩家的 CameraCache 读取，用于投影。
struct CameraCache {
    Vector3 Location;   // 相机世界坐标
    Vector3 Rotation;   // 旋转（Pitch, Yaw, Roll），单位：度
    float   FOV = 90.f; // 水平视野角（度），UE4 默认 90
    bool    valid = false;
};

// ---------- 世界坐标 → 屏幕坐标 ----------
// 返回 false 表示目标在相机背后（不绘制）。
// screenW / screenH 为渲染分辨率。
inline bool WorldToScreen(const Vector3& world, const CameraCache& cam,
                          Vector2& out, int screenW, int screenH) {
    if (!cam.valid) return false;

    const float pitch = cam.Rotation.x * DEG2RAD;
    const float yaw   = cam.Rotation.y * DEG2RAD;

    // UE4 由 Rotator 求前/右/上方向向量
    const float cp = std::cos(pitch), sp = std::sin(pitch);
    const float cy = std::cos(yaw),   sy = std::sin(yaw);

    const Vector3 fwd  { cp * cy, cp * sy, sp };   // 前
    const Vector3 right{ -sy, cy, 0.f };           // 右
    const Vector3 up   = cross(fwd, right);        // 上

    const Vector3 d = world - cam.Location;
    const float x = d.dot(right);   // 相机空间 X
    const float y = d.dot(up);      // 相机空间 Y
    const float z = d.dot(fwd);     // 深度（相机空间 Z）

    if (z < 1.0f) return false;    // 在背后或太近

    // 用水平 FOV 求焦距（像素）
    const float fovRad = cam.FOV * DEG2RAD;
    const float focal  = (screenW * 0.5f) / std::tan(fovRad * 0.5f);

    out.x = screenW * 0.5f + (x / z) * focal;
    out.y = screenH * 0.5f - (y / z) * focal;   // 屏幕 Y 向下，取反
    return true;
}

// ---------- 两点世界距离（用于显示距离，单位换算成米） ----------
// UE4 世界单位默认是厘米。若三角洲用了不同比例，改这里的系数即可。
inline float DistanceMeters(const Vector3& a, const Vector3& b) {
    return (a - b).length() / 100.0f;
}