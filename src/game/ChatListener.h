// ChatListener.h —— 旁听聊天栏输入，命中 /fc… 指令时直接执行。
//
// 为什么要这么绕：
//   1. preloader SDK 没有「聊天消息」API，拿不到发出去的内容
//   2. 而且 / 开头的消息会被游戏当成命令，客户端当场报「未知命令」，根本不发出去
//
// 所以这里换个思路：不听「发出去的消息」，改听「敲进来的字符」。
//   - pl::input 的键盘 / 文本回调可以旁听（返回 false 就不影响正常输入）
//   - 把字符攒成缓冲区，凑够一条完整指令（精确相等）就执行
//   - 副作用：游戏那边仍然会把它当未知命令（因为你按发送时游戏自己会处理），
//     但指令已经执行了
#pragma once

namespace elytraswap::game {

// 注册键盘 / 文本回调。需要在模组 enable 时调用一次。
void install_chat_listener();

}  // namespace elytraswap::game
