// ChatListener.cpp —— 旁听聊天输入，凑够 /fc… 就执行。
#include "game/ChatListener.h"

#include <cstdint>
#include <string>
#include <string_view>

#include <pl/Input.hpp>
#include <pl/Logger.hpp>

#include "commands.h"
#include "mod/MyMod.h"
#include "platform.h"

namespace elytraswap::game {

namespace {

// 只认「完整且精确」的写法：短句 /fc开启 不做匹配，
// 否则你打到一半（/fc开启）就已经触发了，后面的字全是垃圾。
constexpr std::string_view kCommands[] = {
    "/fc开启灵魂出窍",
    "/fc 开启灵魂出窍",
    "/fc关闭灵魂出窍",
    "/fc 关闭灵魂出窍",
};

constexpr std::size_t kMaxBuffer = 96;

std::string gBuffer;

void tryFire() {
    if (gBuffer.empty()) return;
    for (auto cmd : kCommands) {
        if (gBuffer == cmd) {
            const bool handled =
                cmd::on_chat(plat::local_player(), gBuffer, MyMod::instance().config());
            gBuffer.clear();
            if (!handled) {
                MyMod::instance().getSelf().getLogger().warn(
                    "[Chat] 指令匹配到了但没被处理");
            }
            return;
        }
    }
    // 太长了还不匹配就丢掉，避免缓冲区无限增长
    if (gBuffer.size() > kMaxBuffer) {
        gBuffer.clear();
    }
}

void push(char c) {
    if (c == '\n' || c == '\r') {
        gBuffer.clear();
        return;
    }
    if (static_cast<unsigned char>(c) < 0x20) return;
    gBuffer.push_back(c);
    tryFire();
}

}  // namespace

void install_chat_listener() {
    static bool installed = false;
    if (installed) return;
    installed = true;

    auto &logger = MyMod::instance().getSelf().getLogger();

    // 软键盘：Android 上字母/中文一般是「文本提交」来的
    pl::input::registerTextInputCallback([](const pl::input::TextInputEvent &e) {
        for (char c : e.text) {
            push(c);
        }
        return false;  // 不消费，正常输入不受影响
    });

    // 硬件键盘 / 部分输入法：走按键
    pl::input::registerKeyCallback([](const pl::input::KeyEvent &e) {
        if (!e.isKeyDown) return false;
        if (e.keyCode == 67) {  // backspace
            if (!gBuffer.empty()) gBuffer.pop_back();
            return false;
        }
        if (e.keyCode == 66) {  // enter
            gBuffer.clear();
            return false;
        }
        if (e.unicodeChar != 0 && e.unicodeChar < 0x7F) {
            push(static_cast<char>(e.unicodeChar));
        }
        return false;
    });

    logger.info("[Chat] 聊天输入旁听已开启（/fc开启灵魂出窍、/fc关闭灵魂出窍）");
}

}  // namespace elytraswap::game
