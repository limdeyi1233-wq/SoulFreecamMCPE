# 灵魂出窍（SoulFreecam）

Minecraft 基岩版 Android 原生模组：灵魂离开身体自由飞行，身体留在原地不动，回来时回到原来的位置和朝向。
通过 **LeviLauncher** 加载。

> 只适用于 **1.26.20**（arm64）。其他版本没有测试过，可能用不了，甚至可能导致游戏出错，请不要在其他版本上装。

## 下载

**[最新版下载（Releases）](https://github.com/limdeyi1233-wq/deepseek/releases/latest)** —— 不用登录 GitHub。

## 怎么用

1. 下载 `SoulFreecam-x.y.z-arm64-v8a.levipack`，在 LeviLauncher 里导入（有旧版先删掉）
2. 进世界，在聊天栏输入 **`/fc`** —— 灵魂出窍
3. 像旁观者模式一样操作：
   - **摇杆**：前后左右飞
   - **跳跃**：上升　**潜行**：下降
   - **滑屏**：转视角
4. 再输一次 **`/fc`** —— 灵魂飞回身体，视角恢复成出窍前的朝向

出窍时身体完全不动（不会走、不会跳、不会转身）。

## 设置（模组菜单）

| 选项 | 默认 |
|---|---|
| 飞行速度（格/秒） | 8 |
| 最远距离（格，超出会被拉回） | 64 |
| 回到身体时恢复出窍前的朝向 | 开 |
| 回到身体时飞回去（关掉 = 瞬间回去） | 开 |
| 显示诊断文字 | 开 |

## 已知限制

- 只能看，不能在灵魂的位置挖方块、放方块或打怪
- 出窍时身体仍会被打、会掉落，被打不会自动回魂
- 多人服务器慎用

## 屏幕左上角的诊断文字

不想看可以在菜单里关掉。第一行最有用：

```
SoulFreecam v0.7.0  OUT  iu:1/510  dist:64.0  look:1
```

- `off` / `OUT` / `RETURN`：在身体里 / 已出窍 / 正在飞回
- `iu:1/数字`：截输入已生效（出窍时数字一直涨，身体就不会动）
- `dist`：离身体多远
- `look`：`1` 已记下出窍前的朝向，`2` 回来时已恢复，`0` 没找到（不会恢复朝向）

遇到问题请截图（带上左上角的文字）提 Issue。

## 原理

只用原生 hook，所有地址都是对 1.26.20 的 `libminecraftpe.so`（MD5 `91f59829cceb47e82020ac5e471591b2`）逆向确认的：

| 做什么 | 怎么做 |
|---|---|
| 出窍时身体不跟着视角转 | 拦下 `UpdatePlayerFromCamera`（RTTI 系统适配器 vtable 槽 6 定位，并与签名核对） |
| 画面离开身体 | 把灵魂坐标写进 `CameraComponent+0x38`，并在 9 个相机系统之后再写一次 |
| 身体不动 | `ClientInputUpdateSystemInternal` 写完移动输入后立刻取走并清零（含会发给服务器端的原始摇杆） |
| 恢复朝向 | 出窍时记下 `CameraDirectLookComponent` 的偏航/俯仰，回来时写回 |
| `/fc` 指令 | hook `LoopbackPacketSender::send`，拦下 CommandRequestPacket，不发给服务器 |

推导过程见 [`docs/静态分析补充.md`](docs/静态分析补充.md)。

## 开发

```bash
cmake -B build && cmake --build build && ctest --test-dir build   # 电脑上跑逻辑测试
```

手机包：推到 GitHub 后 Actions → `build` 自动出包；手动运行 `build` 并勾选 **release** 会发布到 Releases（版本号取自 `manifest.json`）。
