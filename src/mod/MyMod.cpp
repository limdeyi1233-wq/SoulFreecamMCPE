#include "mod/MyMod.h"

#include <filesystem>
#include <string_view>

#include <pl/Logger.hpp>
#include <pl/ModMenu.hpp>

#include "features/ElytraSwap.h"
#include "features/Freecam.h"
#include "game/ChatListener.h"
#include "game/Hooks.h"
#include "commands.h"
#include "platform.h"

namespace elytraswap {

namespace {

constexpr const char *kModId = "elytra_swap";
constexpr const char *kModuleElytra = "elytra_swap";
constexpr const char *kModuleFreecam = "freecam";
constexpr const char *kModuleCmd = "cmd_console";
constexpr const char *kButtonElytra = "bt_elytra_swap";
constexpr const char *kButtonFreecam = "bt_freecam";

ModConfig gFallback{};

}  // namespace

MyMod &MyMod::instance() {
    static MyMod mod;
    return mod;
}

MyMod::MyMod() : mSelf(*pl::mod::NativeMod::current()) {}

const ModConfig &MyMod::config() const {
    return mConfig ? mConfig->value() : gFallback;
}

bool MyMod::load(pl::mod::ModContext &context) {
    try {
        auto &self = getSelf();
        std::error_code ec;
        std::filesystem::create_directories(self.getConfigDir(), ec);

        // 显式传路径，不依赖 ConfigFile 的默认路径推导
        mConfig.emplace(ModConfig{}, context.configDir() / "config.json",
                        context.configDir() / "config.schema.json");
        mConfig->load();
        mConfig->writeSchema();

        self.getLogger().info("loaded, config at {}",
                              mConfig->configPath().string());
        return true;
    } catch (const std::exception &e) {
        getSelf().getLogger().error("load failed: {}", e.what());
        return false;
    }
}

bool MyMod::enable(pl::mod::ModContext &context) {
    try {
        getSelf().getLogger().info("enabling {} v{}", kModId,
                                   getSelf().getVersion());
        register_menu(context);

        // 没有 hook 就没有每帧回调，两个功能都不会动。
        // 这里如实报告，不假装装好了。
        game::install_chat_listener();

        if (!game::install_hooks()) {
            getSelf().getLogger().warn(
                "no game hook installed - features are loaded but inert "
                "(fill signatures in src/game/Hooks.cpp)");
        }
        return true;
    } catch (const std::exception &e) {
        getSelf().getLogger().error("enable failed: {}", e.what());
        return false;
    }
}

bool MyMod::disable(pl::mod::ModContext &context) {
    try {
        freecam::stop(plat::local_player());
        freecam::reset();
        elytra::on_exit_world();
        game::remove_hooks();
        unregister_menu();
        (void)context;
        return true;
    } catch (...) {
        return false;
    }
}

bool MyMod::unload() {
    mConfig.reset();
    return true;
}

bool MyMod::register_menu(pl::mod::ModContext &context) {
    // 模块 1：换鞘翅
    const bool elytraModule =
        pl::modmenu::ModuleBuilder(kModuleElytra, "ElytraSwap")
            .description("空中把背包里的鞘翅穿上，落地自动换回原胸甲")
            .modId(context.id())
            .defaultEnabled(true)
            .onToggle([](std::string_view, bool enabled) {
                // 开关状态由 Mod Menu 自己持久化，这里只记录
                (void)enabled;
            })
            .config("elytraLandDelayTicks", "落地换回延迟(tick)",
                    pl::modmenu::ConfigType::SliderInt, "20", "0", "100")
            .config("elytraMinDurability", "最低耐久",
                    pl::modmenu::ConfigType::SliderInt, "1", "0", "400")
            .registerModule();

    // 模块 2：灵魂出窍
    const bool freecamModule =
        pl::modmenu::ModuleBuilder(kModuleFreecam, "Freecam")
            .description("身体原地不动，镜头飞出去")
            .modId(context.id())
            .defaultEnabled(true)
            .config("freecamSpeed", "移动速度", pl::modmenu::ConfigType::SliderFloat,
                    "10.0", "1.0", "40.0")
            .config("freecamMaxRadius", "最远距离", pl::modmenu::ConfigType::SliderFloat,
                    "48.0", "8.0", "128.0")
            .registerModule();

    // 模块 3：指令输入（SDK 没有聊天 API，这里给一个等效入口）
    const bool cmdModule =
        pl::modmenu::ModuleBuilder(kModuleCmd, "指令输入")
            .description("等效聊天栏：输入 /fc开启灵魂出窍 这类指令")
            .modId(context.id())
            .defaultEnabled(true)
            .config("input", "指令", pl::modmenu::ConfigType::Text, "")
            .onConfigChanged([](std::string_view, std::string_view key,
                                std::string_view value) {
                if (key != "input" || value.empty()) return;
                cmd::on_chat(plat::local_player(), value,
                             MyMod::instance().config());
            })
            .registerModule();

    // 悬浮按钮：一次点击触发，不占物品栏
    const bool elytraButton =
        pl::modmenu::ButtonBuilder(kButtonElytra, "ELYTRA")
            .moduleId(kModuleElytra)
            .modId(context.id())
            .label("ELYTRA")
            .behavior(pl::modmenu::ButtonBehavior::Click)
            .onEvent([](std::string_view, pl::modmenu::ButtonEvent event, float) {
                if (event == pl::modmenu::ButtonEvent::Click) {
                    elytra::toggle(plat::local_player(), MyMod::instance().config());
                }
            })
            .registerButton();

    const bool freecamButton =
        pl::modmenu::ButtonBuilder(kButtonFreecam, "FREECAM")
            .moduleId(kModuleFreecam)
            .modId(context.id())
            .label("CAMA")
            .behavior(pl::modmenu::ButtonBehavior::Click)
            .onEvent([](std::string_view, pl::modmenu::ButtonEvent event, float) {
                if (event == pl::modmenu::ButtonEvent::Click) {
                    freecam::toggle(plat::local_player(), MyMod::instance().config());
                }
            })
            .registerButton();

    mMenusRegistered = true;
    getSelf().getLogger().info("menu: elytraModule={} freecamModule={} "
                               "cmdModule={} elytraBtn={} freecamBtn={}",
                               elytraModule, freecamModule, cmdModule,
                               elytraButton, freecamButton);
    return elytraModule || freecamModule || cmdModule;
}

void MyMod::unregister_menu() {
    if (!mMenusRegistered) return;
    pl::modmenu::unregisterButton(kButtonFreecam);
    pl::modmenu::unregisterButton(kButtonElytra);
    pl::modmenu::unregisterModule(kModuleFreecam);
    pl::modmenu::unregisterModule(kModuleElytra);
    pl::modmenu::unregisterModule(kModuleCmd);
    mMenusRegistered = false;
}

}  // namespace elytraswap
