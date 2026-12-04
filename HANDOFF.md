# 交接说明（给下一位接手的人 / Claude）

仓库：https://github.com/limdeyi1233-wq/deepseek （分支 `main`）

目标文件：`libminecraftpe.so`，Bedrock 1.26.x arm64-v8a，342,231,392 字节，
MD5 `91f59829cceb47e82020ac5e471591b2`。

---

## 一、已经做完的

| 部分 | 状态 | 位置 |
|---|---|---|
| 工程骨架（CMake + GitHub Actions） | ✅ CI 全绿 | `CMakeLists.txt`、`.github/workflows/build.yml` |
| 换鞘翅逻辑（备份 + 落地还原） | ✅ 有测试 | `src/features/ElytraSwap.cpp` |
| 灵魂出窍逻辑（偏移累加、半径夹紧） | ✅ 有测试 | `src/features/Freecam.cpp` |
| 指令解析 `/fc开启灵魂出窍`、`/fc关闭灵魂出窍` | ✅ 有测试 | `src/commands.cpp` |
| 菜单「指令输入」框（等效聊天栏） | ✅ | `src/mod/MyMod.cpp` |
| 两条签名（applyTurnDelta / getFov） | ✅ 已验证唯一命中 | `src/game/Hooks.cpp`、`docs/签名记录.md` |
| 接口逆向（RTTI / typeinfo / vtable） | ✅ 4 个类全表 | `docs/接口逆向.md` |
| 安装包 | ✅ 可装 | 每次 CI 的 `ElytraSwap-levipack` 构件 |

## 二、还没做完的（唯一缺口）

**灵魂出窍真正生效的最后一步：找到游戏里「每帧把相机世界坐标写出去」的那个函数。**

现状：`src/platform_impl.cpp` 里 `can_override_camera()` 返回 `false`，
所以按 `/fc开启灵魂出窍` 只会提示「相机 hook 没接上」。

需要的产出：一个能 detour 的函数地址 + 一个稳定的字节签名，
然后实现 `plat::set_camera()` / `plat::clear_camera()`。

## 三、已经排除的路（别重复踩）

1. **参考包 `bedrock_toolbox_native 0.2.0` 里没有现成实现**
   它的 `Freecam::init` 只打印
   `[Awaiting 1.21.130.3 camera/input signatures]`，`setPosition` 全是偏移累加。
2. **`Camera` 没有 RTTI** —— 不是多态类，相机不走虚函数，vtable 里找不到。
3. **SDK 没有聊天 API** —— 公开头文件只有 touch/key/text/mouse/document 回调，
   用 `registerTextInputCallback` 截字会吃掉正常聊天输入，已否掉。
4. **按字符串 xref 找到的 4 个聊天/指令函数都不可用** —— 全是 1.6–4.5 KB 的
   渲染与格式化混杂体，detour 风险高。
5. **getFov 邻域扫描无效** —— 周边 ±32 KB 全是哈希表模板代码，不是 LevelRendererPlayer 的翻译单元。

## 四、现成的工具（都在 `ghidra_scripts/`）

| 脚本 | 作用 |
|---|---|
| `find_sig.ps1` | 按通配字节串扫 `libminecraftpe.so`（`?` 是单字节通配） |
| `find_rtti.ps1` | RTTI 名字 → typeinfo |
| `find_vtable.ps1` | typeinfo → vtable → 虚表全部槽位 |
| `find_xref.ps1` | **ADRP+ADD 交叉引用扫描**（C# 编译进去，205 MB 0.1 秒扫完，不需要全量分析） |
| `find_func_of.ps1` | 用 `.eh_frame` 的 791,955 个函数边界，反查地址属于哪个函数 |
| `DecompFunc.java` | Ghidra 无界面反编译指定地址（自动建函数） |
| `ScanRegion.java` | 按函数序言扫一段地址并批量反编译 |

## 五、关键地址约定

- **Ghidra 镜像基址是 `0x100000`**：Ghidra 地址 = 文件 VA + `0x100000`
- 已验证的 vtable：
  - `LocalPlayer` @ `0x139f7a00`（方法都落在 `0xaf5xxxx`）
  - `LevelRendererPlayer` 五张表：`0x13a56330` / `0x13a564a0` / `0x13a565b0` / `0x13a565e8` / `0x13a56610`（方法都落在 `0xb7xxxxx`）
  - `MovePlayerPacket` @ `0x13b96860`，`Player` @ `0x13d43858`
- 签名命中：`LocalPlayer::applyTurnDelta` = `0x0af60400`，`LevelRendererPlayer::getFov` = `0x0b7c9244`

## 六、建议的下一步

1. 全量分析（3–8 小时、6–8 GB 内存）建立调用图，再从上往下追相机；
   或者
2. 用 `find_xref.ps1` 找别的锚点字符串（例如渲染/相机相关的日志文本），
   把候选函数缩到 1 KB 以下的小函数再 detour；
3. 真机配合：装带 dump 的包，进游戏转动视角把内存打出来，反推 `LocalPlayer` 的坐标偏移，
   再往相机那一层推。

## 七、构建 / 验证

推送到 `main` 会自动跑 CI：`logic-test`（纯逻辑，电脑上跑）→ `build`（NDK 交叉编译）。
绿了之后在 Actions 页面下载 `ElytraSwap-levipack`。
