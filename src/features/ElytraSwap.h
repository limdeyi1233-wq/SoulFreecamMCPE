// ElytraSwap.h —— 空中换鞘翅（纯逻辑，可在电脑上测试）
//
// 设计：不是「把鞘翅穿上就完事」，而是
//   1) 记住你原来那件胸甲（备份）
//   2) 把鞘翅放进胸甲槽
//   3) 落地 N tick 后，把原来的胸甲换回去，鞘翅回背包
//
// 这样不存在「自动替你挑胸甲」的问题 —— 还原的是你原来那件，不挑不错。
#pragma once

#include <string>

#include "mod/Config.h"
#include "platform.h"

namespace elytraswap::elytra {

// 指令/按钮入口：穿上或立刻换回
void toggle(const plat::Player &pl, const ModConfig &cfg);

// 每帧调用：负责「落地后自动换回」
void tick(const plat::Player &pl, float dt, const ModConfig &cfg);

// 退出世界：清掉备份，避免下次进世界还原到错误状态
void on_exit_world();

bool active();
bool is_elytra(const plat::ItemStack &stack);
int find_elytra(const plat::Player &pl);

// 测试用
void reset();

}  // namespace elytraswap::elytra
