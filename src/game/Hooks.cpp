// Hooks.cpp —— 游戏内存层（相机 / 输入 / 本地玩家）
//
// 这一版来自 Gemini 给的实现思路，我做了三件事：
//   1. 还原被传输过滤掉的 [invalid URL]（.store( / logger.info( / 库名）
//   2. 补 <algorithm> / <cstddef>（std::clamp、std::size_t）
//   3. 增加 player_pos 缓存：覆盖相机时基准位置会被我们自己写脏，
//      所以只在「没覆盖」的帧里记录玩家位置，Freecam 用它当锚点
//
// ⚠ 下面这些偏移（0x1B8 / 0x430 / 0x614 / 0x28 / 0x8 …）是硬编码的，
//   没有在真机上验证过。填错的表现是闪退或相机乱飞，不是编译错误。
#include "game/Hooks.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <span>
#include <string>
#include <string_view>

#include <pl/Logger.hpp>
#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>
#include <pl/memory/Hook.hpp>
#include <pl/memory/Signature.hpp>

#include "features/ElytraSwap.h"
#include "features/Freecam.h"
#include "game/Bridge.h"
#include "mod/MyMod.h"
#include "platform.h"

namespace elytraswap::game {

namespace {

constexpr std::string_view kMinecraftLib = "libminecraftpe.so";

constexpr std::size_t kCameraOrientationOffset = 0x28;
constexpr std::size_t kClientInstanceLevelRenderer = 0x1B8;
constexpr std::size_t kLevelRendererPlayer = 0x430;
constexpr std::size_t kLevelRendererPlayerCamPos = 0x614;
constexpr std::size_t kActorEntityContext = 0x8;
constexpr std::uint32_t kMoveInputComponentId = 0x018B1887;

// ---- 以下由 RTTI/vtable 静态分析确认（libminecraftpe.so MD5 91f59829...）----
// LocalPlayer vtable 地址点（typeinfo @0x139f8a30，表头 @0x139f7a00）
constexpr std::uintptr_t kLocalPlayerVtableAddrPoint = 0x139f7a10u;
// ClientInstance 主 vtable 槽 31 = getLocalPlayer()（函数 0x9b7f7b0，
// 读 this+0x240 的实体引用，有效才返回 LocalPlayer*，否则返回 nullptr）
constexpr std::size_t kClientInstanceGetLocalPlayerSlot = 31;
// Camera 结构：+0x28..+0x34 是朝向四元数（已由 0x11e99cd0 getForward 确认）。
// 位置向量的偏移【未确认】：Camera 的比较函数 0x11e99a2c 依次比 +0x18/+0x1c/+0x20、
// 再比 +0x28.. 朝向，所以 +0x18 最可能是 mPosition。运行时会再自动校验一遍。
constexpr int kCameraPosGuess = 0x18;

constexpr std::string_view kSigUpdatePlayerFromCamera =
    "? ? ? D1 ? ? ? FD ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? A9 ? ? ? 91 "
    "54 D0 3B D5 ? ? ? 52";

constexpr std::string_view kSigGetPerspective =
    "? ? ? A9 FD 03 00 91 ? ? ? F9 ? ? ? F9 ? ? ? F9 00 01 3F D6 ? ? ? F9 "
    "? ? ? F9 ? ? ? A8 20 00 1F D6 ? ? ? A9 FD 03 00 91";

constexpr std::string_view kSigLocalPlayerApplyTurnDelta =
    "? ? ? D1 ? ? ? FD ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 "
    "56 D0 3B D5 F3 03 00 AA F4 03 01 AA ? ? ? F9 ? ? ? F8 ? ? ? F9 ? ? ? F9";

constexpr std::string_view kSigClientInstanceUpdate =
    "? ? ? FC ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 "
    "? ? ? 91 ? ? ? D1 59 D0 3B D5 ? ? ? 52 F5 03 02 2A";

constexpr std::string_view kSigClientInstanceGetLocalPlayer =
    "? ? ? D1 ? ? ? A9 ? ? ? F9 ? ? ? 91 53 D0 3B D5 E8 03 00 AA ? ? ? 91 "
    "? ? ? F9 ? ? ? 91 ? ? ? F8 ? ? ? ? ? ? ? 91 ? ? ? ? ? ? ? 36 ? ? ? 91 "
    "? ? ? 52 ? ? ? ? ? ? ? ? E0 03 1F AA ? ? ? F9 ? ? ? F8 1F 01 09 EB "
    "? ? ? 54 ? ? ? A9 ? ? ? F9 ? ? ? 91 C0 03 5F D6 ? ? ? ? C0 03 5F D6";

struct RawVec2 {
    float x, y;
};
struct RawVec3 {
    float x, y, z;
};

struct MoveInputStateRaw {
    std::uint32_t flags;
    RawVec2 analogMove;
    std::uint8_t pad[4];
};

struct MoveInputComponentRaw {
    MoveInputStateRaw inputState;
    MoveInputStateRaw rawInputState;
    std::uint8_t holdAutoJumpTicks;
    std::uint8_t pad[3];
    RawVec2 move;
    RawVec2 lookDelta;
    RawVec2 interactDir;
    RawVec3 displacement;
    RawVec3 displacementDelta;
    RawVec3 cameraOrientation;
    std::uint16_t flags;
    std::uint8_t paddling[2];
};

template <typename T>
inline T readField(const void *ptr, std::size_t offset) {
    T val{};
    std::memcpy(&val, static_cast<const char *>(ptr) + offset, sizeof(T));
    return val;
}

MoveInputComponentRaw *getMoveInput(void *localPlayer) {
    if (!localPlayer) return nullptr;
    const void *ctx = static_cast<const char *>(localPlayer) + kActorEntityContext;
    const void *registry = readField<const void *>(ctx, 0x8);
    if (!registry) return nullptr;

    const auto *buckets = readField<const std::size_t *>(registry, 0x38);
    const auto *bucketsEnd = readField<const std::size_t *>(registry, 0x40);
    const char *nodes = readField<const char *>(registry, 0x50);
    const char *nodesEnd = readField<const char *>(registry, 0x58);
    if (!buckets || bucketsEnd <= buckets || !nodes || nodesEnd <= nodes) return nullptr;

    const std::size_t bucketCount = static_cast<std::size_t>(bucketsEnd - buckets);
    if (bucketCount == 0 || (bucketCount & (bucketCount - 1)) != 0) return nullptr;

    const std::size_t nodeCount = static_cast<std::size_t>(nodesEnd - nodes) / 0x20;
    std::size_t index = buckets[(bucketCount - 1) & kMoveInputComponentId];
    const void *storage = nullptr;
    for (std::size_t rem = nodeCount; rem && index < nodeCount; --rem) {
        const char *node = nodes + index * 0x20;
        if (readField<std::uint32_t>(node, 0x8) == kMoveInputComponentId) {
            storage = readField<const void *>(node, 0x10);
            break;
        }
        index = readField<std::size_t>(node, 0x0);
    }
    if (!storage) return nullptr;

    const std::uint32_t entity = readField<std::uint32_t>(ctx, 0x10);
    const std::uint32_t idx = entity & 0x3FFFFu;
    const std::uint32_t gen = entity & 0xFFFC0000u;

    const auto *spBegin = readField<const std::uint32_t *const *>(storage, 0x8);
    const auto *spEnd = readField<const std::uint32_t *const *>(storage, 0x10);
    const std::size_t spPage = idx / 2048u;
    if (!spBegin || spEnd <= spBegin || spPage >= static_cast<std::size_t>(spEnd - spBegin)) {
        return nullptr;
    }
    const std::uint32_t *sparse = spBegin[spPage];
    if (!sparse) return nullptr;

    const std::uint32_t packed = sparse[idx % 2048u];
    if ((packed ^ gen) >= 0x3FFFFu) return nullptr;
    const std::uint32_t pIdx = packed & 0x3FFFFu;

    auto *const *plBegin = readField<MoveInputComponentRaw *const *>(storage, 0x50);
    auto *const *plEnd = readField<MoveInputComponentRaw *const *>(storage, 0x58);
    const std::size_t plPage = pIdx / 128u;
    if (!plBegin || plEnd <= plBegin || plPage >= static_cast<std::size_t>(plEnd - plBegin)) {
        return nullptr;
    }
    MoveInputComponentRaw *payload = plBegin[plPage];
    return payload ? payload + (pIdx % 128u) : nullptr;
}

using UpdatePlayerFn = void (*)(void *, void *, void *);
using GetPerspectiveFn = int (*)(void *);
using ClientInstanceUpdFn = void *(*)(void *, bool);
using GetLocalPlayerFn = void *(*)(void *);

UpdatePlayerFn gOrigUpdatePlayer = nullptr;
GetPerspectiveFn gOrigPerspective = nullptr;
ClientInstanceUpdFn gOrigClientUpdate = nullptr;
GetLocalPlayerFn gGetLocalPlayer = nullptr;

std::uintptr_t gAddrUpdatePlayer = 0;
std::uintptr_t gAddrPerspective = 0;
std::uintptr_t gAddrClientUpdate = 0;

std::uintptr_t gModuleBase = 0;
std::uintptr_t gLocalPlayerVtable = 0;

std::atomic<void *> gCachedPlayer{nullptr};
std::atomic<bool> gOverrideCam{false};
std::atomic<bool> gLockMove{false};
std::atomic<float> gTargetCamX{0.f};
std::atomic<float> gTargetCamY{0.f};
std::atomic<float> gTargetCamZ{0.f};
std::atomic<float> gBaseCamX{0.f};
std::atomic<float> gBaseCamY{0.f};
std::atomic<float> gBaseCamZ{0.f};
std::atomic<float> gYawDeg{0.f};
std::atomic<float> gPitchDeg{0.f};

// 玩家真实坐标（LocalPlayer + 0x228 -> StateVectorComponent -> Vec3）
std::atomic<float> gPlayerX{0.f};
std::atomic<float> gPlayerY{0.f};
std::atomic<float> gPlayerZ{0.f};
// 自动探测到的「相机坐标」在 LevelRenderer 里的偏移（-1 = 还没找到）
std::atomic<int> gCamPosOffset{-1};
// 0 = LevelRendererPlayer 里，1 = LevelRenderer 里
std::atomic<int> gCamPosBase{-1};

// 只在「没覆盖相机」的帧里更新，作为 Freecam 的锚点
std::atomic<float> gPlayerPosX{0.f};
std::atomic<float> gPlayerPosY{0.f};
std::atomic<float> gPlayerPosZ{0.f};

// Camera 对象里的位置字段是否已校验可用（见 kCameraPosGuess）
std::atomic<bool> gCameraObjPosOk{false};
std::atomic<int> gCameraObjCalls{0};

inline bool plausibleWorldPos(const RawVec3 &v) {
    auto ok = [](float f) { return std::isfinite(f) && std::fabs(f) < 3.0e7f; };
    return ok(v.x) && ok(v.y) && ok(v.z) && v.y > -2048.f && v.y < 4096.f &&
           !(v.x == 0.f && v.y == 0.f && v.z == 0.f);
}

float gSavedQuat[4]{0.f, 0.f, 0.f, 1.f};
void *gSavedCamera = nullptr;
bool gWasActive = false;
auto gLastFrame = std::chrono::steady_clock::now();

inline void *getLevelRendererPlayer(void *client) {
    if (!client) return nullptr;
    void *lr = readField<void *>(client, kClientInstanceLevelRenderer);
    return lr ? readField<void *>(lr, kLevelRendererPlayer) : nullptr;
}

void quatToYawPitch(const float q[4], float &yawDeg, float &pitchDeg) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const float fx = -2.0f * (x * z + w * y);
    const float fy = -2.0f * (y * z - w * x);
    const float fz = -(1.0f - 2.0f * (x * x + y * y));
    constexpr float kRad2Deg = 57.2957795f;
    pitchDeg = std::asin(std::clamp(-fy, -1.0f, 1.0f)) * kRad2Deg;
    yawDeg = std::atan2(-fx, fz) * kRad2Deg;
}

// applyTurnDelta 的第一个参数就是 LocalPlayer*（玩家转身时被调用）。
// 用它来认人，比扫内存安全得多：这个指针是游戏自己传进来的，一定有效。
using TurnDeltaFn = void (*)(void *, const void *);
TurnDeltaFn gOrigTurnDelta = nullptr;
std::uintptr_t gAddrTurnDelta = 0;

void turnDeltaDetour(void *self, const void *delta) {
    if (self && gLocalPlayerVtable != 0 &&
        *reinterpret_cast<std::uintptr_t *>(self) == gLocalPlayerVtable) {
        gCachedPlayer.store(self, std::memory_order_relaxed);
    }
    if (gOrigTurnDelta) {
        gOrigTurnDelta(self, delta);
    }
}

void update_hud();  // 定义在文件末尾

void *clientInstanceUpdateDetour(void *client, bool a2) {
    void *ret = gOrigClientUpdate ? gOrigClientUpdate(client, a2) : nullptr;
    if (!client) return ret;

    // 优先用 ClientInstance::getLocalPlayer()（虚表槽 31），拿不到再用 applyTurnDelta 缓存的
    {
        using GetLP = void *(*)(void *);
        auto **vt = *reinterpret_cast<void ***>(client);
        if (vt && vt[kClientInstanceGetLocalPlayerSlot]) {
            void *lp = reinterpret_cast<GetLP>(vt[kClientInstanceGetLocalPlayerSlot])(client);
            if (lp && *reinterpret_cast<std::uintptr_t *>(lp) == gLocalPlayerVtable) {
                gCachedPlayer.store(lp, std::memory_order_relaxed);
            } else if (!lp) {
                gCachedPlayer.store(nullptr, std::memory_order_relaxed);  // 退出世界后别留野指针
            }
        }
    }
    void *player = gCachedPlayer.load(std::memory_order_relaxed);

    // 读玩家真实坐标，并顺便在 LevelRenderer 里找「和它一致的三连 float」
    if (player) {
        if (void *svc = readField<void *>(player, 0x228)) {
            const auto pp = readField<RawVec3>(svc, 0);
            gPlayerX.store(pp.x, std::memory_order_relaxed);
            gPlayerY.store(pp.y, std::memory_order_relaxed);
            gPlayerZ.store(pp.z, std::memory_order_relaxed);

            if (gCamPosOffset.load(std::memory_order_relaxed) < 0) {
                void *candidates[2] = {getLevelRendererPlayer(client),
                                       readField<void *>(client, kClientInstanceLevelRenderer)};
                for (int b = 0; b < 2 && gCamPosOffset.load(std::memory_order_relaxed) < 0; ++b) {
                    if (!candidates[b]) continue;
                    for (int off = 0; off < 0x2000; off += 4) {
                        const auto v = readField<RawVec3>(candidates[b],
                                                          static_cast<std::size_t>(off));
                        const bool sameXZ =
                            std::fabs(v.x - pp.x) < 0.5f && std::fabs(v.z - pp.z) < 0.5f;
                        const bool above = v.y > pp.y - 0.5f && v.y < pp.y + 2.5f;
                        if (sameXZ && above) {
                            gCamPosBase.store(b, std::memory_order_relaxed);
                            gCamPosOffset.store(off, std::memory_order_relaxed);
                            break;
                        }
                    }
                }
            }
        }
    }

    if (void *lrp = getLevelRendererPlayer(client)) {
        auto *camPos =
            reinterpret_cast<RawVec3 *>(static_cast<char *>(lrp) + kLevelRendererPlayerCamPos);
        gBaseCamX.store(camPos->x, std::memory_order_relaxed);
        gBaseCamY.store(camPos->y, std::memory_order_relaxed);
        gBaseCamZ.store(camPos->z, std::memory_order_relaxed);

        if (!gOverrideCam.load(std::memory_order_relaxed) &&
            !gCameraObjPosOk.load(std::memory_order_relaxed)) {
            gPlayerPosX.store(camPos->x, std::memory_order_relaxed);
            gPlayerPosY.store(camPos->y, std::memory_order_relaxed);
            gPlayerPosZ.store(camPos->z, std::memory_order_relaxed);
        }

        // 相机对象那条路（updatePlayerFromCameraDetour）能用时，就不再碰 LevelRenderer，
        // 避免对没验证过的 0x614 乱写内存
        if (gOverrideCam.load(std::memory_order_relaxed) &&
            !gCameraObjPosOk.load(std::memory_order_relaxed)) {
            const float tx = gTargetCamX.load(std::memory_order_relaxed);
            const float ty = gTargetCamY.load(std::memory_order_relaxed);
            const float tz = gTargetCamZ.load(std::memory_order_relaxed);

            const int detected = gCamPosOffset.load(std::memory_order_relaxed);
            const int base = gCamPosBase.load(std::memory_order_relaxed);
            void *target_obj = nullptr;
            if (base == 0) {
                target_obj = getLevelRendererPlayer(client);
            } else if (base == 1) {
                target_obj = readField<void *>(client, kClientInstanceLevelRenderer);
            }
            if (detected >= 0 && target_obj) {
                auto *cam = reinterpret_cast<RawVec3 *>(static_cast<char *>(target_obj) + detected);
                cam->x = tx;
                cam->y = ty;
                cam->z = tz;
            } else {
                // 还没探测到就先写老位置（Gemini 给的 0x614）
                camPos->x = tx;
                camPos->y = ty;
                camPos->z = tz;
            }
        }
    }

    if (gLockMove.load(std::memory_order_relaxed) && player) {
        if (auto *input = getMoveInput(player)) {
            input->move = {0.0f, 0.0f};
            input->displacement = {0.0f, 0.0f, 0.0f};
            input->displacementDelta = {0.0f, 0.0f, 0.0f};
            input->inputState.analogMove = {0.0f, 0.0f};
            input->inputState.flags = 0;
            input->flags = static_cast<std::uint16_t>((input->flags & ~0x1Fu) | (1u << 6));
        }
    }

    const auto now = std::chrono::steady_clock::now();
    const float dt = std::clamp(std::chrono::duration<float>(now - gLastFrame).count(),
                                0.001f, 0.1f);
    gLastFrame = now;

    update_hud();

    if (player) {
        on_frame(plat::Player{player}, dt);
    }
    return ret;
}

void updatePlayerFromCameraDetour(void *camera, void *component, void *player) {
    if (!gOrigUpdatePlayer) return;

    const bool active = gOverrideCam.load(std::memory_order_relaxed);
    gCameraObjCalls.fetch_add(1, std::memory_order_relaxed);

    // ---- 相机位置：直接读写 Camera 对象 ----
    // 没开灵魂出窍时：读 camera+0x18，校验它像不像「玩家眼睛位置」，
    // 像就把它当成锚点（玩家位置），并认定这个字段可写。
    // 开着时：把 Freecam 算出来的目标坐标写进去。
    if (camera) {
        auto *camPos = reinterpret_cast<RawVec3 *>(static_cast<char *>(camera) + kCameraPosGuess);
        if (!active) {
            const RawVec3 v = *camPos;
            bool ok = plausibleWorldPos(v);
            const float fx = gPlayerX.load(std::memory_order_relaxed);
            const float fy = gPlayerY.load(std::memory_order_relaxed);
            const float fz = gPlayerZ.load(std::memory_order_relaxed);
            if (ok && !(fx == 0.f && fy == 0.f && fz == 0.f)) {
                // 有玩家脚底坐标时再加一道：XZ 相差 < 6 格（第三人称会退后几格），Y 在脚底上下 8 格内
                ok = std::fabs(v.x - fx) < 6.f && std::fabs(v.z - fz) < 6.f &&
                     std::fabs(v.y - fy) < 8.f;
            }
            gCameraObjPosOk.store(ok, std::memory_order_relaxed);
            if (ok) {
                gPlayerPosX.store(v.x, std::memory_order_relaxed);
                gPlayerPosY.store(v.y, std::memory_order_relaxed);
                gPlayerPosZ.store(v.z, std::memory_order_relaxed);
            }
        } else if (gCameraObjPosOk.load(std::memory_order_relaxed)) {
            camPos->x = gTargetCamX.load(std::memory_order_relaxed);
            camPos->y = gTargetCamY.load(std::memory_order_relaxed);
            camPos->z = gTargetCamZ.load(std::memory_order_relaxed);
        }
    }

    if (camera) {
        float q[4]{};
        std::memcpy(q, static_cast<const char *>(camera) + kCameraOrientationOffset, sizeof(q));
        float yDeg = 0.f, pDeg = 0.f;
        quatToYawPitch(q, yDeg, pDeg);
        gYawDeg.store(yDeg, std::memory_order_relaxed);
        gPitchDeg.store(pDeg, std::memory_order_relaxed);

        if (active) {
            if (!gWasActive || gSavedCamera != camera) {
                gSavedCamera = camera;
                std::memcpy(gSavedQuat, q, sizeof(q));
                gWasActive = true;
            }
            return;
        }
    }

    if (gWasActive) {
        if (camera && gSavedCamera == camera) {
            std::memcpy(static_cast<char *>(camera) + kCameraOrientationOffset, gSavedQuat,
                        sizeof(gSavedQuat));
        }
        gWasActive = false;
        gSavedCamera = nullptr;
    }

    gOrigUpdatePlayer(camera, component, player);
}

int getPerspectiveDetour(void *self) {
    if (gOverrideCam.load(std::memory_order_relaxed)) return 1;
    return gOrigPerspective ? gOrigPerspective(self) : 0;
}

}  // namespace

