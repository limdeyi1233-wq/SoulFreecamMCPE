// fake_platform.cpp —— 实现 plat:: 接口，全部基于内存里的假玩家。
#include "fake_platform.h"

#include <algorithm>

namespace fake {

namespace {
Player gPlayer;
}

Player &current() { return gPlayer; }

plat::Player handle(Player &p) { return plat::Player{static_cast<void *>(&p)}; }

void reset() {
    gPlayer = Player{};
    gPlayer.sdk_can_camera = true;
    gPlayer.sdk_can_lock = true;
}

plat::ItemStack make_item(int id, const std::string &name, int count, int durability) {
    plat::ItemStack s;
    s.item_id = id;
    s.count = count;
    s.name = name;
    s.durability = durability;
    return s;
}

bool last_message_contains(const std::string &needle) {
    if (gPlayer.messages.empty()) return false;
    return gPlayer.messages.back().find(needle) != std::string::npos;
}

namespace {
Player *as(const plat::Player &pl) { return static_cast<Player *>(pl.p); }
}  // namespace

}  // namespace fake

namespace plat {

bool valid(const Player &pl) { return fake::as(pl) != nullptr; }
bool alive(const Player &pl) {
    auto *p = fake::as(pl);
    return p && p->alive;
}
bool in_world(const Player &pl) {
    auto *p = fake::as(pl);
    return p && p->in_world;
}
bool airborne(const Player &pl) {
    auto *p = fake::as(pl);
    return p && p->is_airborne;
}
bool grounded(const Player &pl) {
    auto *p = fake::as(pl);
    return p && p->is_grounded;
}

Player local_player() { return fake::handle(fake::current()); }

Vec3 position(const Player &pl) { return fake::as(pl)->pos; }
float yaw(const Player &pl) { return fake::as(pl)->yaw; }
float pitch(const Player &pl) { return fake::as(pl)->pitch; }

ItemStack armor(const Player &pl, ArmorSlot slot) {
    auto *p = fake::as(pl);
    if (!p) return {};
    return slot == ArmorSlot::Chest ? p->chest : ItemStack{};
}

ItemStack inventory(const Player &pl, int index) {
    auto *p = fake::as(pl);
    if (!p || index < 0 || index >= static_cast<int>(p->inv.size())) return {};
    return p->inv[static_cast<size_t>(index)];
}

int inventory_size(const Player &pl) {
    auto *p = fake::as(pl);
    return p ? static_cast<int>(p->inv.size()) : 0;
}

bool move_to_armor(const Player &pl, int from, ArmorSlot slot) {
    auto *p = fake::as(pl);
    if (!p || slot != ArmorSlot::Chest) return false;
    if (from < 0 || from >= static_cast<int>(p->inv.size())) return false;
    p->chest = p->inv[static_cast<size_t>(from)];
    p->inv[static_cast<size_t>(from)] = ItemStack{};
    return true;
}

bool set_armor(const Player &pl, ArmorSlot slot, const ItemStack &stack) {
    auto *p = fake::as(pl);
    if (!p || slot != ArmorSlot::Chest) return false;
    p->chest = stack;
    return true;
}

bool give_item(const Player &pl, const ItemStack &stack) {
    auto *p = fake::as(pl);
    if (!p) return false;
    if (p->inv_full) return false;
    for (auto &slot : p->inv) {
        if (slot.item_id == 0) {
            slot = stack;
            return true;
        }
    }
    p->inv.push_back(stack);
    return true;
}

bool can_override_camera() { return fake::current().sdk_can_camera; }

void set_camera(Vec3 pos, float yaw_deg, float pitch_deg) {
    auto &p = fake::current();
    p.cam_active = true;
    p.cam_pos = pos;
    p.cam_yaw = yaw_deg;
    p.cam_pitch = pitch_deg;
}

void clear_camera() { fake::current().cam_active = false; }

bool lock_player_move(bool locked) {
    auto &p = fake::current();
    if (!p.sdk_can_lock && locked) return false;
    p.move_locked = locked;
    return true;
}

Input read_input(const Player &) { return fake::current().input; }

void tell(const Player &, const std::string &text) {
    fake::current().messages.push_back(text);
}

}  // namespace plat
