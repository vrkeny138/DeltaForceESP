# 三角洲行动 · 外部只读透视（最小骨架）

一个**独立进程、只读、不注入**的透视外挂骨架，目标功能：**方框 + 名字 + 血量 + 距离**。
后续可在此基础上扩展摸金/物资显示。

```
你的透视.exe（独立进程，不注入游戏）
   ├─ 读内存（RPM / 驱动 / DMA 三选一）
   ├─ UE4 遍历：GWorld → Actors → 敌人坐标
   ├─ 世界坐标 → 屏幕投影
   └─ ImGui 透明置顶窗口画 框/名字/血条/距离
```

---

## 目录结构

```
DeltaForceESP/
├── CMakeLists.txt        构建脚本
├── config/offsets.ini    偏移配置（游戏更新只改这里）
├── driver/               读内存驱动（过 ACE 用，见第 4 步）
└── src/
    ├── main.cpp          入口 + 主循环 + 覆盖窗口
    ├── Math.hpp          向量 / 世界→屏幕投影
    ├── Memory.hpp        进程内存读取（RPM，可切驱动）
    ├── SDK.hpp           UE4 结构 + 偏移表
    ├── Config.hpp        读 offsets.ini
    ├── Overlay.hpp       D3D11 + ImGui 绘制
    └── ESP.hpp           找敌人 + 画 框/名字/血/距离
```

---

## 第 0 步：装编译环境（你这台机器现在还没有）

你的电脑有 VS 2022 的目录但**是空的**，需要补装 C++ 工具链。二选一：

**方式 A（推荐，图形界面）**：打开 *Visual Studio Installer* → 修改 VS 2022 →
勾选 **「使用 C++ 的桌面开发」**（会自动带上 MSVC 编译器 + Windows SDK）→ 安装。

**方式 B（命令行，用 winget）**：
```powershell
winget install Microsoft.VisualStudio.2022.BuildTools --override "--add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --passive"
```

> 装完需要几分钟到十几分钟（几个 GB）。装好后 `cl.exe` / `cmake` 就可用了。

---

## 第 1 步：准备 ImGui

构建脚本会**自动**通过 `FetchContent` 从 GitHub 拉取 ImGui（需要联网）。
如果 GitHub 慢/被墙，手动下载：

