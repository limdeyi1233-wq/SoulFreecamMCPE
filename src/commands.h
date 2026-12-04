// commands.h —— 聊天指令分发（纯逻辑）
//
// 注意：preloader SDK 没有聊天相关 API。想真的拦到聊天，
// 必须自己按签名 hook 游戏「发送聊天消息」的函数，把玩家输入交到这里。
// 在那条 hook 接上之前，这个文件只能被测试调用。
#pragma once

#include <string_view>

#include "mod/Config.h"
#include "platform.h"

namespace elytraswap::cmd {

// 返回 true 表示这条消息被我们处理了，不要再原样发出去。
bool on_chat(const plat::Player &pl, std::string_view message, const ModConfig &cfg);

}  // namespace elytraswap::cmd
