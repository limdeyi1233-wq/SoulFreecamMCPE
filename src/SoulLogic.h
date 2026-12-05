// SoulLogic.h —— 灵魂出窍的纯逻辑（不碰游戏内存，电脑上就能测）
#pragma once

#include <cmath>
#include <cstdint>

namespace soul {

struct Vec3 {
    float x{}, y{}, z{};
};
inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float length(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// 内存布局和游戏 Camera+0x28 一致：x, y, z, w
struct Quat {
    float x{}, y{}, z{}, w{1.f};
};

// 用四元数旋转向量（与游戏 0x11e99cd0 的算法相同：t = 2·(q×v)，v' = v + w·t + q×t）
inline Vec3 rotate(const Quat &q, Vec3 v) {
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 t = cross(u, v) * 2.f;
    return v + t * q.w + cross(u, t);
}

// 游戏里的「前方」是 (0,0,-1) 经相机朝向旋转（常量在 .data 0x14043268）
inline Vec3 forwardOf(const Quat &q) { return rotate(q, {0.f, 0.f, -1.f}); }

// 和游戏自带的飞行相机（CameraAPI vtable 槽 8，0x8a3d730）同一套约定：
// localX / localZ 是相机局部坐标里的水平移动（已取反，前进 = localZ -1），
// vertical 是世界 Y 方向（跳 +1，潜行 -1）
struct Input {
    float localX{};
    float localZ{};
    float vertical{};
};

struct Settings {
    float speed{8.f};         // 格/秒
    float maxDistance{64.f};  // 离身体最远多少格
};

inline bool plausibleWorldPos(Vec3 v) {
    auto ok = [](float f) { return std::isfinite(f) && std::fabs(f) < 3.0e7f; };
    return ok(v.x) && ok(v.y) && ok(v.z) && v.y > -2048.f && v.y < 4096.f &&
           !(v.x == 0.f && v.y == 0.f && v.z == 0.f);
}

// 校验 Camera+0x18 到底是不是位置：连续 N 帧都是合理世界坐标、帧间移动不超过 5 格，
// 而且同一个相机对象。任意一帧不合格就重新数。
class PosValidator {
public:
    static constexpr int kNeeded = 30;

    void feed(const void *camera, Vec3 v) {
        const bool sameCam = camera == mCamera;
        const bool sane = plausibleWorldPos(v);
        const bool smooth = !mHasLast || length(v - mLast) < 5.f;
        if (sameCam && sane && smooth) {
            if (mGood < kNeeded) ++mGood;
        } else {
            mGood = sane ? 1 : 0;
        }
        mCamera = camera;
        mLast = v;
        mHasLast = true;
    }
    [[nodiscard]] bool ok() const { return mGood >= kNeeded; }
    [[nodiscard]] int progress() const { return mGood; }
    void reset() { *this = PosValidator{}; }

private:
    const void *mCamera{};
    Vec3 mLast{};
    bool mHasLast{};
    int mGood{};
};

class Soul {
public:
    [[nodiscard]] bool active() const { return mActive; }
    [[nodiscard]] Vec3 anchor() const { return mAnchor; }
    [[nodiscard]] Vec3 position() const { return mPos; }
    [[nodiscard]] float distance() const { return length(mPos - mAnchor); }

    void start(Vec3 body) {
        mActive = true;
        mAnchor = body;
        mPos = body;
    }
    void stop() { mActive = false; }

    // 每帧调用：按输入移动灵魂，返回要写进相机的坐标
    Vec3 step(const Quat &look, const Input &in, float dt, const Settings &s) {
        if (!mActive) return mPos;
        Vec3 dir = rotate(look, {in.localX, 0.f, in.localZ});
        dir.y += in.vertical;
        const float len = length(dir);
        // 摇杆推一半就半速；超过 1 的（斜推 + 上升）归一化
        if (len > 1e-4f) mPos = mPos + dir * (s.speed * dt / (len > 1.f ? len : 1.f));

        // 拴在身体上：超出半径就拉回边界
        const Vec3 off = mPos - mAnchor;
        const float d = length(off);
        if (s.maxDistance > 0.f && d > s.maxDistance) {
            mPos = mAnchor + off * (s.maxDistance / d);
        }
        return mPos;
    }

private:
    bool mActive{};
    Vec3 mAnchor{};
    Vec3 mPos{};
};

}  // namespace soul