// ---- 供 platform_impl.cpp 调用 ----
namespace bridge {

void *cached_player() { return gCachedPlayer.load(std::memory_order_relaxed); }

bool camera_ready() { return gAddrClientUpdate != 0 && gAddrUpdatePlayer != 0; }

plat::Vec3 player_pos() {
    return {
        gPlayerPosX.load(std::memory_order_relaxed),
        gPlayerPosY.load(std::memory_order_relaxed),
        gPlayerPosZ.load(std::memory_order_relaxed),
    };
}

plat::Vec3 base_cam_pos() {
    return {
        gBaseCamX.load(std::memory_order_relaxed),
        gBaseCamY.load(std::memory_order_relaxed),
        gBaseCamZ.load(std::memory_order_relaxed),
    };
}

void set_camera_override(plat::Vec3 pos) {
    gTargetCamX.store(pos.x, std::memory_order_relaxed);
    gTargetCamY.store(pos.y, std::memory_order_relaxed);
    gTargetCamZ.store(pos.z, std::memory_order_relaxed);
    gOverrideCam.store(true, std::memory_order_relaxed);
}

void clear_camera_override() { gOverrideCam.store(false, std::memory_order_relaxed); }

bool set_lock_move(bool locked) {
    gLockMove.store(locked, std::memory_order_relaxed);
    return true;
}

plat::Input read_player_input(void *player) {
    plat::Input out{};
    out.yaw = gYawDeg.load(std::memory_order_relaxed);
    out.pitch = gPitchDeg.load(std::memory_order_relaxed);

    auto *input = getMoveInput(player);
    if (!input) return out;

    const std::uint32_t rawFlags = input->rawInputState.flags;
    float strafe = input->rawInputState.analogMove.x;
    float forward = input->rawInputState.analogMove.y;
    if (strafe == 0.0f && forward == 0.0f) {
        strafe = input->move.x;
        forward = input->move.y;
    }
    if (rawFlags & (1u << 13)) forward += 1.0f;
    if (rawFlags & (1u << 14)) forward -= 1.0f;
    if (rawFlags & (1u << 15)) strafe -= 1.0f;
    if (rawFlags & (1u << 16)) strafe += 1.0f;

    float vertical = 0.0f;
    if (rawFlags & (1u << 7)) vertical += 1.0f;
    if (rawFlags & (1u << 0)) vertical -= 1.0f;

    out.forward = forward;
    out.strafe = strafe;
    out.vertical = vertical;
    return out;
}

}  // namespace bridge

