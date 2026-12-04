// ModConfig —— 用户可编辑的配置。
//
// 硬性要求（来自 pl/Config.hpp 的 TypedConfig concept）：
//   1. 必须是 aggregate：没有自定义构造函数、没有私有成员、没有虚函数。
//   2. 必须有一个「整型」的 version 字段，否则编译不过。
//   3. 字段类型只能是：算术类型 / std::string / enum / std::vector<T> / std::optional<T>。
//
// 落地位置：<模组目录>/config/config.json（由 pl::config::ConfigFile 自动读写）
#pragma once

#include <string>

namespace elytraswap {

struct ModConfig {
    // 必须是第一个字段、必须是整型。改配置结构时把它 +1。
    int version = 1;

    // ---------------- 换鞘翅 ----------------

    // 总开关
    bool elytraSwapEnabled = true;

    // 落地后等多少 tick 自动把胸甲换回去。0 = 落地立刻换回。
    // 这个「先备份、落地还原」的做法，比让你手动换回去安全得多：
    // 它还原的是你原来那件胸甲，不用挑、也不会挑错。
    int elytraLandDelayTicks = 20;

    // 鞘翅耐久低于这个值就不穿（0 = 不检查）
    int elytraMinDurability = 1;

    // ---------------- 灵魂出窍 ----------------

    bool freecamEnabled = true;

    // 移动速度，格/秒
    float freecamSpeed = 10.0f;

    // 离身体的最远距离（格）。客户端只渲染已加载区块，飞太远是虚空。
    float freecamMaxRadius = 48.0f;

    // ---------------- 聊天指令 ----------------

    // 聊天指令前缀。注意：SDK 没有聊天相关的 API，
    // 想拦截聊天必须自己按签名 hook 游戏发消息的函数，见 src/game/Hooks.cpp。
    std::string commandPrefix = ".";
};

}  // namespace elytraswap
