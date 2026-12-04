// platform_impl.cpp —— platform.h 的实现（只在 Android 目标里编译）。
//
// 真正的游戏内存读写都在 src/game/Hooks.cpp + Bridge.h 里，
// 这里只做一层转发，顺便把「还没实现的」明确写出来（返回 false / 空）。
#include <cstdio>

#include "game/Bridge.h"
#include "platform.h"

namespace plat {

// ---------------------------------------------------------------- 状态

bool valid(const Player &pl) { return pl.p != nullptr; }

// 生命值偏移还没找，先当作活着；Freecam 的死亡自动退出会因此失效
bool alive(const Player &pl) { return pl.p != nullptr; }

bool in_world(const Player &pl) { return pl.p != nullptr; }

// 需要 OnGround / 速度偏移，暂未实现
bool airborne(const Player &) { return false; }
bool grounded(const Player &) { return false; }

Player local_player() { return Player{elytraswap::game::bridge::cached_player()}; }

// ---------------------------------------------------------------- 位置朝向

Vec3 position(const Player &) { return elytraswap::game::bridge::player_pos(); }

float yaw(const Player &) {
    return elytraswap::game::bridge::read_player_input(
               elytraswap::game::bridge::cached_player())
        .yaw;
}

float pitch(const Player &) {
    return elytraswap::game::bridge::read_player_input(
               elytraswap::game::bridge::cached_player())
        .pitch;
}

// ---------------------------------------------------------------- 背包（未实现）

ItemStack armor(const Player &, ArmorSlot) { return {}; }
ItemStack inventory(const Player &, int) { return {}; }
int inventory_size(const Player &) { return 0; }

bool move_to_armor(const Player &, int, ArmorSlot) { return false; }
bool set_armor(const Player &, ArmorSlot, const ItemStack &) { return false; }
bool give_item(const Player &, const ItemStack &) { return false; }

// ---------------------------------------------------------------- 相机

bool can_override_camera() { return elytraswap::game::bridge::camera_ready(); }

void set_camera(Vec3 pos, float /*yaw_deg*/, float /*pitch_deg*/) {
    elytraswap::game::bridge::set_camera_override(pos);
}

void clear_camera() { elytraswap::game::bridge::clear_camera_override(); }

bool lock_player_move(bool locked) {
    return elytraswap::game::bridge::set_lock_move(locked);
}

// ---------------------------------------------------------------- 输入

Input read_input(const Player &) {
    return elytraswap::game::bridge::read_player_input(
        elytraswap::game::bridge::cached_player());
}

// ---------------------------------------------------------------- 输出

void tell(const Player &, const std::string &text) {
    std::printf("[mod] %s\n", text.c_str());
}

}  // namespace plat