bool install_hooks() {
    auto &logger = MyMod::instance().getSelf().getLogger();
    gLastFrame = std::chrono::steady_clock::now();

    // 注意：kSigClientInstanceGetLocalPlayer 会命中 5 个克隆函数，不可用。
    // 现在靠 applyTurnDelta 的 this 指针认人（见 turnDeltaDetour）。

    gAddrClientUpdate = pl::memory::resolveSignature(kSigClientInstanceUpdate, kMinecraftLib);
    if (gAddrClientUpdate != 0) {
        // 模块基址：用 dladdr 取，不再依赖「签名命中地址 - 硬编码 VA」
        Dl_info info{};
        if (dladdr(reinterpret_cast<void *>(gAddrClientUpdate), &info) && info.dli_fbase) {
            gModuleBase = reinterpret_cast<std::uintptr_t>(info.dli_fbase);
        } else {
            // 兜底：ClientInstance::update 在文件里的 VA 是 0x9b7b418（vtable 槽 24）
            gModuleBase = gAddrClientUpdate - 0x9b7b418u;
        }
        // LocalPlayer 的 vtable「地址点」= 0x139f7a10。
        // 旧代码写的 0x139f7a00 是整张表的起点（offset-to-top），
        // 对象里的 vptr 指向的是 +0x10 的地址点，所以比较永远不相等、玩家永远缓存不到。
        gLocalPlayerVtable = gModuleBase + kLocalPlayerVtableAddrPoint;
        pl::memory::hook(reinterpret_cast<pl::memory::FuncPtr>(gAddrClientUpdate),
                         reinterpret_cast<pl::memory::FuncPtr>(&clientInstanceUpdateDetour),
                         reinterpret_cast<pl::memory::FuncPtr *>(&gOrigClientUpdate));
    }

    gAddrUpdatePlayer = pl::memory::resolveSignature(kSigUpdatePlayerFromCamera, kMinecraftLib);
    if (gAddrUpdatePlayer != 0) {
        pl::memory::hook(reinterpret_cast<pl::memory::FuncPtr>(gAddrUpdatePlayer),
                         reinterpret_cast<pl::memory::FuncPtr>(&updatePlayerFromCameraDetour),
                         reinterpret_cast<pl::memory::FuncPtr *>(&gOrigUpdatePlayer));
    }

    gAddrTurnDelta = pl::memory::resolveSignature(kSigLocalPlayerApplyTurnDelta, kMinecraftLib);
    if (gAddrTurnDelta != 0) {
        pl::memory::hook(reinterpret_cast<pl::memory::FuncPtr>(gAddrTurnDelta),
                         reinterpret_cast<pl::memory::FuncPtr>(&turnDeltaDetour),
                         reinterpret_cast<pl::memory::FuncPtr *>(&gOrigTurnDelta));
    }

    gAddrPerspective = pl::memory::resolveSignature(kSigGetPerspective, kMinecraftLib);
    if (gAddrPerspective != 0) {
        pl::memory::hook(reinterpret_cast<pl::memory::FuncPtr>(gAddrPerspective),
                         reinterpret_cast<pl::memory::FuncPtr>(&getPerspectiveDetour),
                         reinterpret_cast<pl::memory::FuncPtr *>(&gOrigPerspective));
    }

    // 静态诊断：不依赖任何 hook，装完就该看到这行字
    {
        char boot[160];
        std::snprintf(boot, sizeof(boot), "ElytraSwap booted  c:%d u:%d t:%d p:%d",
                      gAddrClientUpdate ? 1 : 0,
                      gAddrUpdatePlayer ? 1 : 0,
                      gAddrTurnDelta ? 1 : 0,
                      gAddrPerspective ? 1 : 0);
        pl::modmenu::DrawCommand cmd{};
        cmd.type = pl::modmenu::DrawCommandType::Text;
        cmd.x = 24.f;
        cmd.y = 100.f;
        cmd.color = 0xFF00FF00u;
        cmd.size = 16.f;
        cmd.text = boot;
        std::span<const pl::modmenu::DrawCommand> one(&cmd, 1);
        pl::modmenu::submitDrawCommands("freecam", one);
    }

    logger.info("[Hooks] client={:#x} cam={:#x} persp={:#x} turn={:#x}",
                (unsigned long long)gAddrClientUpdate,
                (unsigned long long)gAddrUpdatePlayer,
                (unsigned long long)gAddrPerspective,
                (unsigned long long)gAddrTurnDelta);
    return gAddrClientUpdate != 0 && gAddrUpdatePlayer != 0;
}

