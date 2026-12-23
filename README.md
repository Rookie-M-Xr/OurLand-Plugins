# OurLand 插件开发仓库（Official Plugin SDK & ABI Specification）

欢迎来到 **OurLand** 官方插件开发仓库。本仓库是面向第三方开发者与内部开发者的统一入口，提供公共 ABI 头文件、零依赖 C++17 SDK、完整开发规范、ABI 兼容规范、可编译示例工程、新工程模板以及本地自动化校验与打包工具。

即使你从未接触过 OurLand 主体软件源码，只要按照本指南操作，即可在 10 分钟内独立完成第一个 C++ 插件的开发、编译、校验、打包与加载运行。

---

## 1. 仓库目录结构

```text
OurLand-Plugins/
├── README.md                                  # 插件开发总入口与端到端入门指南（本文件）
├── CHANGELOG.md                               # 插件 ABI 版本与接口变更历史
├── CMakeLists.txt                             # 顶层构建配置（导出 OurLand::PluginSDK 与全部 C++ 示例）
├── include/
│   └── ourland_plugin/
│       ├── abi_version.h                      # ABI 版本宏、宿主能力位掩码与纯 C 兼容性判断
│       ├── protocol.h                         # D2 JSON Lines 协议常量、消息类型与安全硬上限
│       ├── c_abi_boundary.h                   # 跨模块 C ABI 边界契约与约束示范
│       └── plugin_sdk.hpp                     # Header-only C++17 D2 插件 SDK（零 Qt 依赖）
├── docs/
│   ├── plugin-development-guide.md            # 插件开发完整规范（D1/D2/D3、4 种详情类型、代理/Fake-IP、调试）
│   ├── abi-specification.md                   # ABI 接口规范与 C++ 跨模块调用约束（附正反代码示例）
│   └── abi-versioning-and-compatibility.md    # ABI 版本管理、6 场景兼容矩阵与变更治理规范
├── examples/
│   ├── 01-minimal-plugin/                     # 示例 1：最小插件（加载握手、刷新与优雅卸载）
│   ├── 02-host-service-plugin/                # 示例 2：调用宿主服务（胶囊提醒、胶囊常驻位、配置与凭据）
│   ├── 03-extension-register-plugin/          # 示例 3：功能注册（独立窗口、声明式 Canvas 与按钮交互）
│   ├── 04-lifecycle-plugin/                   # 示例 4：生命周期管理（后台线程、互斥同步与 1.5s 优雅退出）
│   ├── 05-abi-version-check-plugin/           # 示例 5：ABI 版本声明、握手校验与 6 场景矩阵自测
│   ├── demo-d1-repo/                          # 官方 D1 声明式中型卡片示例（无需编译）
│   ├── demo-d1-service/                       # 官方 D1 声明式无界面服务示例
│   └── demo-d2-clock/                         # 官方 D2 独立窗口矢量表盘时钟示例
├── sdk/
│   └── include/ourland/
│       └── NativePluginInterface.h            # D3 原生动态库（.dll）插件 C++/Qt6 共享接口与 C 导出 ABI
├── official/                                  # OurLand 官方默认插件（番茄钟 ourland-pomodoro、设备性能看板 ourland-perf 与置物架 ourland-shelf 均已全部拆离为独立源码 D3 原生动态库插件（ABI v4））
├── schema/
│   └── plugin.schema.json                     # plugin.json 清单 JSON Schema（name 最多 16 字、可选 releaseDate 等）
├── templates/
│   └── cpp-plugin-template/                   # 开箱即用的新 C++ 插件工程模板
└── tools/
    ├── check_plugin.py                        # 元数据 + ABI 兼容性 + ZIP 安全检查（纯 Python 标准库）
    ├── check_plugin.ps1                       # Windows PowerShell 本地校验脚本（无需 Python）
    └── package_plugin.ps1                     # 一键校验并打包为可导入 OurLand 的 .zip 安装包
```

---

## 2. 插件系统整体架构

OurLand 提供三档插件运行模式：D1 声明式与 D2 独立进程插件采用**进程外强隔离**，不把第三方代码加载进宿主进程；D3 原生动态库插件则以同进程 Qt6 `.dll` 方式加载，用于需要 100% 原生 UI 与交互的官方/高信任插件，并通过导出符号、ABI 与 Qt 版本强校验及高风险授权弹窗加以约束：

