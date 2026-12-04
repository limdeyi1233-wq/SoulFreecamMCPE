// MyMod.h —— 模组本体。
//
// 生命周期由 preloader 调用：load → enable → disable → unload。
// 注册在 src/main.cpp 末尾的 PL_REGISTER_MOD(MyMod, ...)。
//
// 注意：不要继承 pl::mod::NativeMod。宏只要求一个能 load() 的类。
#pragma once

#include <optional>

#include <pl/Config.hpp>
#include <pl/Mod.hpp>

#include "mod/Config.h"

namespace elytraswap {

class MyMod {
public:
    static MyMod &instance();

    MyMod();

    [[nodiscard]] pl::mod::NativeMod &getSelf() const { return mSelf; }

    // 四个生命周期。只有 load() 是必须的，其余缺省会被当成成功。
    bool load(pl::mod::ModContext &context);
    bool enable(pl::mod::ModContext &context);
    bool disable(pl::mod::ModContext &context);
    bool unload();

    // 给 feature 层用：拿当前配置
    [[nodiscard]] const ModConfig &config() const;

private:
    // 在 enable() 里注册菜单模块和悬浮按钮；disable() 里注销
    bool register_menu(pl::mod::ModContext &context);
    void unregister_menu();

    pl::mod::NativeMod &mSelf;

    // 用 optional 而不是直接成员：ConfigFile 的默认构造会去问
    // NativeMod::current()，那时可能还没准备好。在 load() 里显式建更安全。
    std::optional<pl::config::ConfigFile<ModConfig>> mConfig;

    bool mMenusRegistered = false;
};

}  // namespace elytraswap
