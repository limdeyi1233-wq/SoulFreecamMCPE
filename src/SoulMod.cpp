// SoulMod.cpp —— 灵魂出窍（自由视角）原生模组，LeviLauncher + preloader-android。
//
// 只用到下面这些【已静态确认】的东西（libminecraftpe.so 1.26.20，
// MD5 91f59829cceb47e82020ac5e471591b2，见 docs/静态分析补充.md）：
//   * UpdatePlayerFromCamera (VA 0x8a42900)：每帧按相机朝向转玩家；签名唯一命中
//     参数 x0 = Camera*，x2 = 玩家
//   * Camera+0x28：朝向四元数 (x,y,z,w)
// 唯一的推测：
//   * Camera+0x18：位置。运行时先用 PosValidator 校验 30 帧，过了才允许写。
//
// 灵魂出窍时：
//   * 跳过原函数 → 身体不再跟着视角转，留在原地
//   * 把灵魂坐标写进 Camera+0x18 → 画面离开身体
//   * 屏幕按钮「前 / 后 / 上 / 下」控制飞行，滑屏照常转视角
//   * 摇杆仍然会让身体走动，出窍时别碰摇杆
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <span>
#include <string>
#include <string_view>

#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>
#include <pl/memory/Hook.hpp>
#include <pl/memory/Signature.hpp>

#include "SoulLogic.h"

namespace {

constexpr std::string_view kLib = "libminecraftpe.so";

// UpdatePlayerFromCamera，1.26.20 唯一命中（VA 0x8a42900）
constexpr std::string_view kSigUpdatePlayerFromCamera =
    "? ? ? D1 ? ? ? FD ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? A9 ? ? ? 91 "
    "54 D0 3B D5 ? ? ? 52";

constexpr std::size_t kCameraPos = 0x18;  // 推测，运行时校验
constexpr std::size_t kCameraRot = 0x28;  // 已确认

constexpr const char *kModuleId = "soul_freecam";
constexpr const char *kBtnToggle = "soul_freecam.toggle";
constexpr const char *kBtnForward = "soul_freecam.forward";
constexpr const char *kBtnBack = "soul_freecam.back";
constexpr const char *kBtnUp = "soul_freecam.up";
constexpr const char *kBtnDown = "soul_freecam.down";

using UpdatePlayerFromCameraFn = void (*)(void *camera, void *a1, void *player);
UpdatePlayerFromCameraFn gOrig = nullptr;
std::uintptr_t gTarget = 0;

// ---- 按钮线程写、游戏线程读 ----
std::atomic<bool> gWant{false};
std::atomic<bool> gFwd{false}, gBack{false}, gUp{false}, gDown{false};
std::atomic<float> gSpeed{8.f};
std::atomic<float> gMaxDist{64.f};
std::atomic<bool> gShowHud{true};

// ---- 只在游戏线程用 ----
soul::Soul gSoul;
soul::PosValidator gValidator;
std::chrono::steady_clock::time_point gLast{};
unsigned gCalls = 0;
std::string gNotice;
std::chrono::steady_clock::time_point gNoticeUntil{};

void notice(std::string text) {
    gNotice = std::move(text);
    gNoticeUntil = std::chrono::steady_clock::now() + std::chrono::seconds(3);
}

void drawHud() {
    if (!gShowHud.load(std::memory_order_relaxed)) {
        pl::modmenu::submitDrawCommands(kModuleId, {});
        return;
    }
    char l1[128], l2[128], l3[128];
    std::snprintf(l1, sizeof l1, "SOUL %s  check:%d/%d  calls:%u", gSoul.active() ? "ON" : "off",
                  gValidator.progress(), soul::PosValidator::kNeeded, gCalls);
    const soul::Vec3 p = gSoul.active() ? gSoul.position() : soul::Vec3{};
    std::snprintf(l2, sizeof l2, "cam %.1f %.1f %.1f  dist %.1f", p.x, p.y, p.z,
                  gSoul.active() ? gSoul.distance() : 0.f);
    const bool showNotice = std::chrono::steady_clock::now() < gNoticeUntil;
    std::snprintf(l3, sizeof l3, "%s", showNotice ? gNotice.c_str() : "");

    pl::modmenu::DrawCommand cmds[3]{};
    const char *texts[3] = {l1, l2, l3};
    for (int i = 0; i < 3; ++i) {
        cmds[i].type = pl::modmenu::DrawCommandType::Text;
        cmds[i].x = 24.f;
        cmds[i].y = 120.f + 20.f * static_cast<float>(i);
        cmds[i].size = 14.f;
        cmds[i].color = i == 2 ? 0xFFFFD040u : (gSoul.active() ? 0xFF80E0FFu : 0xFFFFFFFFu);
        cmds[i].text = texts[i];
    }
    pl::modmenu::submitDrawCommands(kModuleId, std::span<const pl::modmenu::DrawCommand>(cmds, 3));
}

void updatePlayerFromCameraDetour(void *camera, void *a1, void *player) {
    ++gCalls;
    const auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - gLast).count();
    // 超过 1 秒没被调用 = 换世界 / 退出过，安全起见全部复位
    if (gLast.time_since_epoch().count() == 0 || dt > 1.f) {
        if (gSoul.active()) {
            gSoul.stop();
            gWant.store(false, std::memory_order_relaxed);
        }
        gValidator.reset();
        dt = 0.f;
    }
    if (dt > 0.1f) dt = 0.1f;
    gLast = now;

