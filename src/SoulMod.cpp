// SoulMod.cpp —— 灵魂出窍（自由视角）原生模组，LeviLauncher + preloader-android。
//
// 只用到下面这些【逆向确认】的接口（libminecraftpe.so 1.26.20，
// MD5 91f59829cceb47e82020ac5e471591b2，见 docs/静态分析补充.md）：
//   * UpdatePlayerFromCamera (VA 0x8a42900)：每帧按相机朝向转玩家
//     参数 x0 = 当前激活相机的 Camera，x2 = 玩家
//     定位方式（优先）：RTTI 接口
//       StrictTickingSystemFunctionAdapter<&UpdatePlayerFromCameraSystemUtil::
//       _tickUpdatePlayerFromCamera> 的 vtable 槽 6（tick，VA 0x8a7adb0），
//       tick 内部 3 次 BL 到 UpdatePlayerFromCamera；在这些 BL 目标里就地比对签名选出它。
//     兜底：全库扫字节签名（唯一命中），两条路结果会互相核对。
//   * x0 实际是 MinecraftCamera::CameraComponent（entt 里每个 0x118 字节）
//   * +0x28：朝向四元数 (x,y,z,w)
//   * +0x38：位置 vec3 —— 游戏自己的 CameraFlyMoveSystem（0x11e73fec 起）就是
//     pos(+0x38) += rotate(quat(+0x28), 方向) * 速度 * dt，和我们要做的一模一样
//     （v0.2.0 猜的 +0x18 是错的，真机上校验一直 0/30）
//   * /fc 指令：hook LoopbackPacketSender vtable 槽 3（send(Packet&)），
//     拦下 getId()==0x4d（CommandRequestPacket）且内容是 /fc 的包，不发给服务器
//
// 灵魂出窍时：
//   * 跳过原函数 → 身体不再跟着视角转，留在原地
//   * 把灵魂坐标写进 Camera+0x18 → 画面离开身体
//   * 屏幕按钮「前 / 后 / 上 / 下」控制飞行，滑屏照常转视角
//   * 摇杆仍然会让身体走动，出窍时别碰摇杆
#include <array>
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
#include <pl/memory/Vtable.hpp>

#include "SoulLogic.h"

