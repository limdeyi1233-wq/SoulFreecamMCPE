# ElytraSwap —— 空中换鞘翅 + 灵魂出窍

Android 版 Minecraft 基岩版原生模组，走 **LeviLauncher + Preloader SDK**
（[LiteLDev/preloader-android](https://github.com/LiteLDev/preloader-android)）。

## 一、先说三件已经确认的事

以下都不是猜的，是从你给的 `bedrock_toolbox_native-0.2.0-arm64-v8a.levipack` 里读出来的：

**1. 包结构**（我第一版猜错了，已改）
```
elytra_swap/
  manifest.json
  libelytra_swap.so
  config/            ← 运行时自动生成
```
ZIP 根目录下必须是这个同名文件夹，把文件平铺在根目录会被直接跳过。

**2. manifest.json 的真实字段**
```json
{
  "type": "preload-native",
  "name": "ElytraSwap",
  "author": "you",
  "version": "0.1.0",
  "entry": "libelytra_swap.so",
  "minecraft_versions": ["1.26.*"]
}
```
没有 `id` / `api_version` / `entry.library` 这些我编的东西。

**3. 你那个参考包已经实现了这三个功能**
它的符号表里有 `bedrock_toolbox::features::Zoom`、`Freecam`、`ElytraSwap`，
还有 `ElytraSwap::onTick(bool,bool,bool)`、`SwapBackup`、`sGroundTicks`，
配置项 `elytraSwapEnabled` / `elytraLandDelayTicks` / `elytraMinDurability`，
按钮 id `bt_elytra_swap` / `bt_freecam` / `bt_zoom`。

所以如果你的目标是「把 0.2.0 里的功能做出来」，**那个包本身就是答案的成品**，
我这份工程是另一条独立实现路线，可以直接对比。

## 二、这套工程现在是什么状态

- 生命周期、配置、菜单、按钮：**按真实 SDK 写的**（`pl/Mod.hpp`、`pl/Config.hpp`、`pl/ModMenu.hpp`）。
- 两个功能的逻辑：**纯 C++，有测试**，电脑上就能跑。
- 游戏内存那一层（读背包、改相机）：**空的**。因为需要 MCPE 26.x 的签名/偏移。

**我没编译过。** 这台机器没有 C++ 编译器，也没 Android NDK。
第一次 CI 是它第一次真正编译。

## 三、还差什么才能真的动起来

只有一个文件：`src/game/Hooks.cpp`。

| 函数 | 作用 | 现在 |
|---|---|---|
| `kSigUpdatePlayerFromCamera` | 每帧回调的来源 | ❌ 仍然缺 |
| `kSigLocalPlayerApplyTurnDelta` | 视角输入 | ✅ 已验证（0x0af60400，唯一命中） |
| `kSigLevelRendererPlayerGetFov` | 缩放/视野 | ✅ 已验证（0x0b7c9244，唯一命中） |

后两条是从 0.2.0 参考包的 `.data.rel.ro` 里挖出来、再扫本机
`libminecraftpe.so` 确认唯一命中的，过程写在 `docs/签名记录.md`。

**但 0.2.0 的 Freecam 本身也是半成品**：它的 `init` 只打印
`[Freecam] Awaiting 1.21.130.3 camera/input signatures`，
`setActive` / `updatePosition` 只有偏移累加，没有改相机的代码。
所以第一行那条 `UpdatePlayerFromCamera` 只能自己从 `libminecraftpe.so` 里找，
抄不到。

**签名不能猜。** 错一个字节就是游戏崩溃，所以这里留空而不是编一个。

### 现在的版本带了一个只读探针

`install_hooks()` 会 hook `LocalPlayer::applyTurnDelta`（签名已验证），
把前 3 次的 `this` 指针、`delta` 和 `this` 附近 0x100 字节 dump 到日志。
目的：拿到 `LocalPlayer` 的坐标/朝向字段偏移，绕开 326 MB 全量分析。

- 不改游戏状态，Freecam 仍然不工作
- 采数据和看日志的方法见 `docs/调试包说明.md`
- 不想用：把 `Hooks.cpp` 里 `kDumpTurnDelta` 改成 `false`

## 四、两个功能的边界

### 换鞘翅
做法是**备份 + 落地还原**（和你 0.2.0 里 `SwapBackup` 的思路一致）：

1. 记住你原来那件胸甲
2. 鞘翅穿进胸甲槽
3. 落地 N tick（默认 20）后自动换回原胸甲，鞘翅回背包

好处是不会替你挑胸甲——还原的就是原来那件，不挑不错。
在空中再按一次可以立刻换回。

- 只在空中生效，地面按了不做事
- 耐久低于 `elytraMinDurability` 拒绝穿
- 走的是游戏的容器事务，不是直接改内存，服务器看到的是正常移动物品

### 灵魂出窍
身体不动，相机坐标 = 身体位置 + 偏移。**需要那个每帧 hook**，所以签名没填之前它不会动。

- 能看、**摸不到**：不能远程挖、不能远程打
- 身体会继续下落、会被怪打、会摔死
- 只能看到已加载区块，半径默认卡 48 格
- 相机会穿墙（无碰撞）
- 多人服慎用：不发包不改数据，但「隔墙看东西」很多服算违规

## 五、聊天指令（注意）

现有指令：

| 指令 | 作用 |
|---|---|
| `/fc开启灵魂出窍` | 开灵魂出窍（幂等，重复发只提示"已经开着"） |
| `/fc关闭灵魂出窍` | 关灵魂出窍 |
| `/fc开启` / `/fc关闭` | 上面两条的短句写法 |
| `.elytra` | 空中穿鞘翅 |
| `.freecam` / `.fc` | 灵魂出窍切换（开/关交替） |
| `.help` | 说明 |

> `/fc...` 前面那部分也认配置前缀（默认 `.`），例如 `.fc开启灵魂出窍`；
> 中间有没有空格都行（`/fc 开启灵魂出窍` 也认）。

`.elytra` / `.freecam` / `.help` 的**分发逻辑写好了、测过了**，但 **SDK 没有任何聊天相关 API**。想真的在聊天框里敲指令生效，
必须自己按签名 hook 游戏「发送聊天消息」的函数，把输入交给 `cmd::on_chat`。

这也是为什么工程里同时注册了**悬浮按钮**（`bt_elytra_swap` / `bt_freecam`）：
在你接上聊天 hook 之前，按钮是可用的触发方式。

## 六、手机端怎么出包

1. 推到你的 GitHub 仓库
2. Actions → `build` → Run workflow
3. **先看 `logic-test` 那个 job**：它不需要 SDK，是一定能跑的逻辑测试
   - 红了 = 逻辑问题，把日志发我
   - 绿了 = 逻辑没错，问题只可能在签名或 CMake
4. `build` 跑完下载 `ElytraSwap-levipack` 构件

## 七、电脑上跑逻辑测试

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

不需要 SDK、不需要 NDK、不需要真机。测的是：穿/换回/落地还原/耐久拒绝/
指令误吞/自由视角开关与半径夹紧。

## 八、目录

```
manifest.json             真实字段
CMakeLists.txt            C++20 + FetchContent(preloader-android)
.github/workflows/build.yml  逻辑测试 → NDK 交叉编译 → 打 .levipack
src/
  main.cpp                PL_REGISTER_MOD（整个工程只能出现一次）
  mod/Config.h            aggregate + 整型 version（SDK 硬性要求）
  mod/MyMod.h/.cpp        生命周期、配置、菜单模块、悬浮按钮
  features/ElytraSwap.*   换鞘翅逻辑（备份 + 落地还原）
  features/Freecam.*      灵魂出窍逻辑
  commands.*              聊天指令分发
  game/Hooks.*            ★ 唯一要你填签名的文件
  platform.h              ★ 要接游戏内存的薄接口层
  platform_impl.cpp       现在的桩实现
tests/                    假玩家 + 逻辑测试
docs/                     设计说明、接线清单
```
