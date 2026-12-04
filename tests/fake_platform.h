// fake_platform.h —— 假玩家，让纯逻辑在电脑上跑。
#pragma once

#include <string>
#include <vector>

#include "platform.h"

namespace fake {

struct Player {
    bool alive = true;
    bool in_world = true;
    bool is_airborne = true;
    bool is_grounded = false;

    plat::Vec3 pos{};
    float yaw = 0.f;
    float pitch = 0.f;

    plat::ItemStack chest{};
    std::vector<plat::ItemStack> inv;
    plat::Input input{};

    // 观测值
    bool cam_active = false;
    plat::Vec3 cam_pos{};
    float cam_yaw = 0.f;
    float cam_pitch = 0.f;
    bool move_locked = false;

    std::vector<std::string> messages;

    // 模拟 SDK 能力开关
    bool sdk_can_camera = true;
    bool sdk_can_lock = true;
    bool inv_full = false;
};

Player &current();
plat::Player handle(Player &p);
void reset();

plat::ItemStack make_item(int id, const std::string &name, int count = 1,
                           int durability = -1);

bool last_message_contains(const std::string &needle);

}  // namespace fake
