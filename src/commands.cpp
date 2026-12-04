#include "commands.h"

#include <chrono>

#include "features/ElytraSwap.h"
#include "features/Freecam.h"

namespace elytraswap::cmd {

namespace {

using clk = std::chrono::steady_clock;
clk::time_point gLastElytra{};
clk::time_point gLastFreecam{};

bool cooling(clk::time_point &last, int ms) {
    const auto now = clk::now();
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count();
    if (elapsed < ms) return true;
    last = now;
    return false;
}

std::string trim(std::string_view s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string_view::npos) return {};
    const auto e = s.find_last_not_of(" \t\r\n");
    return std::string{s.substr(b, e - b + 1)};
}

// 判断消息是否匹配某个指令，匹配则把参数写进 arg
bool match(const std::string &text, const std::string &key, std::string *arg) {
    if (text == key) {
        arg->clear();
        return true;
    }
    if (text.rfind(key + " ", 0) == 0) {
        *arg = trim(text.substr(key.size()));
        return true;
    }
    return false;
}

void print_help(const plat::Player &pl, const ModConfig &cfg) {
    const std::string p = cfg.commandPrefix;
    plat::tell(pl, p + "elytra   —— 空中穿鞘翅（落地自动换回）");
    plat::tell(pl, p + "freecam  —— 灵魂出窍开关");
    plat::tell(pl, p + "help     —— 这段说明");
}

}  // namespace

bool on_chat(const plat::Player &pl, std::string_view message, const ModConfig &cfg) {
    const std::string text = trim(message);
    const std::string prefix = cfg.commandPrefix;
    std::string arg;

    if (match(text, prefix + "elytra", &arg)) {
        if (cooling(gLastElytra, 500)) {
            plat::tell(pl, "操作太快，稍等一下");
            return true;
        }
        if (arg == "help") {
            plat::tell(pl, "空中把背包里的鞘翅穿上，落地后自动换回原胸甲");
            return true;
        }
        if (!arg.empty() && arg != "toggle") {
            plat::tell(pl, "不认识的参数：" + arg);
            return true;
        }
        elytra::toggle(pl, cfg);
        return true;
    }

    if (match(text, prefix + "freecam", &arg) || match(text, prefix + "fc", &arg)) {
        if (cooling(gLastFreecam, 300)) {
            plat::tell(pl, "操作太快，稍等一下");
            return true;
        }
        if (arg == "help") {
            plat::tell(pl, "身体原地不动，镜头飞出去（再按关闭）");
            return true;
        }
        if (!arg.empty() && arg != "toggle") {
            plat::tell(pl, "不认识的参数：" + arg);
            return true;
        }
        freecam::toggle(pl, cfg);
        return true;
    }

    if (match(text, prefix + "help", &arg) || text == prefix + "help") {
        print_help(pl, cfg);
        return true;
    }

    return false;
}

}  // namespace elytraswap::cmd
