// platform_impl.cpp —— platform.h 的实现（只在 Android 目标里编译）。
//
// 真正的游戏内存读写都在 src/game/Hooks.cpp + Bridge.h 里，
// 这里只做一层转发，顺便把「还没实现的」明确写出来（返回 false / 空）。
#include <pl/Logger.hpp>

#include "game/Bridge.h"
#include "mod/MyMod.h"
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

// 注意：这里刻意不用 base_cam_pos()。
// 覆盖相机时 clientInstanceUpdateDetour 会先把「上一帧被我们写过的坐标」
// 读进 gBaseCam，再覆盖它 —— 用 base_cam_pos 当锚点会导致锚点每帧被自己推走，
// 相机一路飞出去。player_pos() 只在「没覆盖」的帧更新，不会自激。
Vec3 position(const Player &) { return elytraswap::game::bridge::player_pos(); }

float yaw(const Player &pl) {
    return elytraswap::game::bridge::read_player_input(pl.p).yaw;
}

float pitch(const Player &pl) {
    return elytraswap::game::bridge::read_player_input(pl.p).pitch;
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
    elytraswap::MyMod::instance().getSelf().getLogger().info("[Mod] {}", text);
}

}  // namespace plat
