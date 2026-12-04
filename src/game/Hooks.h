// Hooks.h —— 和游戏内存打交道的地方，唯一需要填「签名」的文件。
#pragma once

#include "platform.h"

namespace elytraswap::game {

// 尝试装所有 hook。返回 false 表示一个都没装上（功能会加载但不动）。
bool install_hooks();
void remove_hooks();

// 由每帧 hook 调用，把 tick 分发给各功能
void on_frame(const plat::Player &pl, float dt);

}  // namespace elytraswap::game