    if (!camera) {
        if (gOrig) gOrig(camera, a1, player);
        return;
    }

    auto *pos = reinterpret_cast<soul::Vec3 *>(static_cast<char *>(camera) + kCameraPos);
    const auto *rot = reinterpret_cast<const soul::Quat *>(static_cast<char *>(camera) + kCameraRot);
    const bool want = gWant.load(std::memory_order_relaxed);

    if (!gSoul.active()) {
        gValidator.feed(camera, *pos);
        if (want) {
            if (gValidator.ok()) {
                gSoul.start(*pos);
                notice("soul: out of body");
            } else {
                gWant.store(false, std::memory_order_relaxed);
                notice("soul: camera not verified yet, wait a moment");
            }
        }
    } else if (!want) {
        gSoul.stop();
        notice("soul: back to body");
    }

    if (gSoul.active()) {
        const soul::Input in{gFwd.load(std::memory_order_relaxed),
                             gBack.load(std::memory_order_relaxed),
                             gUp.load(std::memory_order_relaxed),
                             gDown.load(std::memory_order_relaxed)};
        const soul::Settings st{gSpeed.load(std::memory_order_relaxed),
                                gMaxDist.load(std::memory_order_relaxed)};
        *pos = gSoul.step(*rot, in, dt, st);
        if (gCalls % 6 == 0) drawHud();
        return;  // 不调原函数：身体不跟着视角转
    }

    if (gCalls % 6 == 0) drawHud();
    if (gOrig) gOrig(camera, a1, player);
}

void onButton(std::string_view id, pl::modmenu::ButtonEvent ev, float value) {
    using pl::modmenu::ButtonEvent;
    if (id == kBtnToggle) {
        if (ev == ButtonEvent::StateChanged) {
            gWant.store(value > 0.5f, std::memory_order_relaxed);
        } else if (ev == ButtonEvent::Click) {
            gWant.store(!gWant.load(std::memory_order_relaxed), std::memory_order_relaxed);
        }
        return;
    }
    std::atomic<bool> *flag = id == kBtnForward ? &gFwd
                              : id == kBtnBack  ? &gBack
                              : id == kBtnUp    ? &gUp
                              : id == kBtnDown  ? &gDown
                                                : nullptr;
    if (!flag) return;
    if (ev == ButtonEvent::Down) flag->store(true, std::memory_order_relaxed);
    if (ev == ButtonEvent::Up) flag->store(false, std::memory_order_relaxed);
}

void onConfig(std::string_view, std::string_view key, std::string_view value) {
    const std::string v(value);
    if (key == "speed") {
        const float f = std::strtof(v.c_str(), nullptr);
        if (f > 0.f) gSpeed.store(f, std::memory_order_relaxed);
    } else if (key == "maxDistance") {
        const float f = std::strtof(v.c_str(), nullptr);
        if (f > 0.f) gMaxDist.store(f, std::memory_order_relaxed);
    } else if (key == "showHud") {
        gShowHud.store(v == "true" || v == "1", std::memory_order_relaxed);
    }
}

