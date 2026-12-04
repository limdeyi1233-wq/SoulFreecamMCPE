// Hooks.cpp —— 签名扫描 + 挂载 + 运行时探针。
//
// 目前工程里有两种东西：
//   1) 已验证的签名（从参考包 bedrock_toolbox_native 0.2.0 里挖出来的）
//   2) 一个「只读」探针：hook LocalPlayer::applyTurnDelta，把 this 指针和
//      附近的原始内存打到日志里。目的是不靠全量分析也能反推 LocalPlayer
//      的字段偏移（坐标 / 朝向）。
//
// 注意：0.2.0 那个包的 Freecam 本身也是半成品 —— 它的 init 只打了一行
//   "[Freecam] Awaiting 1.21.130.3 camera/input signatures; ModMenu & Soul button ready."
// 也就是说它只有偏移累加，没有真正改相机。别指望从它那儿抄到完整实现。
//
// 格式：空格分隔的字节串，单个 '?' 表示任意字节。
// （不是 "??" —— SDK 的 resolveSignature 以单个 '?' 为通配。）
#include "game/Hooks.h"

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include <pl/Logger.hpp>
#include <pl/Mod.hpp>
#include <pl/memory/Hook.hpp>
#include <pl/memory/Signature.hpp>

#include "features/ElytraSwap.h"
#include "features/Freecam.h"
#include "mod/MyMod.h"

