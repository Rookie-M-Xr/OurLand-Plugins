# OurLand 插件开发完整规范

本文档基于 OurLand 主体软件真实实现编写，所有字段名、上限值、安全策略与渲染原语均与宿主代码保持 100% 一致。

---

## 1. 运行模式选型（D1 / D2 / D3）

| 维度 | D1 声明式（`"runtime": "d1"`） | D2 独立进程（`"runtime": "d2"`） |
| :--- | :--- | :--- |
| 实现方式 | 仅 `plugin.json` | `plugin.json` + 可执行文件（C++/Rust/Go 等任意语言） |
| 授权弹窗 | 无需二进制授权弹窗 | 首次启用及二进制 SHA-256 变更时弹出授权确认窗 |
| 网络请求 | 由宿主 `PluginD1Runner` 代发（HTTPS + 域名白名单 + 防 SSRF） | 由插件进程自行决定（需在 `permissionPrompt` 诚实说明） |
| 交互动作 | 仅刷新与静态展示 | 支持按钮 `actionId` 回调与复杂状态机 |
| 空闲资源 | 仅定时器唤醒 | 超过 `d2.idleTimeoutSec`（默认 60 秒）自动优雅退出，零常驻内存 |

---

## 2. 插件目录与部署规则

- **用户安装目录**：OurLand 导入的第三方插件原子安装于用户数据目录的 `plugins/<plugin-id>/`。
- **官方默认插件目录**：`<OurLand.exe 所在目录>/plugins-official/`，当前包含置物架（`ourland.official.shelf`）、设备性能看板（`ourland.official.perf`）与番茄钟（`ourland.official.pomodoro`）。三者均已拆离宿主，作为独立源码的 D3 原生动态库插件（`ourland-pomodoro.dll` / `ourland-perf.dll` / `ourland-shelf.dll`，D3 ABI v4）在 [OurLand-Plugins](https://github.com/Rookie-M-Xr/OurLand-Plugins) 仓库 `official/` 目录维护；原有宿主内部 `nativeBridge` 桥接已废弃移除。
- **ZIP 导入安全约束（对应 `PluginImporter.h`）**：
  - 压缩包上限 **32 MiB**，解压总体积上限 **64 MiB**，文件数上限 **500**；
  - 禁止加密 ZIP、禁止符号链接、禁止绝对路径/盘符/`..` 穿越（Zip Slip）；
  - 允许根目录直接包含 `plugin.json`，或单层子目录包含 `plugin.json`。
- **插件管理页**：每张插件卡片左侧为插件名与信息区（介绍、版本号、发行时间、发行人），右侧上方为启用开关，下方为操作按钮（设置、预览、撤销授权、卸载）。
  - **卸载**：任意插件（包括官方默认插件与内置示例插件）都可以卸载。卸载会二次确认，然后停用插件、停止运行（含强制结束 D2 子进程）、清理配置与已保存密钥并删除插件目录。已卸载的官方/示例插件不会在重启后自动恢复，可通过「导入文件夹」或「导入 .zip」重新安装。
  - **撤销授权**：已授权的第三方 D2 独立进程与 D3 原生动态库插件卡片上提供「撤销授权」按钮，点击后停用并卸载插件、清除运行授权，下次启用时需重新确认权限。

---

## 3. 四种详情展示类型（`detailKind`）

| `detailKind` 取值 | 对应宿主枚举 | 展示位置与适用场景 |
| :--- | :--- | :--- |
| `"service"` | `HeadlessService` | 无卡片界面，专注向灵动岛胶囊推送 `capsuleToast`（临时提醒）或 `capsuleSlot`（常驻状态） |
| `"card"`（默认） | `MediumCard` | 展开大卡内的中型卡片视图，支持交互按钮、进度条、迷你折线与声明式画布 |
| `"window"` | `StandaloneWindow` | 宿主托管的独立置顶/标准窗口，适合信息密度较高的工具面板 |
| `"fullCard"`（别名 `full_card` / `page`） | `FullCardPage` | 接管展开大卡完整内容区，支持水平/竖向自适应、`Esc` 返回主视图（如官方置物架、性能看板）。展开大卡顶部标题栏左侧提供「首页」返回按钮；内容区滚动到顶部或底部边界后，继续滚动滚轮会切换展开页 |

---

## 4. `plugin.json` 清单规范（完整字段参考）

- **单文件大小上限**：`64 KiB`（`kPluginMaxMessageBytes`）。
- **必填字段**：
  - `id`：正则 `^[a-z0-9][a-z0-9._-]{1,63}$`，不含 `..`；
  - `name`：非空显示名，**最多 16 个 Unicode 字符**。插件管理卡片标题单行显示、不换行，超过 16 个字符时宿主拒绝加载并提示「插件 name 超过 16 个字符」；
  - `runtime`：`"d1"`、`"d2"` 或 `"d3"`（原生动态库 `.dll`）；
  - `apiVersion`：整数，当前必须为 `1`（对应宿主 `kPluginApiVersion`）。
- **推荐/扩展字段**：
  - `version`（SemVer，默认 `"0.1.0"`）、`author`（发行人，显示在插件管理卡片元信息行）、`description`、`icon`（安全相对 PNG 路径）、`license`、`repository`、`homepage`；
  - `releaseDate`（可选）：发行时间，必须是严格的 `yyyy-MM-dd` 格式（如 `"2026-12-22"`），显示在插件管理卡片的元信息行。留空或格式不符时宿主忽略该字段，不影响插件加载；`tools/check_plugin.*` 会对非空但格式不符的 `releaseDate` 报错提示；
  - `abiVersion`（如 `"1.0.0"`）、`minAbiMinor`、`maxAbiMinor`（SDK 与校验工具支持，供精确 ABI 兼容声明）；
  - `minHostVersion`（如 `"1.2.2"`，宿主启动解析时强制比对）；
  - `detailKind`、`extensionPoints`（如 `["card","capsuleToast","capsuleSlot"]`）、`permissions`；
  - `settings`：声明式配置项数组，支持 `string` / `number` / `boolean` / `select` / `secret`。`select` 的 `options` 数组每一项既可以是纯字符串（显示文本与保存值相同），也可以是 `{ "label": "显示文本", "value": "保存值" }` 对象；下拉框显示 `label`，保存时写入 `value`。
- **D3 专属字段（`d3` 对象，适用于 `runtime: "d3"`）**：
  - `entry`：插件目录内合法相对 `.dll` 路径（如 `"ourland-pomodoro.dll"`）；
  - `abiVersion`（可选，推荐填写 `"4.0"`）：D3 原生 ABI 版本，支持 `"Major.Minor"` 字符串（如 `"4.0"`）、旧单整数（如 `4` 视为 `4.0`）或编码整数（如 `4000` 视为 `4.0`）。省略时由动态库导出的 `ourland_d3_abi_version()` 运行时权威决定；即使不兼容，宿主也不再静默丢弃该插件，而是在「插件」管理页展示不兼容状态卡片（禁用启用开关/预览/设置，保留卸载能力）并阻止 `LoadLibrary`/`create()`。
  - `permissionPrompt`（可选，最多 300 字）：第三方 D3 插件首次加载或 SHA-256 变化时展示在高风险授权弹窗中的补充说明。
  - **导出 C 符号要求**：须实现 `sdk/include/ourland/NativePluginInterface.h` 定义的 `ourland_d3_abi_version()`、`ourland_d3_qt_version()`（需与宿主 Qt 主次版本一致）、`ourland_d3_create_plugin()`、`ourland_d3_destroy_plugin()`。
- **D2 专属字段（`d2` 对象）**：
  - `executable`：插件目录内合法相对路径（如 `"my-plugin.exe"`）；
  - `args`：启动参数字符串数组；
  - `permissionPrompt`：开发者自定义授权确认文案（最多 300 字），首次启用时展示在弹窗正文；
  - `handshakeTimeoutMs`（默认 `5000`）、`requestTimeoutMs`（默认 `8000`）、`idleTimeoutSec`（单位秒，默认 `60`，宿主限制在 5～600 秒之间）。

---

## 5. 凭据与隐私安全规范

- 在 `settings` 中将敏感配置（API Token、密钥等）的 `type` 设为 `"secret"`：
  - 宿主通过 `PluginSecretStore` 将其加密存入 **Windows 凭据管理器**（目标名格式 `OurLand/plugin/<id>/<key>`）；
  - 明文绝不落盘到 OurLand 配置文件或日志；
  - 卸载插件时宿主会自动清理该插件名下的全部凭据。
- **开发者禁令**：插件拿到 `settings` 中的 secret 后，**严禁**将其打印到 `stderr`、写入明文日志或回传进 `publish.data` / `publish.ui`。

---

## 6. D1 网络安全、系统代理与 TUN Fake-IP 规则

若开发 D1 插件，宿主 `PluginD1Runner` 与 `PluginSecurity` 强制执行以下策略：
1. 仅允许 `https://`，禁止直接请求 IP 字面量；目标主机必须命中 `d1.allowedDomains` 白名单（重定向最多 3 跳且每一跳均复检）。
2. 自动适配系统代理及环境变量 `HTTPS_PROXY` / `HTTP_PROXY` / `ALL_PROXY` / `NO_PROXY`。
3. **TUN Fake-IP 兼容**：当白名单公网域名经本机代理（Clash/Mihomo/sing-box）解析为 `198.18.0.0/15` 时放行；但严格禁止字面量 IP 请求该网段，并继续拦截 `10/8`、`172.16/12`、`192.168/16`、`127/8`、`169.254/16`、`100.64/10`、`::1`、`fc00::/7`、`fe80::/10` 防 SSRF。

---

## 7. 声明式 UI Schema 与 2D Canvas 规范

宿主 `PluginUiSchema` 与 `PluginUiRenderer` 在主线程采用双层离屏缓存安全渲染，插件无需引入任何 GUI 库：

- **硬上限（超限将被宿主拒绝渲染）**：
  - 单条 UI 载荷 `<= 64 KiB`；组件节点 `<= 128`；嵌套深度 `<= 12`；
  - 单个 `canvas` 图元 `<= 256`；SVG `path` 指令 `<= 128`（仅支持 `M/L/H/V/Q/C/A/Z` 及其小写相对指令）；渐变色标 `<= 8`；
  - 本地 PNG 图标/图片单张宽高 `<= 512×512`，单插件累计 PNG 体积 `<= 512 KiB`；坐标绝对值 `<= 100000`。
- **内置组件（13 种）**：`col`、`row`、`stack`、`text`、`badge`、`button`、`icon`、`progress`、`ring`、`sparkline`、`divider`、`spacer`、`canvas`。
- **Canvas 矢量图元（12 种）**：`rect`、`roundRect`、`circle`、`ellipse`、`line`、`polyline`、`arc`、`path`、`text`、`icon`、`image`、`group`。
- **语义化主题色**：推荐使用 `fg`、`muted`、`accent`、`surface`、`surfaceAlt`、`border`、`success`、`warning`、`danger`、`info`，自动适配明暗主题。

---

## 8. 插件独立配置文件与统一日志入口

### 8.1 每插件独立配置文件

OurLand 采用两层配置存储，避免多个插件的设置混写在一个大文件中：

- **全局插件注册表**（`<configDir>/plugins.json`，`schemaVersion: 2`）：仅记录宿主级元数据（`enabled`、`order`、`autoDisabled`、`approvedSha256` 等）；
- **插件独立配置文件**（`<configDir>/plugins/<safePluginId>.json`）：每个插件保存自己的公开设置，例如 `ourland.official.perf.json`：
  ```json
  {
    "schemaVersion": 1,
    "pluginId": "ourland.official.perf",
    "settings": {
      "showBattery": true
    }
  }
  ```
- **旧配置自动无感迁移**：启动时若旧版 `plugins.json` 仍带有某插件的 `settings` 且对应独立文件尚不存在，宿主会自动迁移写入独立文件；已存在独立文件时以独立文件为准。
- **敏感凭据隔离**：`type: "secret"` 字段绝不写入配置文件，统一保存在 Windows 凭据管理器中。

### 8.2 插件日志统一写入软件主体日志

所有类型插件的日志均统一写入 OurLand 主体日志（`%LOCALAPPDATA%\OurLand\logs\OurLand-YYYYMMDD.log`），采用统一等宽级别格式 `YYYY-MM-DD HH:MM:SS.mmm [DEBUG]/[INFO ]/[WARN ]/[ERROR] [Plugin:<pluginId>] ...`，并自动遵循用户在「管理 → 设置 → 日志」中配置的自动清理周期（默认 30 天）：

- **D3 原生插件（ABI v4）**：
  - 通过 `host->log(OurLandNative::NativeLogLevel::Debug | Info | Warn | Error, message)` 写入主体日志；
  - 通过 `host->configFilePath()` 获取当前插件的独立配置文件绝对路径；
  - 请仅记录关键生命周期与异常/告警事件，严禁在高频采样或动画定时器中刷屏输出。
- **D2 子进程插件（JSON-RPC）**：
  - 握手消息 `initialize` 中附带 `"configFilePath"` 字段，同时子进程环境变量 `OURLAND_PLUGIN_CONFIG_FILE` 也会注入该路径；
  - 通过 stdout 输出单行 JSON：`{"type":"log","level":"debug|info|warn|error","message":"..."}` 即可写入主体日志；
  - 直接写往 `stderr` 的内容也会由宿主按行转发并标记 `[stderr]` 记录为 `[WARN ]`。
- **D1 声明式插件**：
  - 由宿主 `PluginD1Runner` 自动将请求失败、限流退避（HTTP 429/403）、URL/IP 拦截及 304 缓存复用记录到主体日志，插件无需额外声明。
