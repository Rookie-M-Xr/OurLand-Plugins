# OurLand 插件 ABI 版本管理与兼容性规范

本文档定义 OurLand 主体软件与插件之间的 ABI 版本号规则、6 场景兼容性判断矩阵、加载前检查流程与长期变更治理规范，并**如实标注当前宿主已实现的校验项与待主体软件配合补齐的演进项**。

---

## 1. 版本号定义（严禁与主体软件版本混用）

| 版本类型 | 示例 | 语义与变化频率 | 存储位置 |
| :--- | :--- | :--- | :--- |
| **主体软件版本** | `1.2.2`、`1.3.0` | 面向用户的产品发布版本，随 UI、功能与 Bug 修复频繁升级 | OurLand `CMakeLists.txt` (`OURLAND_VERSION`) |
| **插件 ABI 版本** | `1.0.0`（`Major.Minor.Patch`） | 宿主与插件之间的二进制/协议契约版本，**稳定优先、独立演进** | SDK `include/ourland_plugin/abi_version.h` |
| **插件自身版本** | `0.4.1` | 单个插件自己的迭代版本 | 插件 `plugin.json` 的 `version` 字段 |

### ABI 三段式语义
- **Major（主版本号）**：发生**不兼容的破坏性变更**时递增（如删除/重命名必填消息字段、修改协议传输格式、改变 C ABI 结构体已有字段布局）。对应当前宿主 `kPluginApiVersion = 1`。
- **Minor（次版本号）**：发生**向后兼容的功能扩展**时递增（如新增可选 JSON 字段、新增 UI 组件/画布原语、新增宿主能力位、在 C ABI VTable 末尾追加新函数槽位）。
- **Patch（修订号）**：仅限**零接口变更的缺陷修复或文档勘误**（如修复超时边界判断、修复 SDK 内部转义 bug），不影响任何兼容性判定。

---

## 2. 六大场景兼容性判断矩阵

以下规则已固化为纯 C 公共函数 `ourland_check_abi_compatibility()`（位于 `include/ourland_plugin/abi_version.h`），并在 `examples/05-abi-version-check-plugin --self-test` 中通过自动化验证：

| 场景 | 示例（插件要求 vs 宿主提供） | 处理策略 | 返回结果码 | 宿主/插件行为 |
| :--- | :--- | :--- | :--- | :--- |
| **1. 完全一致** | 插件 `1.0` vs 宿主 `1.0` | **允许加载** | `OURLAND_ABI_COMPAT_OK` | 正常初始化与运行 |
| **2. 插件次版本低于宿主** | 插件 `1.0` vs 宿主 `1.2` | **允许加载**（向后兼容） | `OURLAND_ABI_COMPAT_OK_OLDER_PLUGIN` | 宿主保留旧协议语义，正常初始化 |
| **3. 插件次版本高于宿主** | 插件 `1.2` vs 宿主 `1.0` | **必须拒绝** | `OURLAND_ABI_COMPAT_ERR_PLUGIN_TOO_NEW` | 拒绝加载并提示用户升级 OurLand |
| **4. ABI 主版本不一致** | 插件 `2.0` vs 宿主 `1.0`（或 `1.0` vs `2.0`） | **必须拒绝** | `OURLAND_ABI_COMPAT_ERR_MAJOR_MISMATCH` | 拒绝加载，禁止进入初始化与业务调用 |
| **5. 依赖接口/能力缺失** | 插件声明需要 `OURLAND_CAP_UI_CANVAS_V1`，宿主未提供 | **必须拒绝** | `OURLAND_ABI_COMPAT_ERR_MISSING_CAP` | 拒绝加载并明确指出缺失的能力项 |
| **6. 运行时/架构/依赖不匹配** | x64 宿主遇到 ARM64 二进制、缺少动态运行库、或 `minHostVersion` 不足 | **必须拒绝** | `OURLAND_ABI_COMPAT_ERR_RUNTIME_MISMATCH` | 拒绝加载并给出明确诊断信息 |

---

## 3. 加载前版本检查机制（两阶段防线）

### 第一道防线：静态清单预检（进程启动前）
插件应在 `plugin.json` 中显式声明以下版本与兼容性元数据：

