# Changelog — OurLand Plugin ABI & SDK

本文件记录 OurLand 插件公共 ABI、协议规范与 SDK 的全部版本变更。
**规则**：插件 ABI 版本（`Major.Minor.Patch`）与 OurLand 主体软件版本（如 `1.2.2`）严格解耦，绝不混用。

---

## [ABI 1.0.0] — 2026-12-22

### 新增（Initial Baseline）
- **公共 SDK 头文件（`include/ourland_plugin/`）**：
  - `abi_version.h`：定义 `OURLAND_PLUGIN_ABI_MAJOR=1`、`MINOR=0`、`PATCH=0`，宿主能力位掩码 `OURLAND_CAP_*` 与纯 C 兼容性检查函数 `ourland_check_abi_compatibility()`。
  - `protocol.h`：固化与 OurLand 宿主完全一致的 D2 JSON Lines 协议消息类型与全部安全上限（单行 64 KiB、UI 128 节点/12 层深度/256 画布图元、ZIP 32 MiB/64 MiB/500 文件、连续失败 3 次熔断等）。
  - `c_abi_boundary.h`：定义严格的跨模块 C ABI 边界契约（调用约定、`struct_size` 版本头、不透明句柄、显式所有权释放回调），用于约束进程内模块边界及未来 C ABI 扩展。
  - `plugin_sdk.hpp`：零 Qt / 零宿主内部依赖的 Header-only C++17 D2 插件 SDK。
- **完整开发规范与 ABI 文档（`docs/`）**：
  - `plugin-development-guide.md`：涵盖 D1/D2 架构选型、4 种详情类型（`service` / `card` / `window` / `fullCard`）、代理与 TUN Fake-IP 规则、凭据安全与调试排障。
  - `abi-specification.md`：明确公共 ABI 边界、进程外协议契约与 C++ 跨模块 ABI 调用约束（附正反代码示例）。
  - `abi-versioning-and-compatibility.md`：定义 Major.Minor.Patch 版本体系、6 场景兼容矩阵、加载前校验流程与 ABI 变更管理规范，并如实标注当前宿主已实现与待补齐的校验项。
- **5 个可独立编译的 C++17 示例工程（`examples/01-* ~ 05-*`）**：
  - 最小插件、宿主服务调用插件、功能注册与画布交互插件、后台线程生命周期与资源释放插件、ABI 版本与兼容性矩阵检查插件。
- **开箱即用项目模板（`templates/cpp-plugin-template/`）**与**自动化校验/打包工具（`tools/check_plugin.py`、`tools/check_plugin.ps1`、`tools/package_plugin.ps1`）**。

### 兼容性说明
- 对应 OurLand 宿主基线：`kPluginApiVersion = 1`（OurLand `1.2.2+` / `dev-OurLand`）。
- 已有的 `official/ourland-shelf`、`official/ourland-perf` 与 `examples/demo-d1-*` / `demo-d2-clock` 100% 保持兼容。

---

## 维护规范（供 SDK 维护者遵循）

1. **Patch 升级（`1.0.x`）**：仅限文档勘误、头文件注释修正、非破坏性 bug 修复；不改变任何字段、消息类型或结构体布局。
2. **Minor 升级（`1.x.0`）**：向后兼容的新增可选字段、新增消息类型、新增宿主能力位或新增 UI 原语；旧插件无需重新编译即可在新宿主上正常运行。
3. **Major 升级（`x.0.0`）**：任何删除/重命名必填字段、修改已有消息语义或破坏结构体布局的变更，必须升级 Major 并在 `CHANGELOG.md` 写明迁移指南。
