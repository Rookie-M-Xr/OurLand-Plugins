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
│   ├── plugin-development-guide.md            # 插件开发完整规范（D1/D2、4 种详情类型、代理/Fake-IP、调试）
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
├── official/                                  # OurLand 官方默认插件（ourland-shelf、ourland-perf）
├── templates/
│   └── cpp-plugin-template/                   # 开箱即用的新 C++ 插件工程模板
└── tools/
    ├── check_plugin.py                        # 元数据 + ABI 兼容性 + ZIP 安全检查（纯 Python 标准库）
    ├── check_plugin.ps1                       # Windows PowerShell 本地校验脚本（无需 Python）
    └── package_plugin.ps1                     # 一键校验并打包为可导入 OurLand 的 .zip 安装包
```

---

## 2. 插件系统整体架构

OurLand 采用**进程外强隔离**的插件架构，**不通过 `LoadLibrary` / `QLibrary` 将第三方 C++ DLL 直接加载到宿主进程内**，从根源上杜绝插件崩溃拖垮灵动岛、堆污染以及编译器/Qt ABI 不一致问题：

| 运行模式 | `runtime` 取值 | 形态 | 适用场景 | 安全隔离机制 |
| :--- | :--- | :--- | :--- | :--- |
| **D1 声明式插件** | `"d1"` | 仅需单个 `plugin.json`，零二进制代码 | 定时拉取 HTTPS JSON API 并渲染卡片/胶囊 | 强制 HTTPS、域名白名单、防 SSRF（兼容系统代理与 TUN Fake-IP）、响应上限 512 KiB |
| **D2 独立进程插件** | `"d2"` | `plugin.json` + 独立可执行文件（如 C++ `.exe`） | 本地计算、系统监控、交互面板、后台状态机 | 独立进程 + Windows Job Object（宿主退出自动清理）+ 首次/SHA-256 变更授权弹窗 + stdin/stdout UTF-8 JSON Lines（单行上限 64 KiB）+ 连续失败 3 次自动熔断 |

> 注：`official/` 中的官方默认插件通过受控内部 `nativeBridge` 字段与宿主原生能力对接；**宿主在加载第三方插件时会自动剥离 `nativeBridge`**，第三方插件必须且只需面向公共 D1/D2 协议开发。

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

编辑 `CMakeLists.txt` 顶部的 `PLUGIN_ID`（全局唯一小写 ID，如 `com.yourname.hello`）、`PLUGIN_NAME` 与 `PLUGIN_AUTHOR`。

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