namespace elytraswap::game {

namespace {

constexpr std::string_view kMinecraftLib = "libminecraftpe.so";

// ---- 已验证的签名 ----------------------------------------------------
// 来源：bedrock_toolbox_native-0.2.0-arm64-v8a 里的
//       bedrock_toolbox::offsets::kSig*（.data.rel.ro 里的 string_view，
//       按重定位表取到 .rodata 中的原始字节串）。
// 在本机 libminecraftpe.so（MD5 91f59829…）上唯一命中：
//       applyTurnDelta -> 0x0af60400
//       getFov         -> 0x0b7c9244
constexpr std::string_view kSigLocalPlayerApplyTurnDelta =
    "? ? ? D1 ? ? ? FD ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 "
    "56 D0 3B D5 F3 03 00 AA F4 03 01 AA ? ? ? F9 ? ? ? F8 ? ? ? F9 ? ? ? F9";

constexpr std::string_view kSigLevelRendererPlayerGetFov =
    "? ? ? FC ? ? ? 6D ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? 91 "
    "08 40 20 1E F4 03 01 2A";

// ---- 仍然缺的 -------------------------------------------------------
// 真正的「每帧」入口：相机位置上屏前最后写一次的那个函数。
constexpr std::string_view kSigUpdatePlayerFromCamera = "";
[[maybe_unused]] constexpr std::string_view kSigGetPerspective = "";
// ---------------------------------------------------------------------

using FrameHookFn = void (*)(void *self, void *camera);

FrameHookFn gOrigUpdatePlayerFromCamera = nullptr;
bool gFrameHooked = false;

// ===================== 调试探针：applyTurnDelta ======================
// 只读探针：不改变游戏逻辑，只把内存打出来。
// 不想用的时候把 kDumpTurnDelta 改成 false，就完全不 hook。
constexpr bool kDumpTurnDelta = true;
constexpr int kDumpCalls = 3;        // 只打前 3 次，避免刷爆日志
constexpr int kSelfDumpBytes = 0x100;  // this 指针附近 dump 多少字节

// MCPE 里是 LocalPlayer::applyTurnDelta(Vec2 const&)，即 (this, &delta)。
// 先调原函数再打日志：进函数时 x0/x1 还没被我们碰过，转发最安全。
using TurnDeltaFn = void (*)(void *self, const float *delta);
TurnDeltaFn gOrigTurnDelta = nullptr;
bool gTurnDeltaHooked = false;
int gTurnDeltaCalls = 0;

void dump_hex(const char *tag, const void *ptr, int n) {
    auto &logger = MyMod::instance().getSelf().getLogger();
    if (ptr == nullptr) {
        logger.warn("[Probe] {}: nullptr", tag);
        return;
    }
    const auto *p = static_cast<const unsigned char *>(ptr);
    for (int off = 0; off < n; off += 16) {
        std::string line;
        line.reserve(16 * 3);
        char cell[8];
        for (int i = 0; i < 16 && off + i < n; ++i) {
            std::snprintf(cell, sizeof(cell), "%02x ", p[off + i]);
            line += cell;
        }
        logger.info("[Probe] {} +{:03x}: {}", tag, off, line);
    }
}

void turnDeltaDetour(void *self, const float *delta) {
    if (gOrigTurnDelta) {
        gOrigTurnDelta(self, delta);
    }
    if (gTurnDeltaCalls >= kDumpCalls) {
        return;
    }
    ++gTurnDeltaCalls;

    auto &logger = MyMod::instance().getSelf().getLogger();
    logger.info("[Probe] applyTurnDelta #{} self={:#x} delta={:#x}",
                gTurnDeltaCalls, (unsigned long long)self,
                (unsigned long long)delta);
    if (delta != nullptr) {
        logger.info("[Probe]   delta = ({}, {})", delta[0], delta[1]);
        dump_hex("delta", delta, 0x10);
    }
    if (self != nullptr) {
        const auto vtable = *reinterpret_cast<const unsigned long long *>(self);
        logger.info("[Probe]   vtable = {:#x}", vtable);
        dump_hex("self", self, kSelfDumpBytes);
    }
}
// =====================================================================

// 只扫描、不挂载：把「这条签名在这台设备上到底命不命中」打出来。
void probe(const char *name, std::string_view sig) {
    auto &logger = MyMod::instance().getSelf().getLogger();
    if (sig.empty()) {
        logger.warn("[Sig] {}: 空（还没填）", name);
        return;
    }
    const auto addr = pl::memory::resolveSignature(sig, kMinecraftLib);
    if (addr == 0) {
        logger.warn("[Sig] {}: 扫描失败（版本不匹配或签名写错）", name);
        return;
    }
    logger.info("[Sig] {}: 命中 {:#x}", name, (unsigned long long)addr);

    // 把命中处前 32 字节打出来：和设备上文件里的字节对不上，
    // 就说明签名落到了别的地方（不是函数入口）。
    const auto *p = reinterpret_cast<const unsigned char *>(addr);
    std::string line;
    char cell[8];
    for (int i = 0; i < 32; ++i) {
        std::snprintf(cell, sizeof(cell), "%02x ", p[i]);
        line += cell;
    }
    logger.info("[Sig] {}: 前 32 字节 = {}", name, line);
}

bool hook_turn_delta_probe() {
    if (!kDumpTurnDelta) return false;
    const auto addr = pl::memory::resolveSignature(kSigLocalPlayerApplyTurnDelta,
                                                   kMinecraftLib);
    if (addr == 0) return false;

    const int rc = pl::memory::hook(
        reinterpret_cast<pl::memory::FuncPtr>(addr),
        reinterpret_cast<pl::memory::FuncPtr>(&turnDeltaDetour),
        reinterpret_cast<pl::memory::FuncPtr *>(&gOrigTurnDelta));
    gTurnDeltaHooked = (rc == 0);
    return gTurnDeltaHooked;
}

// 每帧 hook 的 detour（还没接上，签名缺）
void updatePlayerFromCameraDetour(void *self, void *camera) {
    if (gOrigUpdatePlayerFromCamera) {
        gOrigUpdatePlayerFromCamera(self, camera);
    }

    const plat::Player player = plat::local_player();
    if (!plat::valid(player)) return;

    on_frame(player, 1.0f / 20.0f);
}

bool hook_frame() {
    if (kSigUpdatePlayerFromCamera.empty()) return false;

    const auto addr = pl::memory::resolveSignature(kSigUpdatePlayerFromCamera,
                                                   kMinecraftLib);
    if (addr == 0) return false;

    const int rc = pl::memory::hook(
        reinterpret_cast<pl::memory::FuncPtr>(addr),
        reinterpret_cast<pl::memory::FuncPtr>(&updatePlayerFromCameraDetour),
        reinterpret_cast<pl::memory::FuncPtr *>(&gOrigUpdatePlayerFromCamera));
    gFrameHooked = (rc == 0);
    return gFrameHooked;
}

}  // namespace

bool install_hooks() {
    auto &logger = MyMod::instance().getSelf().getLogger();

    probe("LocalPlayer::applyTurnDelta", kSigLocalPlayerApplyTurnDelta);
    probe("LevelRendererPlayer::getFov", kSigLevelRendererPlayerGetFov);

    if (hook_turn_delta_probe()) {
        logger.info("[Probe] applyTurnDelta 已挂上，进世界后看前 3 次的 dump");
    } else {
        logger.warn("[Probe] applyTurnDelta 没挂上（签名没命中）");
    }

    gFrameHooked = hook_frame();

    if (!gFrameHooked) {
        logger.warn("[Hook] UpdatePlayerFromCamera signature not set - "
                    "freecam and elytra land-restore will not run");
    } else {
        logger.info("[Hook] UpdatePlayerFromCamera hooked");
    }
    return gFrameHooked;
}

void remove_hooks() {
    if (gTurnDeltaHooked) {
        const auto addr = pl::memory::resolveSignature(kSigLocalPlayerApplyTurnDelta,
                                                       kMinecraftLib);
        if (addr != 0) {
            pl::memory::unhook(
                reinterpret_cast<pl::memory::FuncPtr>(addr),
                reinterpret_cast<pl::memory::FuncPtr>(&turnDeltaDetour));
        }
        gTurnDeltaHooked = false;
        gOrigTurnDelta = nullptr;
    }

    if (!gFrameHooked) return;
    if (!kSigUpdatePlayerFromCamera.empty()) {
        const auto addr = pl::memory::resolveSignature(kSigUpdatePlayerFromCamera,
                                                       kMinecraftLib);
        if (addr != 0) {
            pl::memory::unhook(
                reinterpret_cast<pl::memory::FuncPtr>(addr),
                reinterpret_cast<pl::memory::FuncPtr>(&updatePlayerFromCameraDetour));
        }
    }
    gFrameHooked = false;
    gOrigUpdatePlayerFromCamera = nullptr;
}

void on_frame(const plat::Player &pl, float dt) {
    const auto &cfg = MyMod::instance().config();
    elytra::tick(pl, dt, cfg);
    freecam::tick(pl, dt, cfg);
}

}  // namespace elytraswap::game
