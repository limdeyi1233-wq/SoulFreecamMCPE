// Freecam.h —— 灵魂出窍（纯客户端自由视角，纯逻辑）
//
// 原理：身体不动，相机世界坐标 = 身体位置 + 偏移量。
// 不发任何位置包，服务器不知道。所以：能看、摸不到、身体会继续掉。
//
// 参考实现（bedrock_toolbox_native 0.2.0）走的是 hook
// UpdatePlayerFromCamera 这条路：每帧截住游戏写相机的那一步，
// 换成我们算出来的位置。所以这里必须有一个每帧 hook 才能跑起来。
#pragma once

#include "mod/Config.h"
#include "platform.h"

namespace elytraswap::freecam {

bool active();

void toggle(const plat::Player &pl, const ModConfig &cfg);
void tick(const plat::Player &pl, float dt, const ModConfig &cfg);
void stop(const plat::Player &pl);

// 测试用
plat::Vec3 offset();
void reset();

}  // namespace elytraswap::freecam
