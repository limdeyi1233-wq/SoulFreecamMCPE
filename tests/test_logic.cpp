// test_logic.cpp —— 纯逻辑测试，不需要 SDK、不需要真机。
//
//   cmake -B build && cmake --build build && ctest --test-dir build
// 或直接：
//   g++ -std=c++20 -I src -I tests tests/test_logic.cpp tests/fake_platform.cpp \
//       src/features/ElytraSwap.cpp src/features/Freecam.cpp src/commands.cpp -o t
#include <cmath>
#include <cstdio>
#include <string>

#include "commands.h"
#include "fake_platform.h"
#include "features/ElytraSwap.h"
#include "features/Freecam.h"

namespace {

int gPass = 0;
int gFail = 0;

void check(bool ok, const std::string &name) {
    if (ok) {
        ++gPass;
        std::printf("  ok    %s\n", name.c_str());
    } else {
        ++gFail;
        std::printf("  FAIL  %s\n", name.c_str());
    }
}

constexpr int kElytraId = 900;
constexpr int kChestplateId = 901;

elytraswap::ModConfig cfg() {
    elytraswap::ModConfig c;
    c.elytraLandDelayTicks = 2;
    return c;
}

fake::Player &scene() {
    fake::reset();
    elytraswap::elytra::reset();
    elytraswap::freecam::reset();
    auto &p = fake::current();
    p.alive = true;
    p.in_world = true;
    p.is_airborne = true;
    p.is_grounded = false;
    return p;
}

void test_elytra() {
    std::printf("[换鞘翅]\n");
    const auto c = cfg();

    {
        auto &p = scene();
        p.chest = fake::make_item(kChestplateId, "minecraft:diamond_chestplate");
        p.inv.push_back(fake::make_item(kElytraId, "minecraft:elytra"));
        elytraswap::elytra::toggle(fake::handle(p), c);
        check(p.chest.name == "minecraft:elytra", "空中穿上鞘翅");
        check(p.inv[0].item_id == 0, "背包那格清空");
        check(elytraswap::elytra::active(), "进入已备份状态");
        check(fake::last_message_contains("穿上"), "提示已穿上");
    }

    {
        auto &p = scene();
        p.is_airborne = false;
        p.inv.push_back(fake::make_item(kElytraId, "minecraft:elytra"));
        elytraswap::elytra::toggle(fake::handle(p), c);
        check(p.inv[0].item_id == kElytraId, "地面不生效");
        check(fake::last_message_contains("空中"), "提示要在空中");
    }

    {
        auto &p = scene();
        elytraswap::elytra::toggle(fake::handle(p), c);
        check(fake::last_message_contains("没找到"), "没鞘翅时明确提示");
    }

    {
        auto &p = scene();
        p.chest = fake::make_item(kElytraId, "minecraft:elytra");
        elytraswap::elytra::toggle(fake::handle(p), c);
        check(fake::last_message_contains("已经穿着"), "已穿着不重复穿");
    }

    {
        auto &p = scene();
        p.inv.push_back(fake::make_item(kElytraId, "minecraft:elytra", 1, 0));
        auto low = c;
        low.elytraMinDurability = 10;
        elytraswap::elytra::toggle(fake::handle(p), low);
        check(fake::last_message_contains("耐久"), "耐久不足拒绝");
    }

    // 落地自动换回：这是 0.2.0 参考包里的做法（备份 + 落地延迟还原）
    {
        auto &p = scene();
        p.chest = fake::make_item(kChestplateId, "minecraft:diamond_chestplate");
        p.inv.push_back(fake::make_item(kElytraId, "minecraft:elytra"));
        elytraswap::elytra::toggle(fake::handle(p), c);

        // 还在空中，不该换回
        elytraswap::elytra::tick(fake::handle(p), 0.05f, c);
        check(p.chest.name == "minecraft:elytra", "空中不触发换回");

        // 落地 2 tick 后换回
        p.is_airborne = false;
        p.is_grounded = true;
        elytraswap::elytra::tick(fake::handle(p), 0.05f, c);
        check(p.chest.name == "minecraft:elytra", "落地 1 tick 还没到延迟");
        elytraswap::elytra::tick(fake::handle(p), 0.05f, c);
        check(p.chest.name == "minecraft:diamond_chestplate",
              "到延迟后换回原胸甲");
        check(!elytraswap::elytra::active(), "备份已清");

        bool elytra_back = false;
        for (const auto &s : p.inv) elytra_back |= (s.item_id == kElytraId);
        check(elytra_back, "鞘翅回到背包");
    }

    // 手动提前换回
    {
        auto &p = scene();
        p.chest = fake::make_item(kChestplateId, "minecraft:iron_chestplate");
        p.inv.push_back(fake::make_item(kElytraId, "minecraft:elytra"));
        elytraswap::elytra::toggle(fake::handle(p), c);
        elytraswap::elytra::toggle(fake::handle(p), c);
        check(p.chest.name == "minecraft:iron_chestplate", "再按一次立刻换回");
        check(!elytraswap::elytra::active(), "备份已清");
    }
}

void test_commands() {
    std::printf("[指令]\n");
    const auto c = cfg();

    {
        auto &p = scene();
        check(!elytraswap::cmd::on_chat(fake::handle(p), "hello", c),
              "普通聊天放行");
        check(!elytraswap::cmd::on_chat(fake::handle(p), ".elytras", c),
              "近似指令不误吞");
        check(p.messages.empty(), "放行时不产生提示");
    }

    {
        auto &p = scene();
        p.inv.push_back(fake::make_item(kElytraId, "minecraft:elytra"));
        check(elytraswap::cmd::on_chat(fake::handle(p), "  .elytra  ", c),
              ".elytra 被拦截");
        check(!p.messages.empty(), "有回执");
    }

    {
        auto &p = scene();
        check(elytraswap::cmd::on_chat(fake::handle(p), ".help", c), ".help 被拦截");
        check(p.messages.size() >= 2, ".help 列出多条");
    }

    // ---- 显式开关：/fc开启灵魂出窍 / /fc关闭灵魂出窍 ----
    {
        auto &p = scene();
        check(elytraswap::cmd::on_chat(fake::handle(p), "/fc开启灵魂出窍", c),
              "/fc开启灵魂出窍 被拦截");
        check(elytraswap::freecam::active(), "灵魂出窍已开启");
        elytraswap::freecam::tick(fake::handle(p), 0.05f, c);
        check(p.cam_active, "tick 后相机被接管");

        check(elytraswap::cmd::on_chat(fake::handle(p), "/fc关闭灵魂出窍", c),
              "/fc关闭灵魂出窍 被拦截");
        check(!elytraswap::freecam::active(), "灵魂出窍已关闭");
        check(!p.cam_active, "相机归还");
    }

    {
        auto &p = scene();
        check(elytraswap::cmd::on_chat(fake::handle(p), "  /fc 开启灵魂出窍  ", c),
              "带空格 + 首尾空白也认");
        check(elytraswap::freecam::active(), "带空格也能开");
    }

    {
        auto &p = scene();
        check(elytraswap::cmd::on_chat(fake::handle(p), "/fc开启", c), "短句 /fc开启 也认");
        check(elytraswap::freecam::active(), "短句开启生效");
    }

    {
        auto &p = scene();
        check(!elytraswap::cmd::on_chat(fake::handle(p), "/fc 环游世界", c),
              "fc 后面的未知参数放行");
        check(!elytraswap::freecam::active(), "未知参数不会误开");
    }

    {
        auto &p = scene();
        check(!elytraswap::cmd::on_chat(fake::handle(p), "/fcxxxx", c),
              "以 fc 开头但不是指令的放行");
    }
}

void test_freecam() {
    std::printf("[灵魂出窍]\n");
    const auto c = cfg();

    {
        auto &p = scene();
        p.pos = {0.f, 64.f, 0.f};
        elytraswap::freecam::toggle(fake::handle(p), c);
        check(elytraswap::freecam::active(), "开启");
        check(p.move_locked, "身体被锁");

        p.input.forward = 1.f;
        elytraswap::freecam::tick(fake::handle(p), 1.0f, c);
        const auto off = elytraswap::freecam::offset();
        check(std::fabs(off.z - c.freecamSpeed) < 0.01f, "前进 1 秒位移正确");
        check(p.cam_active, "相机被接管");

        for (int i = 0; i < 60; ++i) elytraswap::freecam::tick(fake::handle(p), 1.0f, c);
        check(plat::length(elytraswap::freecam::offset()) <= c.freecamMaxRadius + 0.01f,
              "不超出半径上限");

        elytraswap::freecam::stop(fake::handle(p));
        check(!elytraswap::freecam::active(), "关闭");
        check(!p.cam_active, "相机归还");
        check(!p.move_locked, "身体解锁");
    }

    {
        auto &p = scene();
        p.sdk_can_camera = false;
        elytraswap::freecam::toggle(fake::handle(p), c);
        check(!elytraswap::freecam::active(), "没有相机 hook 时不开启");
        check(fake::last_message_contains("hook"), "说明原因");
    }

    {
        auto &p = scene();
        elytraswap::freecam::toggle(fake::handle(p), c);
        p.alive = false;
        elytraswap::freecam::tick(fake::handle(p), 0.05f, c);
        check(!elytraswap::freecam::active(), "死亡自动退出");
    }
}

}  // namespace

int main() {
    std::printf("== ElytraSwap 逻辑测试 ==\n");
    test_elytra();
    test_commands();
    test_freecam();
    std::printf("== %d 通过, %d 失败 ==\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
