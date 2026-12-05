# 灵魂出窍（SoulFreecam）—— 给 Claude 的项目说明

Minecraft 基岩版 Android 原生模组，通过 **LeviLauncher + preloader-android SDK** 加载。
目标：`libminecraftpe.so` **1.26.20**（arm64-v8a，MD5 `91f59829cceb47e82020ac5e471591b2`）。
用户在平板上实测，不在电脑上跑游戏。

## 硬性要求（用户定的，不要偏离）

- **只用原生 hook**；用到的每个地址/偏移/vtable 槽都必须是**逆向确认过**的。不能猜，不能照搬别的版本的符号。新地址要在 `docs/` 里写明依据。
- 用聊天指令 **`/fc`** 开关出窍。
- 操控像**旁观者模式**：摇杆移动、跳上升、潜行下降、滑屏转视角。**不要加任何屏幕按钮。**
- 只依赖一个核心 hook（`UpdatePlayerFromCamera`），能不加 hook 就不加。

## 当前状态（2026-12-05）

- **v0.4.0 已在平板测通**，能出窍飞行。
- v0.5.0 真机：身体仍会往前走（清输入太晚）。
- v0.6.0 真机：身体仍会走。
- v0.6.0 真机截图：iu 工作，游戏「位置」显示身体没动；body drift 诊断是错的（第 11 节）。
- **v0.6.2 真机通过**：出窍前、飞行中、回来后游戏「位置」都是 -39,91,180，身体不动；飞回身体正常。
- **v0.7.0 真机通过**：出窍 look:1、回来 look:2，视角和出窍前完全一致；身体位置不变（第 12 节）。
- v0.8.0 真机：版本保护 ok、隐藏手 ok；禁止交互 guard:0/22（SDK writeBytes 要 RWX，被安卓拒绝）；地下看洞穴没触发。
- v0.8.1（待真机测试）：vtable 改为 mprotect R+W 自己写；出窍期间一律关掉遮挡剔除（第 13.9 节）。
- v0.8.0 内容：版本保护（build-id）、出窍时禁止交互、地下看洞穴、飞行时隐藏手/界面、第一人称看见身体、被打/死亡/换维度自动回魂、疾跑 ×2、`/fc speed N`（第 13 节）。思路参考 Lamium（Windows，GPL-3），只借鉴用了哪些游戏接口，代码和地址都是自己的。
- 代码在分支 `rewrite/soul-freecam`（PR #2，未合并）。旧 PR #1（`fix/freecam-camera-hook`）作废，可关闭。
- `main` 上是旧版（鞘翅/早期灵魂出窍），只作历史参考。

## 目录

| 路径 | 内容 |
|---|---|
| `src/SoulMod.cpp` | hook 安装、/fc、相机写回、HUD 诊断文字 |
| `src/SoulLogic.h` | 纯逻辑（飞行、距离拴绳等），平台无关，可在电脑上测 |
| `tests/test_soul.cpp` | 逻辑测试 |
| `docs/静态分析补充.md` | **关键地址和推导过程**（先看这个） |
| `docs/接口逆向.md` | RTTI → typeinfo → vtable 表 |
| `docs/签名记录.md` | 签名及复现方法 |
| `ghidra_scripts/` | Ghidra 脚本（DecompAt/DecompFunc/ScanRegion…）和 PowerShell 查找脚本（find_rtti/find_vtable/find_sig） |

## 关键地址（文件 VA；Ghidra 里要 +0x100000）

| 东西 | 地址 / 偏移 |
|---|---|
| `UpdatePlayerFromCamera` | `0x8a42900`（RTTI 系统适配器 vtable 槽 6 → `0x8a7adb0` 里的 BL，再与全库签名互相核对） |
| Camera 朝向四元数 | `Camera+0x28`（x,y,z,w） |
| 相机位置写入 | `CameraComponent+0x38`（同游戏 CameraFlyMoveSystem `0x11e73fec`） |
| 移动输入 | CameraAPI vtable 槽 8 → `getMoveInput(ClientInstance&)` |
| ClientInstance | vtable 槽 24（update）`0x9b7b418`；槽 31 getLocalPlayer `0x9b7f7b0` |
| 截输入 | `ClientInputUpdateSystemInternal` vtable 槽 6 `0x9c50cd4`（唯一写 MoveInput+0x24 的系统）；派生跳/潜行位 `+0x60` 位 2/3 |
| 朝向源头 | CameraDirectLookComponent（0x14 字节，哈希 `0xCEB578F1`）`+0` 偏航 `+4` 俯仰 `+8` 增量；CameraDirectLookSystem `0x11e6f090` |
| 写回时机 | 9 个写 CameraComponent 的相机系统 tick（各自 vtable 槽 6）之后再写一次 |
| `/fc` | `LoopbackPacketSender` vtable `0x13b3b790` 槽 3 `send` `0xcc89f38`，拦 id `0x4d` CommandRequestPacket |
| 版本保护 | build-id NOTE `0x14320098`；基址由 3 个 RTTI 接口反推且必须一致 |
| 禁止交互 | GameMode vtable `0x13d23360` / SurvivalMode `0x13d23490` 槽 2,3,4,6,7,8,12–16（改 vtable 槽）；`GameMode+8` = 玩家 |
| 剔除器 | LevelRendererPlayer vtable `0x13a56340` 槽 27 `0xb7b8ae4`；3 Manhattan → 5 NoneAsync；`+0x94a` 相机在方块里 |
| 隐藏手/界面 | OptionRegistry 槽 97 `0xb0922bc`（0x1a6）/ 槽 96 `0xb092264`（0x1a5） |
| 看见身体 | CameraPlayerVisibilitySystem tick `0x11e5be28`；标记哈希 `0x838d12e1`，放入 `0x88dae90` |
| 被打/死亡 | LocalPlayer vtable `0x139f7a10` 槽 69 `0xaf68020`，事件 2/0x51/3；维度哈希 `0xaf993816` |
| 疾跑 | MoveInput 原始位 8 = 按着疾跑，派生位 1 = 正在疾跑 |

注意：对象里的 vptr 指向**地址点 = vtable 表头 + 0x10**，比较 vptr 时别用表头。

## 构建与测试

```bash
cmake -B build && cmake --build build && ctest --test-dir build   # 电脑上跑逻辑测试
```

手机包：推到 GitHub → Actions `build` → 下载 `SoulFreecam-levipack` 导入 LeviLauncher。
包内结构必须是 `soul_freecam/manifest.json` + `soul_freecam/libsoul_freecam.so`。
改版本号时同时改 `manifest.json` 和 `.github/workflows/build.yml` 里的文件名。

## 本机环境

- Windows，`git` / `gh` 不在 PATH；git 用 GitHub Desktop 自带的：
  `%LOCALAPPDATA%\GitHubDesktop\app-*\resources\app\git\cmd\git.exe`
- 用户用中文交流。
