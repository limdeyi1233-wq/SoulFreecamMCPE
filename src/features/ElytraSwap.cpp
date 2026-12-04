#include "features/ElytraSwap.h"

#include <algorithm>
#include <cctype>

namespace elytraswap::elytra {

namespace {

struct Backup {
    plat::ItemStack chest{};  // 换鞘翅前胸甲槽里的东西（可能是空的）
    bool active = false;
    int groundTicks = 0;
};

Backup gBackup{};

bool name_contains(const std::string &name, const std::string &key) {
    if (key.empty() || name.empty()) return false;
    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };
    return lower(name).find(lower(key)) != std::string::npos;
}

// 把当前穿着的鞘翅取下来，还原备份的胸甲
bool restore(const plat::Player &pl) {
    if (!gBackup.active) return false;

    const plat::ItemStack worn = plat::armor(pl, plat::ArmorSlot::Chest);
    if (!is_elytra(worn)) {
        // 玩家自己换了别的东西，别硬覆盖，只清备份
        gBackup = {};
        return false;
    }

    if (!plat::set_armor(pl, plat::ArmorSlot::Chest, gBackup.chest)) {
        return false;
    }

    // 鞘翅回背包；背包满了就留在地上风险太大，直接告诉玩家
    if (!plat::give_item(pl, worn)) {
        plat::tell(pl, "背包满了，鞘翅没地方放，请手动拾取");
    }

    gBackup = {};
    return true;
}

}  // namespace

bool is_elytra(const plat::ItemStack &stack) {
    if (stack.item_id == 0 || stack.count <= 0) return false;
    return name_contains(stack.name, "elytra");
}

int find_elytra(const plat::Player &pl) {
    const int n = plat::inventory_size(pl);
    for (int i = 0; i < n; ++i) {
        if (is_elytra(plat::inventory(pl, i))) return i;
    }
    return -1;
}

bool active() { return gBackup.active; }

void reset() { gBackup = {}; }

void on_exit_world() { gBackup = {}; }

void toggle(const plat::Player &pl, const ModConfig &cfg) {
    if (!cfg.elytraSwapEnabled) {
        plat::tell(pl, "换鞘翅功能已关闭");
        return;
    }
    if (!plat::valid(pl) || !plat::alive(pl) || !plat::in_world(pl)) {
        plat::tell(pl, "玩家状态异常，稍后再试");
        return;
    }

    // 已经穿着我们备份过的鞘翅 -> 立刻换回
    if (gBackup.active) {
        if (restore(pl)) {
            plat::tell(pl, "已换回原来的胸甲");
        } else {
            plat::tell(pl, "换回失败（装备槽可能被改过了）");
        }
        return;
    }

    if (!plat::airborne(pl)) {
        plat::tell(pl, "要在空中才生效（跳起来再按）");
        return;
    }

    const plat::ItemStack chest = plat::armor(pl, plat::ArmorSlot::Chest);
    if (is_elytra(chest)) {
        plat::tell(pl, "你已经穿着鞘翅了");
        return;
    }

    const int idx = find_elytra(pl);
    if (idx < 0) {
        plat::tell(pl, "背包里没找到鞘翅");
        return;
    }

    const plat::ItemStack elytra = plat::inventory(pl, idx);
    if (cfg.elytraMinDurability > 0 && elytra.durability >= 0 &&
        elytra.durability < cfg.elytraMinDurability) {
        plat::tell(pl, "这件鞘翅耐久太低了，换一件");
        return;
    }

    gBackup.chest = chest;
    gBackup.active = true;
    gBackup.groundTicks = 0;

    if (!plat::move_to_armor(pl, idx, plat::ArmorSlot::Chest)) {
        gBackup = {};
        plat::tell(pl, "换装失败（服务器可能拒绝了这次事务）");
        return;
    }

    plat::tell(pl, "鞘翅已穿上，点跳跃起飞");
}

void tick(const plat::Player &pl, float /*dt*/, const ModConfig &cfg) {
    if (!gBackup.active) return;

    if (!plat::valid(pl) || !plat::in_world(pl)) {
        gBackup = {};
        return;
    }

    if (!plat::grounded(pl)) {
        gBackup.groundTicks = 0;
        return;
    }

    // 落地计时到了就还原
    ++gBackup.groundTicks;
    const int delay = std::max(0, cfg.elytraLandDelayTicks);
    if (gBackup.groundTicks >= delay) {
        if (restore(pl)) {
            plat::tell(pl, "已落地，胸甲换回来了");
        } else {
            gBackup = {};
        }
    }
}

}  // namespace elytraswap::elytra