| 运行模式 | `runtime` 取值 | 形态 | 适用场景 | 安全隔离机制 |
| :--- | :--- | :--- | :--- | :--- |
| **D1 声明式插件** | `"d1"` | 仅需单个 `plugin.json`，零二进制代码 | 定时拉取 HTTPS JSON API 并渲染卡片/胶囊 | 强制 HTTPS、域名白名单、防 SSRF（兼容系统代理与 TUN Fake-IP）、响应上限 512 KiB |
| **D2 独立进程插件** | `"d2"` | `plugin.json` + 独立可执行文件（如 C++ `.exe`） | 本地计算、系统监控、交互面板、后台状态机 | 独立进程 + Windows Job Object（宿主退出自动清理）+ 首次/SHA-256 变更授权弹窗 + stdin/stdout UTF-8 JSON Lines（单行上限 64 KiB）+ 连续失败 3 次自动熔断 |
| **D3 原生动态库插件** | `"d3"` | `plugin.json` + 同进程 Qt6 动态库（`.dll`） | 需要 100% 原生 UI/物理弹簧动效、液态分体胶囊接管或原生 `QWidget` 大卡的官方/高信任插件 | 4 个 C 符号导出校验 + D3 ABI 版本与 Qt 主次版本强校验 + 第三方高风险确认弹窗与 SHA-256 持久化 + 支持「撤销授权」与安全热卸载 |

> 注：番茄钟（`official/ourland-pomodoro`）、设备性能看板（`official/ourland-perf`）与置物架（`official/ourland-shelf`）三大官方默认插件均已彻底拆离私有主仓，成为本仓库内完整开源的 **D3 原生动态库（`.dll`）插件**（D3 ABI v4），100% 保留原版灵动岛毛玻璃自绘、物理弹簧交互与系统级文件拖放。原有的宿主内部 `nativeBridge` 桥接已随剥离一并废弃移除。

**D3 ABI v4 通用扩展点**（见 `sdk/include/ourland/NativePluginInterface.h`，宿主不做任何业务特判）：

- **收起态胶囊接管**：`wantsCollapsedCapsule()`、`collapsedCapsuleShape()`、`paintCollapsedCapsule()`、`tickAnimation()` 与收起态鼠标事件，可自定义液态分体胶囊与动画；
- **通用 `fullCard` 展开大卡**（ABI v2）：`wantsFullCardPage()`、`paintFullCard()` 及鼠标、悬停、滚轮、右键与拖放事件（`onFullCardDragEnter` / `onFullCardDrop` 等）；滚轮到达内部滚动边界时返回 `false`，由宿主无缝切换展开页；宿主统一绘制毛玻璃底板、底部页码点与左上角「首页」返回按钮；
- **收起态内联指标**（ABI v2）：`collapsedInlineMetrics()` 在闲时收起态胶囊中展示圆环指标；
- **全局文件拖放目标**（ABI v3）：`wantsGlobalDropTarget()` 让宿主在收起态或其它展开页也能把系统文件拖入路由给该插件；
- **宿主交互锁**（ABI v3）：`setHostInteractionLock(bool)` 在插件弹出子窗口或执行系统级拖出期间阻止宿主失焦自动收起；
- **统一主体日志入口**（ABI v4）：`log(NativeLogLevel, message)` 将插件日志直接写入 OurLand 主体日志（自动附加 `[Plugin:<pluginId>]` 前缀，共享日志自动清理周期）；
- **插件独立配置文件路径**（ABI v4）：`configFilePath()` 返回该插件专属独立配置文件绝对路径（`config/plugins/<safePluginId>.json`）；
- **D3 ABI `Major.Minor` 向后兼容模型**（ABI v4.0+）：`OURLAND_D3_MAKE_ABI(major, minor)` 编码（`4000` = `v4.0`，自动兼容旧单整数 `3`/`4`），`INativePluginHost::hostAbiMinor()` 支持能力探测；遵循「虚表末尾追加」演进铁律，同 `Major` 且插件 `Minor <= 宿主 Minor` 时老插件免重编无缝加载；不兼容插件不再静默消失，而是在「插件」管理页清晰标注版本差异、禁止加载并保留卸载入口。