namespace {

constexpr std::string_view kLib = "libminecraftpe.so";

// UpdatePlayerFromCamera，1.26.20 唯一命中（VA 0x8a42900）
constexpr std::string_view kSigUpdatePlayerFromCamera =
    "? ? ? D1 ? ? ? FD ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? A9 ? ? ? 91 "
    "54 D0 3B D5 ? ? ? 52";

// UpdatePlayerFromCamera 系统适配器的 RTTI 名（typeinfo 0x13793… 处的 name 字符串）
constexpr std::string_view kAdapterRtti =
    "34StrictTickingSystemFunctionAdapterIXadL_ZN32UpdatePlayerFromCameraSystemUtil"
    "27_tickUpdatePlayerFromCameraERK5ViewTI19StrictEntityContextJKN15MinecraftCamera"
    "15CameraComponentE8OptionalIKN13VanillaCamera31UpdatePlayerFromCameraComponentEES6_"
    "IKNS3_28RedirectCameraInputComponentEE7IncludeIJNS3_21ActiveCameraComponentEEEEERKS1_"
    "IS2_JS5_S9_SE_IJNS3_27DefaultInputCameraComponentEEEEERK14OptionalGlobalI29Camera"
    "ClientInstanceComponentEEEJEE";
constexpr std::size_t kAdapterTickSlot = 6;
constexpr std::size_t kTickScanBytes = 0x880;  // tick 函数长度（0x8a7adb0..0x8a7b630）

constexpr std::size_t kCameraPos = 0x38;  // CameraFlyMoveSystem 确认
constexpr std::size_t kCameraRot = 0x28;  // 已确认

constexpr const char *kModuleId = "soul_freecam";
constexpr const char *kBtnForward = "soul_freecam.forward";
constexpr const char *kBtnBack = "soul_freecam.back";
constexpr const char *kBtnUp = "soul_freecam.up";
constexpr const char *kBtnDown = "soul_freecam.down";

// 在某个地址上就地比对字节签名（"?" 为通配），不扫整个库
bool matchesAt(std::uintptr_t addr, std::string_view sig) {
    const auto *p = reinterpret_cast<const std::uint8_t *>(addr);
    std::size_t i = 0, k = 0;
    while (i < sig.size()) {
        while (i < sig.size() && sig[i] == ' ') ++i;
        if (i >= sig.size()) break;
        if (sig[i] == '?') {
            ++i;
        } else {
            const unsigned v = static_cast<unsigned>(std::strtoul(std::string(sig.substr(i, 2)).c_str(), nullptr, 16));
            if (p[k] != v) return false;
            i += 2;
        }
        ++k;
    }
    return true;
}

// tick 函数里所有 BL 的目标中（跳过只有一条 B 的跳板），找出符合签名的那个。
// 正常只会有 1 个；0 个或多个都视为失败。
std::uintptr_t findCalleeInTick(std::uintptr_t fn, std::size_t bytes, std::string_view sig) {
    std::uintptr_t found = 0;
    const auto *code = reinterpret_cast<const std::uint32_t *>(fn);
    for (std::size_t i = 0; i < bytes / 4; ++i) {
        const std::uint32_t insn = code[i];
        if ((insn >> 26) != 0x25) continue;  // BL imm26
        std::int64_t imm = insn & 0x3FFFFFF;
        if (imm & 0x2000000) imm -= 0x4000000;
        const std::uintptr_t target = fn + i * 4 + static_cast<std::uintptr_t>(imm * 4);
        if ((*reinterpret_cast<const std::uint32_t *>(target) >> 26) == 0x05) continue;  // 跳板
        if (!matchesAt(target, sig)) continue;
        if (found && found != target) return 0;  // 不唯一
        found = target;
    }
    return found;
}

using UpdatePlayerFromCameraFn = void (*)(void *camera, void *a1, void *player);
UpdatePlayerFromCameraFn gOrig = nullptr;
std::uintptr_t gTarget = 0;
const char *gTargetSource = "none";

// ---- /fc 指令：LoopbackPacketSender::send(Packet&) ----
constexpr std::string_view kSenderRtti = "20LoopbackPacketSender";
constexpr std::size_t kSenderSendSlot = 3;
constexpr int kCommandRequestPacketId = 0x4d;
using SendFn = void (*)(void *self, void *packet);
SendFn gOrigSend = nullptr;
std::uintptr_t gSendTarget = 0;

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
soul::Vec3 gLastCam{};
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
    std::snprintf(l1, sizeof l1, "SOUL %s  via:%s  fc:%d  check:%d/%d  calls:%u",
                  gSoul.active() ? "ON" : "off", gTargetSource, gSendTarget ? 1 : 0,
                  gValidator.progress(), soul::PosValidator::kNeeded, gCalls);
    const soul::Vec3 p = gSoul.active() ? gSoul.position() : gLastCam;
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
        gLastCam = *pos;
        gValidator.feed(camera, *pos);
        if (want) {
            if (gValidator.ok()) {
                gSoul.start(*pos);
                notice("soul: out of body");
            } else {
                gWant.store(false, std::memory_order_relaxed);
                notice("soul: camera not verified yet, wait a moment");
                gNotice += gTargetSource == std::string_view("none") ? " (no hook)" : "";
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

// 从 CommandRequestPacket 里找出命令字符串（libc++ std::string，短串/长串两种布局都认）
// 只在包里 0x28..0x80 之间找，找到第一个像字符串的就返回
bool readStdString(const char *base, std::string &out) {
    const auto b0 = static_cast<std::uint8_t>(base[0]);
    if ((b0 & 1) == 0) {  // 短串：首字节 = 长度<<1，内容紧跟其后
        const std::size_t n = b0 >> 1;
        if (n == 0 || n > 22) return false;
        out.assign(base + 1, n);
        return out.find('\0') == std::string::npos;
    }
    const auto cap = *reinterpret_cast<const std::uint64_t *>(base) & ~1ull;
    const auto size = *reinterpret_cast<const std::uint64_t *>(base + 8);
    const auto *ptr = *reinterpret_cast<const char *const *>(base + 16);
    if (!ptr || size == 0 || size > 256 || cap < size || cap > 4096 ||
        (reinterpret_cast<std::uintptr_t>(ptr) & 7) != 0) {
        return false;
    }
    out.assign(ptr, size);
    return out.find('\0') == std::string::npos;
}

bool isFcCommand(void *packet) {
    const char *p = static_cast<const char *>(packet);
    std::string text;
    for (std::size_t off = 0x28; off <= 0x80; off += 8) {
        if (!readStdString(p + off, text)) continue;
        // 去掉首尾空白和开头的 /
        std::size_t a = 0, b = text.size();
        while (a < b && (text[a] == ' ' || text[a] == '/')) ++a;
        while (b > a && text[b - 1] == ' ') --b;
        const std::string_view cmd(text.data() + a, b - a);
        if (cmd == "fc" || cmd == "FC" || cmd == "Fc") return true;
    }
    return false;
}

void sendDetour(void *self, void *packet) {
    if (packet) {
        using GetIdFn = int (*)(void *);
        auto **vt = *reinterpret_cast<void ***>(packet);
        const int id = reinterpret_cast<GetIdFn>(vt[2])(packet);  // Packet::getId 在槽 2
        if (id == kCommandRequestPacketId && isFcCommand(packet)) {
            gWant.store(!gWant.load(std::memory_order_relaxed), std::memory_order_relaxed);
            return;  // 吞掉，不发给服务器（否则会提示「未知命令」）
        }
    }
    if (gOrigSend) gOrigSend(self, packet);
}

void onButton(std::string_view id, pl::modmenu::ButtonEvent ev, float value) {
    using pl::modmenu::ButtonEvent;
    (void)value;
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
        // /fc 指令
        gSendTarget = pl::memory::resolveVtableFunction(kSenderRtti, kSenderSendSlot, kLib);
        if (gSendTarget) {
            const int rc2 = pl::memory::hook(reinterpret_cast<pl::memory::FuncPtr>(gSendTarget),
                                             reinterpret_cast<pl::memory::FuncPtr>(&sendDetour),
                                             reinterpret_cast<pl::memory::FuncPtr *>(&gOrigSend));
            log.info("LoopbackPacketSender::send @ {:#x}, hook rc={}",
                     static_cast<unsigned long long>(gSendTarget), rc2);
            if (rc2 != 0) gSendTarget = 0;
        } else {
            log.error("LoopbackPacketSender vtable not found, /fc unavailable");
        }
        // 1) 逆向接口：RTTI → 系统适配器 vtable 槽 6（tick）→ tick 里调用的、
        //    且字节符合签名的那个函数（就地比对，不扫整个库）
        std::uintptr_t viaRtti = 0;
        const std::uintptr_t tick = pl::memory::resolveVtableFunction(kAdapterRtti, kAdapterTickSlot, kLib);
        if (tick) viaRtti = findCalleeInTick(tick, kTickScanBytes, kSigUpdatePlayerFromCamera);
        // 2) 字节签名，用来核对
        const std::uintptr_t viaSig = pl::memory::resolveSignature(kSigUpdatePlayerFromCamera, kLib);
        log.info("UpdatePlayerFromCamera: adapter tick {:#x}, via rtti {:#x}, via sig {:#x}",
                 static_cast<unsigned long long>(tick), static_cast<unsigned long long>(viaRtti),
                 static_cast<unsigned long long>(viaSig));

        if (viaRtti && viaSig && viaRtti != viaSig) {
            // 两条路不一致：不冒险，功能关闭
            log.error("rtti and signature disagree, freecam disabled");
            gTargetSource = "conflict";
            return true;
        }
        gTarget = viaRtti ? viaRtti : viaSig;
        gTargetSource = viaRtti && viaSig ? "rtti+sig" : viaRtti ? "rtti" : viaSig ? "sig" : "none";
        if (!gTarget) {
            log.error("UpdatePlayerFromCamera not found (game version changed?)");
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
            registerHoldButton(kBtnForward, "灵魂前进", "前") &&
            registerHoldButton(kBtnBack, "灵魂后退", "后") &&
            registerHoldButton(kBtnUp, "灵魂上升", "上") &&
            registerHoldButton(kBtnDown, "灵魂下降", "下");
        if (!ok) self().getLogger().error("failed to register menu/buttons");
        return true;
    }

    bool disable() {
        gWant.store(false, std::memory_order_relaxed);
        for (const char *id : {kBtnForward, kBtnBack, kBtnUp, kBtnDown}) {
            pl::modmenu::unregisterButton(id);
        }
        pl::modmenu::unregisterModule(kModuleId);
        return true;
    }

    bool unload() {
        gWant.store(false, std::memory_order_relaxed);
        if (gSendTarget) {
            pl::memory::unhook(reinterpret_cast<pl::memory::FuncPtr>(gSendTarget),
                               reinterpret_cast<pl::memory::FuncPtr>(&sendDetour));
            gSendTarget = 0;
        }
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