void remove_hooks() {
    gOverrideCam.store(false, std::memory_order_relaxed);
    gLockMove.store(false, std::memory_order_relaxed);

    if (gAddrClientUpdate) {
        pl::memory::unhook(reinterpret_cast<pl::memory::FuncPtr>(gAddrClientUpdate),
                           reinterpret_cast<pl::memory::FuncPtr>(&clientInstanceUpdateDetour));
        gAddrClientUpdate = 0;
    }
    if (gAddrUpdatePlayer) {
        pl::memory::unhook(reinterpret_cast<pl::memory::FuncPtr>(gAddrUpdatePlayer),
                           reinterpret_cast<pl::memory::FuncPtr>(&updatePlayerFromCameraDetour));
        gAddrUpdatePlayer = 0;
    }
    if (gAddrPerspective) {
        pl::memory::unhook(reinterpret_cast<pl::memory::FuncPtr>(gAddrPerspective),
                           reinterpret_cast<pl::memory::FuncPtr>(&getPerspectiveDetour));
        gAddrPerspective = 0;
    }
    if (gAddrTurnDelta) {
        pl::memory::unhook(reinterpret_cast<pl::memory::FuncPtr>(gAddrTurnDelta),
                           reinterpret_cast<pl::memory::FuncPtr>(&turnDeltaDetour));
        gAddrTurnDelta = 0;
    }
}