---

## 3. 开发环境要求

| 项目 | 宿主环境（参考） | D2 C++ 插件开发环境要求 |
| :--- | :--- | :--- |
| 操作系统 | Windows 10 / 11 (x64) | Windows 10 / 11 (x64) |
| C++ 标准 | C++17 | **C++17**（或更高） |
| 编译器 | MinGW-w64 GCC 14.2.0 (`x86_64-posix-seh-rev2`) | MinGW-w64 GCC 11+ / MSVC 2019+ / Clang（**无需与宿主编译器一致**） |
| Qt 版本 | Qt 6.11.1（宿主需 Qt 6.2+ Widgets/Network） | **零 Qt 依赖**（D2 插件通过 JSON Lines 渲染声明式 UI，不链接 Qt） |
| 构建工具 | CMake 3.21+ | CMake 3.20+ |
| 辅助校验工具 | — | Windows PowerShell 5.1+（内置）或 Python 3.8+（可选） |

---

## 4. 获取 SDK 并编译全部示例（验证环境）

```powershell
# 1. 克隆插件开发仓库
git clone https://github.com/Rookie-M-Xr/OurLand-Plugins.git
cd OurLand-Plugins

# 2. 使用 MinGW64 + CMake 编译全部 C++ 示例（默认静态链接 MinGW 运行时，产物可独立运行）
cmake -S . -B build -G "MinGW Makefiles"
cmake --build build -j

# 3. 运行 ABI 兼容性矩阵自测
.\build\examples\05-abi-version-check-plugin\abi-version-check-plugin.exe --self-test

# 4. 校验仓库内全部示例与官方插件的清单和 ABI 规范
powershell -File tools\check_plugin.ps1 -ScanDirs examples,official
```

---

## 5. 从零创建你的第一个 C++ 插件（端到端流程）

### 第 1 步：复制模板工程

```powershell
Copy-Item -Recurse templates\cpp-plugin-template ..\my-first-plugin
cd ..\my-first-plugin
```

编辑 `CMakeLists.txt` 顶部的 `PLUGIN_ID`（全局唯一小写 ID，如 `com.yourname.hello`）、`PLUGIN_NAME`（最多 16 个字符，插件管理卡片单行显示）与 `PLUGIN_AUTHOR`。

### 第 2 步：实现必须的插件接口

打开 `src/main.cpp`，继承 `ourland::PluginBase` 并按需覆写以下生命周期与扩展方法：

1. `abiRequirement()`（可选，默认声明 `ABI 1.0`）：声明所需 ABI Major/Minor 与宿主能力位掩码。
2. `onInitialize(ctx, errorMessage)`：处理宿主 `initialize` 握手，读取初始配置与宿主版本。
3. `onRefresh(req, host)`（**必填**）：响应宿主刷新，通过 `host.publish(req.requestId, payload)` 推送标题、摘要、数据、声明式 UI 或胶囊提醒/常驻位。
4. `onAction(req, host)`（可选）：响应用户在声明式按钮上的点击回调。
5. `onSettingsUpdated(settingsJson, host)`（可选）：热更新插件配置。
6. `onShutdown()`：收到 `shutdown` 或 stdin EOF 时在 **1500 ms 宽限期内**释放线程、句柄与文件锁。

### 第 3 步：编译、本地协议联调与校验

```powershell
# 编译（产物自动整理至 build\dist\，包含 plugin.json 与 .exe）
cmake -S . -B build -G "MinGW Makefiles" -DOURLAND_SDK_INCLUDE_DIR="..\OurLand-Plugins\include"
cmake --build build -j

# 命令行手动喂入 JSON Lines 联调（不启动 OurLand 即可完整验证协议！）
@(
  '{"type":"initialize","id":1,"apiVersion":1,"hostVersion":"1.2.2","pluginId":"com.yourname.hello","settings":{}}'
  '{"type":"refresh","id":2,"reason":"manual"}'
  '{"type":"shutdown","id":3}'
) | .\build\dist\my-ourland-plugin.exe
```

