# 番茄钟（`ourland.official.pomodoro`）

OurLand 官方默认插件，已彻底从私有主仓剥离，改造为**完全独立源码、独立进程（D2）**的纯 C++17 插件（零 Qt 依赖，仅依赖本仓库公开的 `OurLand::PluginSDK` 与 C++17 标准库）。

## 功能特点

- **独立进程状态机**：由 `ourland-pomodoro.exe` 独立维护「准备就绪 / 专注中 / 已暂停 / 专注完成」倒计时状态机，通过 `keepAlive` 协议在倒计时活跃期间常驻、空闲后自动退出释放内存。
- **双层声明式倒计时窗口**：点击大卡插件圆点或右键菜单打开可置顶独立窗口，包含动态进度圆环、大字倒计时、±5 分钟快捷微调及开始/暂停/继续/结束按钮。
- **胶囊常驻进度与完成提醒**：专注/暂停期间自动在收起态胶囊显示常驻槽位（`capsuleSlot`），倒计时归零自动推送胶囊完成提醒（`capsuleToast`）。
- **右键动态快捷控制**：通过通用 `contextMenu` 扩展点按当前状态动态注册「开始专注 / 暂停专注 / 继续专注 / 结束专注 / 打开番茄钟」。
- **声明式设置项**：专注时长（1～120 分钟，默认 25 分钟）直接在「管理 → 插件 → 设置」中配置并即时热推送到插件进程。

## 独立编译方式（MinGW / CMake）

在 `OurLand-Plugins` 仓库根目录执行：

```powershell
cmake -S official/ourland-pomodoro -B build-pomodoro -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build-pomodoro -j
```

产物位于 `build-pomodoro/ourland-pomodoro.exe`，默认在 MinGW 下静态链接 `libgcc / libstdc++ / winpthread`，仅依赖 Windows 系统 DLL，可直接与本目录 `plugin.json` 一起打包为 `.zip` 或放入 OurLand 插件目录使用。
