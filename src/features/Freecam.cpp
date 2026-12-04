#include "features/Freecam.h"

#include <cmath>

namespace elytraswap::freecam {

namespace {

constexpr float kDeg2Rad = 3.14159265358979f / 180.f;

bool gActive = false;
plat::Vec3 gAnchor{};
plat::Vec3 gOffset{};
bool gWarnedRadius = false;

// Bedrock 约定：yaw 0 = 正南(+Z)，yaw 90 = 正西(-X)。
// 真机上方向反了只改这两个函数。
plat::Vec3 forward_from(float yaw_deg, float pitch_deg) {
    const float yaw = yaw_deg * kDeg2Rad;
    const float pitch = pitch_deg * kDeg2Rad;
    const float cp = std::cos(pitch);
    return {-std::sin(yaw) * cp, -std::sin(pitch), std::cos(yaw) * cp};
}

plat::Vec3 right_from(float yaw_deg) {
    const float yaw = yaw_deg * kDeg2Rad;
    return {-std::cos(yaw), 0.f, -std::sin(yaw)};
}

plat::Vec3 clamp_radius(plat::Vec3 off, float maxRadius, bool *clamped) {
    const float len = plat::length(off);
    if (len <= maxRadius || len < 1e-6f) {
        *clamped = false;
        return off;
    }
    *clamped = true;
    return off * (maxRadius / len);
}

}  // namespace

bool active() { return gActive; }

plat::Vec3 offset() { return gOffset; }

void reset() {
    gActive = false;
    gAnchor = {};
    gOffset = {};
    gWarnedRadius = false;
}

void toggle(const plat::Player &pl, const ModConfig &cfg) {
    if (!cfg.freecamEnabled) {
        plat::tell(pl, "灵魂出窍已关闭");
        return;
    }
    if (gActive) {
        stop(pl);
        return;
    }
    if (!plat::valid(pl) || !plat::alive(pl) || !plat::in_world(pl)) {
        plat::tell(pl, "现在开不了自由视角（世界还没加载好）");
        return;
    }
    if (!plat::can_override_camera()) {
        plat::tell(pl, "相机 hook 没接上，自由视角用不了");
        return;
    }

    gAnchor = plat::position(pl);
    gOffset = {};
    gWarnedRadius = false;
    gActive = true;

    if (!plat::lock_player_move(true)) {
        plat::tell(pl, "注意：锁不住身体，你走动时身体会跟着动");
    }
    plat::tell(pl, "自由视角：开。再按一次关闭");
}

void stop(const plat::Player &pl) {
    if (!gActive) return;
    gActive = false;
    plat::clear_camera();
    plat::lock_player_move(false);
    plat::tell(pl, "自由视角：关，已回到身体");
}

void tick(const plat::Player &pl, float dt, const ModConfig &cfg) {
    if (!gActive) return;

    if (!plat::valid(pl) || !plat::alive(pl) || !plat::in_world(pl)) {
        stop(pl);
        return;
    }

    // 每帧重取身体位置：身体被推动/下落时镜头跟着，避免相机穿墙
    gAnchor = plat::position(pl);

    const plat::Input in = plat::read_input(pl);
    plat::Vec3 dir = forward_from(in.yaw, in.pitch) * in.forward +
                     right_from(in.yaw) * in.strafe;
    dir.y += in.vertical * 0.7f;  // 垂直稍慢，手机好控制

    if (dt > 0.f) {
        gOffset = gOffset + dir * (cfg.freecamSpeed * dt);
    }

    bool clamped = false;
    gOffset = clamp_radius(gOffset, cfg.freecamMaxRadius, &clamped);
    if (clamped && !gWarnedRadius) {
        gWarnedRadius = true;
        plat::tell(pl, "到边界了，再远会看到虚空");
    } else if (!clamped) {
        gWarnedRadius = false;
    }

    plat::set_camera(gAnchor + gOffset, in.yaw, in.pitch);
}

}  // namespace elytraswap::freecam