若 stdout 依次输出 `initialized`（`"ok":true`）、`publish` 与 `shutdown_ack` 且进程退出码为 `0`，说明协议交互完全正确。

### 第 4 步：打包为 `.zip` 并导入 OurLand

```powershell
# 一键完成清单校验 -> 打包 -> ZIP 安全复检（防 Zip Slip、超限检查）
powershell -File ..\OurLand-Plugins\tools\package_plugin.ps1 `
    -PluginDir build\dist `
    -OutZip my-first-plugin.zip
```

打开 OurLand → **管理** → **插件管理** → 点击 **导入 ZIP**，选择 `my-first-plugin.zip`，启用插件并在弹出的独立进程授权确认窗中核对路径与 SHA-256 后点击允许，即可在灵动岛展开大卡或独立窗口中看到你的插件。

---

## 6. 调试方法与常见加载失败排查

### 调试技巧
- **命令行隔离联调**：如上第 3 步，直接通过管道输入 JSON Lines，所有调试日志请输出到 `std::cerr`（**严禁向 `std::cout` 打印非 JSON 文本**，否则宿主会判定协议损坏）。
- **安全模式逃生**：若插件异常导致宿主启动异常，可用 `OurLand.exe --no-plugins` 进入安全模式，或利用宿主崩溃哨兵自动触发的安全模式停用问题插件。
- **二进制变更重授权**：重新编译替换 `.exe` 后，文件 SHA-256 会变化，宿主会要求重新确认授权，属于正常安全机制。

### 常见错误速查表

| 现象 / 报错 | 常见原因 | 解决方案 |
| :--- | :--- | :--- |
| `不兼容的 apiVersion` | `plugin.json` 中 `apiVersion` 不等于 `1` | 改为 `1` 并核对 `docs/abi-versioning-and-compatibility.md` |
| `需要 OurLand x.y.z 及以上版本` | `minHostVersion` 高于当前宿主版本 | 降低 `minHostVersion` 或升级 OurLand |
| `握手超时（5000 ms）` | 未回复 `initialized`、`stdout` 未 `flush` 或打印了杂项日志 | 使用 `ourland::runPlugin()`，调试日志改写 `stderr` |
| `刷新/动作响应超时（8000 ms）` | `onRefresh` 阻塞超过 `requestTimeoutMs` | 耗时计算放入后台线程缓存，或适当调高 `d2.requestTimeoutMs` |
| `已自动停用`（熔断） | 插件连续失败达到 3 次（崩溃/超时/协议错误） | 修复根因后在插件管理页重新启用以重置失败计数 |
| 导入 ZIP 失败 | 包含 `..` 路径、符号链接、加密条目或体积超 32 MiB | 使用 `tools/package_plugin.ps1` 打包并运行 `tools/check_plugin.ps1` |
| D2 进程在他人电脑无法启动 | 动态链接了 MinGW `libstdc++-6.dll` / `libwinpthread-1.dll` | 保持 CMake 选项 `-static -static-libgcc -static-libstdc++` 开启 |

---

## 7. 深入文档与示例导航

- **完整开发规范**：[docs/plugin-development-guide.md](docs/plugin-development-guide.md)
- **ABI 接口规范与 C++ 跨模块约束**：[docs/abi-specification.md](docs/abi-specification.md)
- **ABI 版本管理与兼容性矩阵**：[docs/abi-versioning-and-compatibility.md](docs/abi-versioning-and-compatibility.md)
- **变更记录与维护规范**：[CHANGELOG.md](CHANGELOG.md)
- **推荐学习顺序**：`01-minimal-plugin` → `02-host-service-plugin` → `03-extension-register-plugin` → `04-lifecycle-plugin` → `05-abi-version-check-plugin`。

---

## 8. 官方默认插件（`official/`）