void onModuleToggle(std::string_view, bool enabled) {
    if (!enabled) gWant.store(false, std::memory_order_relaxed);
}

bool registerHoldButton(const char *id, const char *name, const char *label) {
    return pl::modmenu::ButtonBuilder(id, name)
        .moduleId(kModuleId)
        .label(label)
        .behavior(pl::modmenu::ButtonBehavior::Hold)
        .onEvent(onButton)
        .registerButton();
}

class SoulMod {
public:
    static SoulMod &instance() {
        static SoulMod mod;
        return mod;
    }

    bool load() {
        auto &log = self().getLogger();
        gTarget = pl::memory::resolveSignature(kSigUpdatePlayerFromCamera, kLib);
        if (!gTarget) {
            log.error("UpdatePlayerFromCamera signature not found (game version changed?)");
            return true;  // 不阻塞游戏启动，只是功能不可用
        }
        const int rc = pl::memory::hook(reinterpret_cast<pl::memory::FuncPtr>(gTarget),
                                        reinterpret_cast<pl::memory::FuncPtr>(&updatePlayerFromCameraDetour),
                                        reinterpret_cast<pl::memory::FuncPtr *>(&gOrig));
        log.info("UpdatePlayerFromCamera @ {:#x}, hook rc={}", static_cast<unsigned long long>(gTarget), rc);
        if (rc != 0) gTarget = 0;
        return true;
    }

    bool enable() {
        const bool ok =
            pl::modmenu::ModuleBuilder(kModuleId, "灵魂出窍")
                .modId(self().getId())
                .description("灵魂离开身体自由飞行，身体留在原地。")
                .defaultEnabled(true)
                .onToggle(onModuleToggle)
                .config("speed", "飞行速度（格/秒）", pl::modmenu::ConfigType::SliderFloat, "8", "1", "40")
                .config("maxDistance", "最远距离（格）", pl::modmenu::ConfigType::SliderFloat, "64", "8", "256")
                .config("showHud", "显示诊断文字", pl::modmenu::ConfigType::Toggle, "true")
                .onConfigChanged(onConfig)
                .registerModule() &&
            pl::modmenu::ButtonBuilder(kBtnToggle, "灵魂出窍开关")
                .moduleId(kModuleId)
                .label("魂")
                .behavior(pl::modmenu::ButtonBehavior::Toggle)
                .stylePreset(pl::modmenu::ButtonStylePreset::Accent)
                .onEvent(onButton)
                .registerButton() &&
            registerHoldButton(kBtnForward, "灵魂前进", "前") &&
            registerHoldButton(kBtnBack, "灵魂后退", "后") &&
            registerHoldButton(kBtnUp, "灵魂上升", "上") &&
            registerHoldButton(kBtnDown, "灵魂下降", "下");
        if (!ok) self().getLogger().error("failed to register menu/buttons");
        return true;
    }

    bool disable() {
        gWant.store(false, std::memory_order_relaxed);
        for (const char *id : {kBtnToggle, kBtnForward, kBtnBack, kBtnUp, kBtnDown}) {
            pl::modmenu::unregisterButton(id);
        }
        pl::modmenu::unregisterModule(kModuleId);
        return true;
    }

    bool unload() {
        gWant.store(false, std::memory_order_relaxed);
        if (gTarget) {
            pl::memory::unhook(reinterpret_cast<pl::memory::FuncPtr>(gTarget),
                               reinterpret_cast<pl::memory::FuncPtr>(&updatePlayerFromCameraDetour));
            gTarget = 0;
        }
        return true;
    }

private:
    SoulMod() : mSelf(*ll::mod::NativeMod::current()) {}
    ll::mod::NativeMod &self() const { return mSelf; }
    ll::mod::NativeMod &mSelf;
};

}  // namespace

PL_REGISTER_MOD(SoulMod, SoulMod::instance())
