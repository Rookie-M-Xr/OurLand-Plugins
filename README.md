# OurLand-Plugins

OurLand 官方插件仓库与插件开发规范示例库（适用 OurLand 1.3.0+）。

## 插件目录

| 目录 | 插件 ID | 类型 | 运行时 | 说明 |
| --- | --- | --- | --- | --- |
| `official/ourland-shelf` | `ourland.official.shelf` | `fullCard`（完整卡片页） | 官方默认 | 置物架与剪贴板历史，支持文件拖入暂存、分类与拖出 |
| `official/ourland-perf` | `ourland.official.perf` | `fullCard`（完整卡片页） | 官方默认 | 设备性能看板，实时展示 CPU/内存/GPU/网络与进程趋势 |
| `examples/demo-d1-repo` | `ourland.demo.d1-repo` | `card`（中型卡片） | D1 声明式 | 拉取 GitHub 仓库 Star/Fork，替换歌词列展示卡片 + 胶囊常驻位 |
| `examples/demo-d1-service` | `ourland.demo.d1-service` | `service`（无界面服务） | D1 声明式 | 点击即拉取最新版本号并通过胶囊提醒展示 |
| `examples/demo-d2-clock` | `ourland.demo.d2-clock` | `window`（独立窗口） | D2 独立进程 | C++ 独立进程插件，含自定义确认文案、双层画布、包内 PNG 与胶囊提醒 |

---

## 4 种插件详情类型（`detailKind`）

| `detailKind` | 展示形态 | 典型用途 |
| --- | --- | --- |
| `service` | 无界面服务型 | 点击圆形入口直接触发动作/请求，以胶囊提醒轻量反馈 |
| `card` | 中型卡片型 | 点击后替换大卡中间歌词列（保留封面、播控与音量条），支持返回按钮 / 再次点击 / `Esc` 返回 |
| `window` | 独立窗口型 | 由宿主按声明式 UI 独立绘制无边框圆角窗口，支持拖拽、刷新、置顶与关闭 |
| `fullCard` | 完整卡片页 | 接管整个展开大卡内容区作为完整页面，支持水平与左右贴边竖排布局、`Esc` 或顶部返回按钮退出 |

---

## `plugin.json` 清单规范

```json
{
  "apiVersion": 1,
  "id": "com.example.my-plugin",
  "name": "我的插件",
  "version": "1.0.0",
  "author": "YourName",
  "description": "一句话说明插件用途",
  "icon": "badge.png",
  "runtime": "d1",
  "detailKind": "fullCard",
  "extensionPoints": ["expandedCard", "capsuleSlot", "capsuleToast"],
  "permissions": ["network:api.example.com", "secrets"],
  "settings": [
    { "key": "token", "label": "API Token", "type": "secret" }
  ],
  "d1": {
    "url": "https://api.example.com/status",
    "method": "GET",
    "allowedDomains": ["api.example.com"],
    "refreshIntervalSec": 60,
    "extract": { "status": "data.status" },
    "capsuleSlot": "{{data.status}}",
    "ui": { "type": "column", "children": [] }
  }
}
```

### D2 独立进程插件自定义启用弹窗文案（`permissionPrompt`）

D2 插件首次启用或可执行文件 SHA-256 变更时，宿主会弹出确认框。开发者可在 `d2.permissionPrompt`（或顶层 `permissionPrompt`，上限 300 字）中自定义自然易懂的确认说明：

```json
"d2": {
  "executable": "my-plugin.exe",
  "permissionPrompt": "启用后将运行本地辅助程序，仅用于实时采集与推送数据，不会修改本地文件。",
  "idleTimeoutSec": 30
}
```

---

## 安全与网络规范

- **D1 声明式插件**：仅支持 HTTPS，强制域名白名单（`allowedDomains`），禁止直接请求 IP 字面量与 `.local`/`.internal`/`localhost`。
- **代理与 TUN Fake-IP 兼容**：宿主自动适配系统代理、`HTTPS_PROXY`/`HTTP_PROXY`/`ALL_PROXY`/`NO_PROXY`，并对白名单公网域名解析到 RFC 2544（`198.18.0.0/15`）TUN Fake-IP 放行，同时严格拦截私有内网/回环/链路本地/CGNAT 地址防 SSRF。
- **凭据安全**：类型为 `secret` 的设置项仅存入 Windows 凭据管理器（`OurLand/plugin/<id>/<key>`），不落明文配置与日志。
- **D2 独立进程隔离**：通过 `stdin`/`stdout` JSON-Line 通信，进程受 Windows Job Object 管控，支持按需拉起、空闲回收、超时终止与连续失败自动熔断。

---

## 声明式 UI 与受限画布

宿主使用纯 `QPainter` 离屏缓存渲染，无需 WebView：
- **高频组件**：`column`、`row`、`card`、`text`、`badge`、`metric`、`progress`、`sparkline`、`list`、`button`、`image`（仅包内相对路径 PNG，单图 ≤512×512）、`divider`、`spacer`。
- **受限画布（`canvas`）**：支持 `rect`、`roundRect`、`circle`、`ellipse`、`line`、`polyline`、`polygon`、`arc`、`path`（受限 SVG 指令）、`text`、`image`、`linearGradient`，并支持为图元绑定点击 `action`。

---

## 打包 `.zip` 与本地导入安装

1. 将包含 `plugin.json` 与资源/可执行文件的插件文件夹打包为 `.zip`（根目录直接放 `plugin.json` 或单层子目录均可）。
2. 打开 OurLand「管理」窗口 → 左侧「插件」页 → 点击「导入 .zip」或「导入文件夹」。
3. 导入后默认停用，点击卡片右侧开关启用；支持在管理页与展开大卡圆形入口栏直接拖拽排序。