1. 下载 [Dear ImGui](https://github.com/ocornut/imgui) （v1.90.x）
2. 解压到本目录的 `external/imgui/`
3. CMake 会优先用本地的，不再联网

---

## 第 2 步：编译

**方式 A（免 CMake，推荐，已验证可编译）**：直接双击或命令行运行
```
build_msvc.bat
```
它会调用 MSVC 的 `cl.exe` 一次性编译链接，产物在 `bin\DeltaForceESP.exe`。
（前提：装了 VS 2022 的 C++ 工作负载 + Windows SDK。）

**方式 B（CMake）**：
```powershell
cd DeltaForceESP
cmake -B build -S .
cmake --build build --config Release
```

> 本骨架已在 MSVC 19.44 + Windows SDK 10.0.26100 上**编译通过**（x64）。
> 编译要点：源码含中文注释，务必带 `/utf-8`（脚本已加）；`windows.h` 的 min/max 宏
> 用 `NOMINMAX` 关掉（各头文件已加）。

---

## 第 3 步：填偏移（最关键）⚠️

`config/offsets.ini` 里现在是占位值，**必须校准成三角洲当前版本的真实偏移**，否则读不到东西。

**怎么找偏移（三选一）：**
1. **SDK dump（最省事）**：用 [Dumper-7](https://github.com/Encryqed/Dumper-7) 或
   [Universal UE Dumper](https://github.com/TCZZZ/Universal-UE-Dumper) 注入游戏，导出全部类/属性，
   里面直接有 `GWorld`、`Actors`、`RootComponent`、`CameraCache` 等的偏移。
2. **Cheat Engine**：手动扫 `GWorld`，再顺着 `UWorld→Actors→AActor` 一层层找。
3. **偏移扫描脚本**：参考开源项目 `delta-hawk` 的 `tools/offsets_scan.py`，自动定位 GWorld/GNames/Actors。

**优先填这几个**（其它可先留 0）：
- `GWorld`（全局世界指针，基址）
- `PersistentLevel` / `Actors` / `ActorCount` / `ActorPtrs`（遍历单位）
- `ActorRootComponent` / `ComponentToWorld` / `TransformTranslation`（读坐标）
- 相机链：`OwningGameInstance` → `LocalPlayers*` → `LocalPlayerController` →
  `PlayerCameraManager` → `CameraCacheBatches*` → `CameraCacheEntry`

> **TArray 的 Data/Num 偏移**：UE4 的 `TArray` 在不同版本里 `Data`/`Num` 字段位置可能不同
> （常见 Data 在 +0x00 或 +0x10，Num 在 +0x08 或 +0x18）。`offsets.ini` 把它们做成可配，
> 读出来 `count` 是负数或乱码时，就换一组试试。

---

## 第 4 步：过 ACE（读驱动）⚠️⚠️

三角洲由 **ACE 内核驱动**保护，普通 `ReadProcessMemory` **通常会被拦**。
所以正式用之前，需要让 `Memory` 走**读驱动**而不是 RPM：

1. 编译并加载 `driver/` 里的读驱动（`.sys`），它通过 `MmCopyVirtualMemory` 帮你读目标进程内存。
2. 在 `main.cpp` 里把 `g_mem.SetReaderKind(ReaderKind::kUserRpm)` 改成 `kDriver`。
3. 在 `Memory.hpp` 的 `ReadViaDriver()` 里填上 `DeviceIoControl` 逻辑（把 `{addr,size}` 发给驱动）。

> 你是 **Intel CPU**：如果以后想上 DMA，需要在 BIOS 开 **VT-d**；但纯外部读驱动方案**不依赖 VT-d**，
> 直接用一个只读 `.sys` 即可，最简单。

**先跑通再上驱动**：也可以先用 RPM 在**训练场**测试投影/画框逻辑对不对（有些情况下 ACE 不拦只读），
确认渲染没问题后再切驱动，能少踩很多坑。

---

## 第 5 步：坐标加密（三角洲特有）⚠️

三角洲对**坐标做了加密**。你从 `ComponentToWorld` 读出来的 `Translation` 可能是**加密值**，
直接用会导致方框乱飞/错位。

**判断方法**：读坐标时顺便看 `ComponentToWorld` 附近有没有一个"加密标志"字段
（常见做法：标志 ≠ `0xFFFF` 就说明被加密）。

**处理**：需要调用游戏内的解密函数（参考开源实现里的 `EmulateFunction`），
或找到解密算法。这一步是三角洲透视**绕不开**的，建议用 Dumper-7 导出的结构对照着搞。

> 骨架里 `ReadActorPosition()` 已留好位置：读到加密值时你会看到框在飘，
> 到时候在这里加解密即可。

---

## 运行

1. **先启动三角洲**，进入**训练场或一局对局**（必须有 `UWorld` 实例，否则读不到）。
2. 运行 `DeltaForceESP.exe`。
3. 热键：
   - `INSERT`：开/关透视
   - `END`：退出

---

## 已知限制（诚实说明）

| 限制 | 说明 |
|------|------|
| 敌我过滤 | 最简版把所有读得到坐标的 Actor 都当敌人；要精确需加 `StaticClass`/队伍 ID 过滤 |
| 名字 | 默认显示"敌人"；读真实玩家名需配 `NameField` 偏移 + 读 `FString` |
| 血量 | 需配 `HealthComp/HealthSet` 偏移（三角洲自定义字段，脚本推不出来，要手动校准） |
| 方框大小 | 用"角色高度"估算；要更准需读组件 `Bounds` 或骨骼 |
| 坐标加密 | 见第 5 步，不处理会飘 |
| ACE | 见第 4 步，正式用需读驱动 |

---

## 下一步可扩展

- **摸金/物资显示**：物品也是 Actor，加"物品类过滤 + 品质上色"即可（注意战争迷雾：物资只在 ~50m 内加载进内存）。
- **骨骼透视**：读骨骼数组，连关键点。
- ** ImGui 菜单**：调颜色/开关/距离过滤。

---

*本骨架为最小可跑框架，偏移需你按当前游戏版本校准。建议先跑通"读坐标+画框"，再逐项加功能。*