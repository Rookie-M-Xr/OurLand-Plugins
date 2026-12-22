# OurLand 官方番茄钟插件（`ourland.official.pomodoro`）

OurLand 官方默认插件，已彻底从私有主仓剥离为独立源码的 **D3 原生动态库（`.dll`）插件**，100% 保留原版灵动岛收起态胶囊的液态分体物理弹簧动效与完整点按交互。

## 核心能力

- **原版液态分体胶囊动效**：通过 D3 `INativePlugin` 通用胶囊接管扩展点（`collapsedCapsuleShape` / `paintCollapsedCapsule` / `tickAnimation`），内置 5 组 240Hz 子步进物理弹簧，还原准备态（橙色时钟 +「开始专注」）、运行态（进度圆环 + `mm:ss` + 暂停按钮分体）、暂停态（「继续」展开 + 红色结束方块）及完成态（绿色对勾 +「已专注 Xs」+ 1.6s 自动回准备态）。
- **横竖屏自适应**：完整支持顶/底横屏与左/右竖屏收起态布局。
- **右键快捷控制**：实现 `contextMenuActions` / `onContextMenuAction`，根据空闲 / 准备 / 运行 / 暂停 / 完成状态动态呈现快捷菜单。
- **专注时长声明式设置**：在 OurLand「管理 → 插件 → 番茄钟 → 设置」中调整 `focusMinutes`（1～120 分钟，默认 25 分钟），修改后通过 `onSettingsChanged` 即时生效。

## 独立编译（Windows MinGW + Qt6）

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="D:/cache-QT6/6.11.1/mingw_64"
cmake --build build -j
```

编译产物为 `build/ourland-pomodoro.dll`，与 `plugin.json` 一同放入插件目录即可由 OurLand 加载（要求与宿主 Qt 主次版本一致，且 D3 ABI 版本为 `3`）。