namespace {

// 屏幕诊断：每 20 帧刷一次，直接画在 HUD 上。
// 看不到这行字 = 每帧 hook 没挂上（签名没命中）。
void update_hud() {
    static int tick = 0;
    static char last1[160] = {0}, last2[160] = {0}, last3[160] = {0};
    if (++tick % 60) return;

    char line1[160];
    char line2[160];
    char line3[160];
    char line4[160];
    char line5[64];

    // u = UpdatePlayerFromCamera hook 有没有挂上（Freecam 能不能开就看它）
    // l = 缓存的 LocalPlayer 指针是不是空
    // fc = 相机覆盖开关
    std::snprintf(line1, sizeof(line1), "ES u:%d t:%d l:%d fc:%d",
                  gAddrUpdatePlayer ? 1 : 0,
                  gAddrTurnDelta ? 1 : 0,
                  gCachedPlayer.load(std::memory_order_relaxed) ? 1 : 0,
                  gOverrideCam.load(std::memory_order_relaxed) ? 1 : 0);

    // 游戏自己算出来的相机坐标（每帧开头读到的）
    std::snprintf(line2, sizeof(line2), "cam %.2f %.2f %.2f",
                  gBaseCamX.load(std::memory_order_relaxed),
                  gBaseCamY.load(std::memory_order_relaxed),
                  gBaseCamZ.load(std::memory_order_relaxed));

    // 我们想写进去的坐标
    std::snprintf(line3, sizeof(line3), "tgt %.2f %.2f %.2f",
                  gTargetCamX.load(std::memory_order_relaxed),
                  gTargetCamY.load(std::memory_order_relaxed),
                  gTargetCamZ.load(std::memory_order_relaxed));

    std::snprintf(line4, sizeof(line4), "p  %.2f %.2f %.2f",
                  gPlayerX.load(std::memory_order_relaxed),
                  gPlayerY.load(std::memory_order_relaxed),
                  gPlayerZ.load(std::memory_order_relaxed));
    const int co = gCamPosOffset.load(std::memory_order_relaxed);
    const int cb = gCamPosBase.load(std::memory_order_relaxed);
    if (gCameraObjPosOk.load(std::memory_order_relaxed)) {
        std::snprintf(line5, sizeof(line5), "camoff: Camera+0x%x ok (calls %d)", kCameraPosGuess,
                      gCameraObjCalls.load(std::memory_order_relaxed));
    } else if (co < 0) {
        std::snprintf(line5, sizeof(line5), "camoff: not found (calls %d)",
                      gCameraObjCalls.load(std::memory_order_relaxed));
    } else {
        std::snprintf(line5, sizeof(line5), "camoff: %s+0x%x",
                      cb == 0 ? "LRP" : "LR", co);
    }

    pl::modmenu::DrawCommand cmds[5]{};
    const char *texts[5] = {line1, line2, line3, line4, line5};
    for (int i = 0; i < 5; ++i) {
        cmds[i].type = pl::modmenu::DrawCommandType::Text;
        cmds[i].x = 24.f;
        cmds[i].y = 140.f + 20.f * static_cast<float>(i);
        cmds[i].color = (i == 0) ? 0xFFFFFF00u : 0xFF00FFFFu;
        cmds[i].size = 14.f;
        cmds[i].text = texts[i];
    }

    std::span<const pl::modmenu::DrawCommand> all(cmds, 5);
    pl::modmenu::submitDrawCommands("freecam", all);
}

}  // namespace

void on_frame(const plat::Player &pl, float dt) {
    const auto &cfg = MyMod::instance().config();
    elytra::tick(pl, dt, cfg);
    freecam::tick(pl, dt, cfg);
    update_hud();
}

}  // namespace elytraswap::game