| 目录 | 插件 ID | 名称 | 运行模式 | 详情类型 | 功能说明 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `official/ourland-pomodoro/` | `ourland.official.pomodoro` | 番茄钟 | D3 动态库（`ourland-pomodoro.dll`，独立源码，ABI v4） | `service`（界面位于收起胶囊） | 番茄专注倒计时，收起态液态分体胶囊与 240Hz 物理弹簧动效，右键快捷控制 |
| `official/ourland-perf/` | `ourland.official.perf` | 设备性能看板 | D3 动态库（`ourland-perf.dll`，独立源码，ABI v4） | `fullCard` 完整卡片页 | CPU / GPU / 内存 / 磁盘 / 网络速率、Top 5 进程与同卡设备电量监控，可选收起态内联圆环指标 |
| `official/ourland-shelf/` | `ourland.official.shelf` | 置物架 | D3 动态库（`ourland-shelf.dll`，独立源码，ABI v4） | `fullCard` 完整卡片页 | 文件暂存、分类筛选、搜索与批量管理、系统级文件拖入/拖出与剪贴板历史 |

**官方插件源码现状：** 三个官方默认插件均已拆离主仓，在本仓库内提供完整 C++17/Qt6 独立源码与 CMake 工程，各目录下的 `README.md` 有编译说明。

## 9. 内置示例插件（`examples/demo-*`）

| 目录 | 名称 | 类型 | 说明 |
| :--- | :--- | :--- | :--- |
| `examples/demo-d1-repo/` | OurLand 仓库状态 | D1 中型卡片 | 请求公开仓库 `Rookie-M-Xr/OurLand-Releases` 的仓库信息，展示 Star 数等 |
| `examples/demo-d1-service/` | 版本速报 | D1 无界面服务 | 请求公开仓库 `Rookie-M-Xr/OurLand-Releases` 的最新 Release，通过胶囊提醒展示 |
| `examples/demo-d2-clock/` | 本地时钟心跳 | D2 独立窗口 | 宿主绘制的矢量表盘时钟独立窗口 |

两个 D1 示例请求的是公开的 `Rookie-M-Xr/OurLand-Releases` 仓库，无需登录或 Token 即可正常访问。

## 10. `plugin.json` 字段补充说明

完整字段见 [docs/plugin-development-guide.md](docs/plugin-development-guide.md#4-pluginjson-清单规范完整字段参考)，机器可读定义见 [schema/plugin.schema.json](schema/plugin.schema.json)。

- **`name`**：插件显示名，**最多 16 个 Unicode 字符**。插件管理卡片标题单行显示、不换行，超过 16 个字符的插件会被宿主拒绝加载（提示「插件 name 超过 16 个字符」）。
- **`releaseDate`**（可选）：发行时间，必须是严格的 `yyyy-MM-dd` 格式（例如 `"2026-12-22"`），显示在插件管理卡片的元信息行（版本号、发行时间、发行人）。留空或格式不符时宿主忽略该字段，不影响加载。
- **`author`**：发行人 / 作者，显示在插件管理卡片的元信息行。
- **`settings` 中的 `select` 选项**：`options` 数组的每一项既可以是纯字符串（显示文本与保存值相同），也可以是 `{ "label": "显示文本", "value": "保存值" }` 对象；下拉框显示 `label`，保存时写入 `value`。

## 11. 插件管理与使用说明

- **卡片布局**：插件管理页每张卡片左侧为插件名与信息区（介绍、版本号、发行时间、发行人），右侧上方为启用开关，下方为操作按钮（设置、预览、撤销授权、卸载）。
- **卸载任意插件**：每张卡片都提供「卸载」按钮，点击后二次确认。卸载会停用插件、停止其运行（含强制结束 D2 子进程）、清理该插件的配置与已保存密钥，并删除插件目录以释放磁盘空间。官方默认插件与内置示例插件也可以卸载；卸载后不会在重启或升级后自动恢复，如需再次使用，可通过「导入文件夹」或「导入 .zip」重新安装。三个官方默认插件重新导入后，仍按其 D3 动态库清单加载。
- **D2 插件撤销授权**：已授权的 D2 独立进程插件在管理页卡片上提供「撤销授权」按钮，点击后停用该插件并清除已保存的运行授权，下次启用时需重新确认权限。
- **完整卡片页导航**：`fullCard` 完整卡片页在展开大卡顶部标题栏左侧显示「首页」返回按钮，点击回到首页；内容区滚动到顶部或底部边界后，继续滚动滚轮会切换展开页。
- **网络兼容**：D1 插件的网络请求由宿主代发，兼容系统代理与 TUN Fake-IP（详见开发规范第 6 节）。
