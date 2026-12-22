# 设备性能看板（`ourland.official.perf`）

OurLand 官方 **D3 原生动态库（`.dll`）** 插件（`fullCard` 完整卡片页，D3 ABI v3）。

该插件已从私有主仓彻底剥离，全部采样与自绘交互源码均在本目录中开源维护，通过 `sdk/include/ourland/NativePluginInterface.h` 与宿主对接：

- **独立后台采样线程**：`src/SystemMetrics.h/.cpp` 在独立 `QThread` 中每 1s 通过 Windows PDH / 系统 API 采集 CPU、GPU、内存、磁盘、网络上下行速率与 Top 5 进程占用；插件加载时先预热采样，大卡切出/收起时仅暂停定时器并保留 PDH 句柄与最近快照，再次展开即可立即显示数据。
- **毛玻璃大卡像素级自绘**：实现 `INativePlugin::paintFullCard` 与鼠标/悬停/光标/滚轮接口，完整还原横竖屏双布局、圆环进度、32 点历史折线图、CPU/内存排序切换与进程悬停提示；滚轮到达边界自动透传宿主切页。
- **同卡设备电量监控**：`src/DeviceBattery*.cpp` 采集蓝牙/无线外设电量，在性能看板右侧「进程」下方同卡自绘电量条，电量 ≤10% 时弹出低电量提示；可通过插件「设置」中的 `showBattery` 开关控制（默认开启）。
- **进程默认排序设置**：`defaultSort` 下拉框使用 `{label, value}` 选项，可选「按 CPU 占用」或「按内存占用」。
- **收起态胶囊内联指标**：通过 `collapsedInlineMetrics()` 与插件「设置」中的 `pinCpu` / `pinGpu` / `pinMem` 开关，在闲时收起态胶囊中按需展示 CPU/GPU/内存圆环百分比。

## 本地编译（Windows / MinGW + Qt6）

```powershell
cmake -S official/ourland-perf -B build-ourland-perf -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="D:/cache-QT6/6.11.1/mingw_64"
cmake --build build-ourland-perf -j
```

编译产物为 `ourland-perf.dll`，与本目录的 `plugin.json` 一并放入插件目录即可加载。
