# ourland-shelf（官方置物架与剪贴板历史 D3 插件）

`ourland.official.shelf` 是 OurLand 官方维护的 **D3 原生动态库（`ourland-shelf.dll`）** 插件，将原内置文件暂存置物架与剪贴板历史完整剥离至独立插件仓。

## 核心功能

- **路径级文件暂存**：拖入任意本地文件或文件夹（支持收起态胶囊直接拖入与展开态切换大卡拖入），零拷贝记录路径于 `%LOCALAPPDATA%\OurLand\shelf.json`，自动兼容历史数据。
- **系统级拖出（`SHDoDragDrop`）**：按住文件磁贴拖拽即可直接以 `COPY | LINK` 方式拖出到外部应用，拖出期间通过 ABI v3 交互锁抑制宿主误收起。
- **分类、搜索与批量管理**：支持自定义分类标签、横向滚动分类栏、搜索弹窗、分类管理弹窗与多选批量分类/移除弹窗。
- **剪贴板历史**：独立监听系统剪贴板变更（`WM_CLIPBOARDUPDATE`），持久化文本与图片至 `%LOCALAPPDATA%\OurLand\clipboard.json`，支持置顶、一键复制、原图预览与删除。

## 构建说明

```powershell
cmake -S official/ourland-shelf -B build-shelf -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build-shelf --config Release -j
```

构建产物 `ourland-shelf.dll` 需与 `plugin.json` 同目录部署。
