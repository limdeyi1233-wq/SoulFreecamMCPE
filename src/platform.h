// platform.h —— 游戏侧的薄接口层。
//
// 这一层是「我的逻辑」和「MCPE 内存里的真实对象」之间唯一的缝。
// 好处：上面的 ElytraSwap / Freecam / commands 是纯 C++，电脑上就能测；
// 而且 MCPE 换版本时只需要重做这一层，逻辑一行不动。
//
// 实现说明（重要）：
//   preloader SDK 只提供 hook / 签名扫描 / vtable 解析，不提供「读背包」
//   「改相机」这类高层 API。所以这些函数最终都要落在
//   src/game/ 里通过 hook 拿到的对象指针 + 内存偏移来实现。
//   现在 src/platform_impl.cpp 是桩：全部返回失败，功能会提示「没接上」。
#pragma once

#include <cmath>
#include <cstdint>
#include <string>

namespace plat {

// ---------------------------------------------------------------- 基础类型

struct Vec3 {
    float x = 0.f, y = 0.f, z = 0.f;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }

// 物品栈。空栈约定 item_id == 0。
struct ItemStack {
    int item_id = 0;
    int count = 0;
    int aux = 0;
    int durability = -1;  // -1 = 不适用（比如方块）
    std::string name;
};

enum class ArmorSlot : int { Chest = 1 };

struct Player {
    void *p = nullptr;
};

struct Input {
    float forward = 0.f;   // 前进 +1 / 后退 -1
    float strafe = 0.f;    // 右 +1 / 左 -1
    float vertical = 0.f;  // 跳 +1 / 潜行 -1
    float yaw = 0.f;       // 度
    float pitch = 0.f;     // 度
};

// ---------------------------------------------------------------- 状态

bool valid(const Player &pl);
bool alive(const Player &pl);
bool in_world(const Player &pl);
bool airborne(const Player &pl);  // 双脚离地
bool grounded(const Player &pl);  // 站在地上（落地换回鞘翅用）

// 当前本地玩家。由每帧 hook 缓存，按钮回调里用它。
Player local_player();

// ---------------------------------------------------------------- 位置朝向

Vec3 position(const Player &pl);
float yaw(const Player &pl);
float pitch(const Player &pl);

// ---------------------------------------------------------------- 背包

ItemStack armor(const Player &pl, ArmorSlot slot);
ItemStack inventory(const Player &pl, int index);
int inventory_size(const Player &pl);

// 把背包第 from 格移到装备槽。必须走游戏自己的容器事务。
bool move_to_armor(const Player &pl, int from, ArmorSlot slot);

// 直接设置装备槽内容（用于还原备份）。空栈表示清空该槽。
bool set_armor(const Player &pl, ArmorSlot slot, const ItemStack &stack);

// 把一个物品塞回背包（背包满则返回 false）。
bool give_item(const Player &pl, const ItemStack &stack);

// ---------------------------------------------------------------- 相机

bool can_override_camera();
void set_camera(Vec3 pos, float yaw_deg, float pitch_deg);
void clear_camera();
bool lock_player_move(bool locked);

// ---------------------------------------------------------------- 输入

Input read_input(const Player &pl);

// ---------------------------------------------------------------- 输出

// 只发给自己看（聊天栏或 toast），不要广播
void tell(const Player &pl, const std::string &text);

}  // namespace plat
