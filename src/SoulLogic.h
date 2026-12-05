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

// 回到身体的飞回动画：每帧朝目标走「剩余距离的一部分」（指数趋近），
// 但不低于 minSpeed，最多 maxTime 秒，到了就结束。
struct ReturnSettings {
    float rate{10.f};      // 指数趋近速率（1/秒），越大越快
    float minSpeed{6.f};   // 最慢也有这么快（格/秒），避免最后一段磨蹭
    float maxTime{1.5f};   // 超时直接贴回去
    float arriveDist{0.05f};
};

class Soul {
public:
    // active：灵魂在外面（包括正在飞回）；returning：正在飞回
    [[nodiscard]] bool active() const { return mActive; }
    [[nodiscard]] bool returning() const { return mReturning; }
    [[nodiscard]] Vec3 anchor() const { return mAnchor; }
    [[nodiscard]] Vec3 position() const { return mPos; }
    [[nodiscard]] float distance() const { return length(mPos - mAnchor); }

    void start(Vec3 body) {
        mActive = true;
        mReturning = false;
        mAnchor = body;
        mPos = body;
    }
    // 立即结束（换世界等异常情况用）
    void stop() {
        mActive = false;
        mReturning = false;
    }
    // 开始飞回身体；飞回途中再调用 cancelReturn() 可以继续自由飞
    void beginReturn() {
        if (mActive) {
            mReturning = true;
            mReturnTime = 0.f;
        }
    }
    void cancelReturn() { mReturning = false; }

    // 飞回一帧。body = 身体当前的相机（眼睛）位置。
    // 返回 true 表示已经到达（此时 active() 变为 false）。
    bool stepReturn(Vec3 body, float dt, const ReturnSettings &r = {}) {
        if (!mActive || !mReturning) return !mActive;
        mReturnTime += dt;
        const Vec3 off = body - mPos;
        const float d = length(off);
        float move = d * (1.f - std::exp(-r.rate * dt));
        if (move < r.minSpeed * dt) move = r.minSpeed * dt;
        if (d <= r.arriveDist || move >= d || mReturnTime >= r.maxTime) {
            mPos = body;
            stop();
            return true;
        }
        mPos = mPos + off * (move / d);
        return false;
    }

    // 每帧调用：按输入移动灵魂，返回要写进相机的坐标
    Vec3 step(const Quat &look, const Input &in, float dt, const Settings &s) {
        if (!mActive || mReturning) return mPos;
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
    bool mReturning{};
    float mReturnTime{};
    Vec3 mAnchor{};
    Vec3 mPos{};
};

// 从相机写回系统里「看到」身体的相机位置：
// 系统 tick 跑完后，+0x38 如果不等于我们上次写的灵魂坐标，就是游戏按身体重算出来的值。
// 记下出窍后第一次看到的值作为参考，之后的偏离 = 身体被挪动了多少（诊断用）。
class BodyTracker {
public:
    void reset() { *this = BodyTracker{}; }
    // written = 本帧系统跑完后的 +0x38；ours = 我们写进去的灵魂坐标
    void observe(Vec3 written, Vec3 ours) {
        if (written.x == ours.x && written.y == ours.y && written.z == ours.z) return;
        if (!plausibleWorldPos(written)) return;
        mLast = written;
        if (!mHasRef) {
            mRef = written;
            mHasRef = true;
        }
        const float d = length(written - mRef);
        if (d > mMaxDrift) mMaxDrift = d;
    }
    [[nodiscard]] bool valid() const { return mHasRef; }
    [[nodiscard]] Vec3 last() const { return mLast; }
    [[nodiscard]] float drift() const { return mHasRef ? length(mLast - mRef) : 0.f; }
    [[nodiscard]] float maxDrift() const { return mMaxDrift; }

private:
    bool mHasRef{};
    Vec3 mRef{};
    Vec3 mLast{};
    float mMaxDrift{};
};

}  // namespace soul
