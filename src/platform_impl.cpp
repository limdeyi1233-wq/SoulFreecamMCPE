// platform_impl.cpp —— platform.h 的桩实现。
//
// 目的：让整个工程在还没接游戏内存的情况下也能编译、也能跑逻辑测试。
// 接真机时，把每个函数体换成「通过 hook 拿到的对象指针 + 偏移」的实现。
//
// 桩的约定：
//   查询类 -> 返回「否/空」，功能自己会提示哪一步没接上
//   动作类 -> 返回 false，同样走降级路径
//   tell   -> 打到日志，电脑上跑测试能看见
#include <cstdio>

#include "platform.h"

namespace plat {

bool valid(const Player &pl) { return pl.p != nullptr; }
bool alive(const Player &) { return true; }
bool in_world(const Player &) { return false; }
bool airborne(const Player &) { return false; }
bool grounded(const Player &) { return false; }

Player local_player() { return {}; }

Vec3 position(const Player &) { return {}; }
float yaw(const Player &) { return 0.f; }
float pitch(const Player &) { return 0.f; }

ItemStack armor(const Player &, ArmorSlot) { return {}; }
ItemStack inventory(const Player &, int) { return {}; }
int inventory_size(const Player &) { return 0; }

bool move_to_armor(const Player &, int, ArmorSlot) { return false; }
bool set_armor(const Player &, ArmorSlot, const ItemStack &) { return false; }
bool give_item(const Player &, const ItemStack &) { return false; }

bool can_override_camera() { return false; }
void set_camera(Vec3, float, float) {}
void clear_camera() {}
bool lock_player_move(bool) { return false; }

Input read_input(const Player &) { return {}; }

void tell(const Player &, const std::string &text) {
    std::printf("[mod] %s\n", text.c_str());
}

}  // namespace plat
