# 灵魂出窍（自由视角）—— Minecraft 基岩版 Android 原生模组

灵魂离开身体自由飞行，身体留在原地不动。走 **LeviLauncher + preloader-android SDK**。
目标版本：`libminecraftpe.so` 1.26.20（arm64-v8a，MD5 `91f59829cceb47e82020ac5e471591b2`）。

## 怎么用

1. Actions 里下载 `SoulFreecam-levipack`，导入 LeviLauncher
2. 进世界，在聊天框输入 **`/fc`** 开关灵魂出窍
3. 出窍后像旁观者模式一样操作：**摇杆**移动、**跳**上升、**潜行**下降、滑屏转视角；身体留在原地
4. 菜单里可以调飞行速度、最远距离（默认 64 格，超出会被拴回）、是否显示诊断文字

## 原理（只有一个 hook）

游戏每帧调用 `UpdatePlayerFromCamera(camera, ?, player)` 把相机朝向同步给玩家。
出窍时这个函数被拦下：

- 不调用原函数 → 身体不跟着视角转
- 把灵魂坐标写进 `CameraComponent+0x38` → 画面离开身体
- 飞行方向 = 相机朝向四元数 `Camera+0x28` 旋转 (0,0,-1)

| 东西 | 状态 |
|---|---|
| `UpdatePlayerFromCamera`（VA `0x8a42900`） | ✅ 用逆向接口定位：RTTI 系统适配器 vtable 槽 6 → tick 里的调用；再和全库签名互相核对 |
| `Camera+0x28` 朝向四元数 | ✅ 已从反汇编确认 |
| `CameraComponent+0x38` 位置 | ✅ 游戏自己的 CameraFlyMoveSystem 就是这样写的（`0x11e73fec`） |
| 移动输入 | ✅ 和游戏自带飞行相机同一个取法：CameraAPI vtable 槽 8 → `getMoveInput(ClientInstance&)`；ClientInstance 来自 vtable 槽 24（update） |
| 写回时机 | ✅ 9 个会写 CameraComponent 的相机系统 tick 之后都再写一次（RTTI vtable 槽 6） |
| `/fc` 指令 | ✅ hook `LoopbackPacketSender` vtable 槽 3（send），拦下 id 0x4d 的 CommandRequestPacket |

详细分析见 `docs/静态分析补充.md`。

## 屏幕左上角的诊断文字

```
SOUL off  via:rtti+sig  fc:1  w:9/9  ci:1 mi:1  check:30/30  in:0.0 0.0 0.0  calls:1234
cam 0.0 0.0 0.0  dist 0.0
```

- `via` = 函数是怎么找到的：`rtti+sig` 最好；`conflict` 说明两条路结果不一致，功能已自动关闭
- `calls` 一直涨 = hook 接上了
- `fc:1` = /fc 指令接上了；`w:9/9` = 相机系统都 hook 上了；`ci:1 mi:1` = 拿到了移动输入
- `in:` 出窍时推摇杆应该会变（左右、前后、上下）
- `check` 到 30/30 才能出窍（第二行显示的是当前相机坐标，应该和游戏「显示坐标」差不多）
- 出窍后画面不动 = 游戏在这个函数之后又重算了相机位置，需要换 hook 点

## 已知限制

- 只能看，不能在灵魂位置挖方块或打怪
- 身体会被打、会掉落，被打不会自动回魂
- 多人服慎用

## 开发

```bash
cmake -B build && cmake --build build && ctest --test-dir build   # 电脑上跑逻辑测试
```

手机出包：推到 GitHub，Actions → build。旧的鞘翅/灵魂出窍代码在 `main` 的历史里。