```json
{
  "version": "1.0.0",
  "apiVersion": 1,
  "abiVersion": "1.0.0",
  "minAbiMinor": 0,
  "maxAbiMinor": 0,
  "minHostVersion": "1.2.2"
}
```

宿主在扫描与导入插件时，**必须在启动任何插件进程之前**依次执行：
1. 校验 `apiVersion == hostAbiMajor`；
2. 校验 `minHostVersion <= OURLAND_VERSION`（SemVer 比较）；
3. 校验 `minAbiMinor <= hostAbiMinor`（及可选 `maxAbiMinor` 与运行时架构要求）；
4. 任一条件不满足则直接标记加载失败并展示明确中文错误原因，**绝不启动进程**。

### 第二道防线：运行期握手双向校验（`initialize`）
D2 进程启动后的首条消息为 `initialize`。基于本仓库 `plugin_sdk.hpp` 开发的插件会自动提取宿主版本信息并执行 `ourland_check_abi_compatibility()`；若插件判定宿主不兼容，立即回复 `{"type":"initialized","id":1,"ok":false,"message":"ABI incompatible: ..."}` 并以退出码 `2` 主动退出。

---

## 4. 当前 OurLand 宿主实现现状与待配合演进项（如实对照）

基于对主体软件 `dev-OurLand`（`src/plugins/PluginTypes.cpp`、`PluginD2Runner.cpp`）的只读审查，以下表格如实区分**当前宿主已落地项**与**需主体软件后续配合补齐项**：

| 检查项 | 当前宿主实现状态 | 说明与建议 |
| :--- | :--- | :--- |
| `apiVersion`（ABI Major）强校验 | **已实现** | `PluginTypes.cpp` 强制检查 `m.apiVersion == kPluginApiVersion (1)`，不匹配拒绝加载 |
| `minHostVersion` SemVer 校验 | **已实现** | `PluginTypes.cpp` 使用 `compareSemver(OURLAND_VERSION, m.minHostVersion) < 0` 拒绝过旧宿主 |
| `initialize` 携带 `apiVersion` 与 `hostVersion` | **已实现** | `PluginD2Runner.cpp` 握手时下发，且 `initialized.ok == false` 会阻断运行 |
| 省略 `apiVersion` 默认回退为 `1` | **存在风险** | 当前 `obj.value("apiVersion").toInt(kPluginApiVersion)` 允许缺省；建议未来宿主改为必填字段 |
| 清单解析 `abiVersion` / `minAbiMinor` / `maxAbiMinor` | **待宿主补齐** | 当前 SDK 头文件与 `tools/check_plugin.*` 已完整校验；宿主侧尚未解析这 3 个字段 |
| `initialize` 下发 `abiMinor` / `abiPatch` / `capabilitiesMask` | **待宿主补齐** | 当前宿主仅下发 `apiVersion` 与 `hostVersion`；SDK 在缺省时安全回退为 `1.0.0` + 默认能力集 |
| D2 二进制 PE 架构（x64/ARM64）预检 | **待宿主补齐** | 建议宿主在 `PluginImporter` 与启动前检查 PE 头机器码，避免启动后才报 `FailedToStart` |

---

## 5. ABI 变更管理与长期演进规范

1. **新增接口（保证旧插件 100% 兼容）**：
   - JSON Lines 协议中仅以**可选字段**或**新消息类型**追加，旧插件未携带该字段时宿主提供合理默认值；
   - 宿主能力集通过新增位掩码（`OURLAND_CAP_* `）表达，递增 `ABI Minor`。
2. **修改已有接口**：
   - **禁止**改变已有字段的数据类型、单位或语义；若确需新语义，必须新增字段（如 `timeoutMsV2`）并保留旧字段兼容。
3. **废弃与删除接口（平滑过渡）**：
   - 至少提前 **1 个 Minor 周期**在 `CHANGELOG.md` 与文档中标记 `[Deprecated]` 并给出替代方案；
   - 仅允许在下一个 **Major 升级**时正式移除废弃接口，避免一次性破坏大批存量插件。
4. **破坏性变更与多版本 SDK 维护**：
   - 当必须升级 `ABI Major`（如 `1.x` → `2.0`）时：在 `OurLand-Plugins` 仓库为旧主版本保留长期维护分支（如 `abi/v1`）与 Git Tag（如 `sdk-v1.x.y`）；宿主侧可按 `apiVersion` 路由至对应版本的 `Runner` 适配器，给予生态至少 6 个月的双版本过渡窗口。
