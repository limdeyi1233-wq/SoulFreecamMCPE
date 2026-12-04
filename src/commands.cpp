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

// 去掉开头的 '/' 或配置里的前缀，返回剩下的部分（都不匹配则返回空）
std::string strip_leader(const std::string &text, const std::string &prefix) {
    if (!text.empty() && text[0] == '/') {
        return trim(text.substr(1));
    }
    if (!prefix.empty() && text.rfind(prefix, 0) == 0) {
        return trim(text.substr(prefix.size()));
    }
    return {};
}

// 匹配 "/fc开启灵魂出窍" 这种：fc + 可选空格 + 中文动作
bool match_fc_action(const std::string &body, const char *action) {
    if (body.rfind("fc", 0) != 0) return false;
    return trim(std::string_view{body}.substr(2)) == action;
}

void print_help(const plat::Player &pl, const ModConfig &cfg) {
    const std::string p = cfg.commandPrefix;
    plat::tell(pl, p + "elytra   —— 空中穿鞘翅（落地自动换回）");
    plat::tell(pl, p + "freecam  —— 灵魂出窍开关");
    plat::tell(pl, "/fc开启灵魂出窍 —— 开");
    plat::tell(pl, "/fc关闭灵魂出窍 —— 关");
    plat::tell(pl, p + "help     —— 这段说明");
}

}  // namespace

bool on_chat(const plat::Player &pl, std::string_view message, const ModConfig &cfg) {
    const std::string text = trim(message);
    const std::string prefix = cfg.commandPrefix;
    std::string arg;

    // ---- 显式开关：/fc开启灵魂出窍、/fc关闭灵魂出窍 ----
    // 也接受配置前缀写法（.fc开启灵魂出窍）和短句（/fc开启、/fc关闭）。
    // 这两条是幂等的，所以不走冷却：重复发只会回一句"已经是开着的"。
    {
        const std::string body = strip_leader(text, prefix);
        if (!body.empty()) {
            const bool want_on = match_fc_action(body, "开启灵魂出窍") ||
                                 match_fc_action(body, "开启");
            const bool want_off = match_fc_action(body, "关闭灵魂出窍") ||
                                  match_fc_action(body, "关闭");
            if (want_on) {
                if (freecam::active()) {
                    plat::tell(pl, "灵魂出窍已经是开着的");
                } else {
                    freecam::toggle(pl, cfg);
                }
                return true;
            }
            if (want_off) {
                if (!freecam::active()) {
                    plat::tell(pl, "灵魂出窍本来就是关的");
                } else {
                    freecam::stop(pl);
                }
                return true;
            }
        }
    }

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
