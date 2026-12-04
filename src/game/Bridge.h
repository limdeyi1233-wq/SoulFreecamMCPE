// Bridge.h —— game 层给 platform_impl 用的内部接口。
//
// Hooks.cpp 里挂上 detour 之后，把「本地玩家 / 相机 / 输入」这些
// 需要读游戏内存的东西从这里暴露给上层。platform_impl.cpp 只依赖这个头。
#pragma once

#include "platform.h"

namespace elytraswap::game::bridge {

// 每帧 update 时缓存的 LocalPlayer*
void *cached_player();

// 相机 hook 是否已经装上（决定 Freecam 能不能开）
bool camera_ready();

// 玩家脚底/相机基准位置（用于 Freecam 的锚点）
plat::Vec3 player_pos();

// 相机基准位置（游戏自己算的，未被我们覆盖时）
plat::Vec3 base_cam_pos();

// 覆盖 / 还原相机位置
void set_camera_override(plat::Vec3 pos);
void clear_camera_override();

// 锁 / 解锁身体移动
bool set_lock_move(bool locked);

// 读取移动输入 + 视线角度
plat::Input read_player_input(void *player);

}  // namespace elytraswap::game::bridge