5. **变更记录强制要求**：
   - 任何涉及 `include/ourland_plugin/` 的提交必须同步更新 `CHANGELOG.md`，写明版本号、影响范围与迁移指引。

---

## 6. D3 原生动态库 ABI（`Major.Minor`）演进与兼容规范

除 D1/D2 进程外协议的 `apiVersion` 外，同进程 Qt6 动态库插件（D3）在 `sdk/include/ourland/NativePluginInterface.h` 中采用独立的 **`Major.Minor` 向后兼容编码**：

1. **编码格式**：
   - `OURLAND_D3_MAKE_ABI(major, minor) = major * 1000 + minor`（当前为 `4.0` → `4000`）；
   - 辅助函数 `nativeAbiMajor(encoded)` 与 `nativeAbiMinor(encoded)` 自动兼容旧单整数（如 `3` → `3.0`、`4` → `4.0`）与新编码整数（`4000` → `4.0`、`4001` → `4.1`）。
2. **虚表末尾追加铁律**：
   - 严禁重排、删除或修改 `INativePluginHost` / `INativePlugin` 中已有虚函数的声明顺序与签名；
   - 新增非破坏性能力时，只允许在接口类定义**末尾**追加带默认实现的虚函数，并递增 `OURLAND_D3_ABI_MINOR`（插件可通过 `host->hostAbiMinor()` 按需探测宿主次版本）；
   - 仅在发生破坏性接口变更、编译器/ABI 切换或 Qt 主次版本升级时，才递增 `OURLAND_D3_ABI_MAJOR` 并将 `Minor` 归零。
3. **兼容判定与管理页可见性**：
   - **同 `Major` 且 插件 `Minor <= 宿主 Minor`**：完全兼容，老插件免重编直接加载运行；
   - **同 `Major` 且 插件 `Minor > 宿主 Minor`**：宿主版本过旧，禁止实例化并在管理页展示「需升级主程序」徽章与升级指引；
   - **不同 `Major`**：主版本不兼容，禁止实例化并在管理页展示「ABI 不兼容」徽章与版本差异说明；
   - `plugin.json` 中的 `d3.abiVersion` 为**可选字段**（推荐写 `"4.0"`）；无论清单声明不兼容还是 DLL 运行时 `ourland_d3_abi_version()` 探测不兼容，宿主均**绝不调用 `create()`**（清单预检不兼容时连 `LoadLibrary` 也不调用），同时在管理页正常显示卡片、锁定启用/预览/设置按钮并保留「卸载」入口。

## D3 ABI 4.1 扩展（主题与语言实时同步）

从 D3 ABI **4.1**（编码 `4001`）起，在严格保持与 4.0 插件向后兼容的前提下（仅在接口类末尾追加带默认实现的虚函数），新增以下宿主/插件双语与主题联动接口：

- **宿主接口 `INativePluginHost`（末尾追加）**：
  - `virtual QString languageCode() const`：返回宿主当前界面语言码（`"zh-CN"` 或 `"en-US"`）。
- **插件接口 `INativePlugin`（末尾追加）**：
  - `virtual void onLanguageChanged(const QString &languageCode)`：宿主设置页切换语言时实时广播（宿主仅对 `pluginAbiMinor >= 1` 的插件调用，确保 4.0 老插件免重编零崩溃）。
  - `virtual void onThemeChanged(bool darkTheme, const QColor &accentColor)`：宿主切换深浅主题或配色导致主题变化时实时广播。
- **D2 独立进程插件通知**：
  - `initialize` 握手消息新增 `host: { language, darkTheme, accentColor }` 字段，并注入 `OURLAND_HOST_LANGUAGE` / `OURLAND_HOST_DARK_THEME` / `OURLAND_HOST_ACCENT_COLOR` 环境变量。
  - 运行时宿主语言或主题变化时，推送 JSON-RPC 通知 `host.languageChanged` 与 `host.themeChanged`。
- **插件清单可选英文字段**：
  - `plugin.json` 支持可选字段 `name_en` 与 `description_en`；宿主在英文界面下优先显示，缺失时自动回退 `name` / `description`。
