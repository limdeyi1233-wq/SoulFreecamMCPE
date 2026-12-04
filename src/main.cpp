// main.cpp —— 唯一需要注册模组的地方。
//
// 整个 .so 里只能出现一次 PL_REGISTER_MOD。
// 导出的符号是固定的 PLGetModRegistration，preloader 就是靠它找到你。
#include <pl/Mod.hpp>

#include "mod/MyMod.h"

PL_REGISTER_MOD(elytraswap::MyMod, elytraswap::MyMod::instance())
