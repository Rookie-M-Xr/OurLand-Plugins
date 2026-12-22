# OurLand C++17 新插件项目模板

复制本目录即可创建一个独立、可打包导入 OurLand 的 C++17 D2 插件工程。

## 快速构建

```powershell
# 1. 复制模板到你的工作目录，并修改 CMakeLists.txt 中的 PLUGIN_ID / PLUGIN_NAME / PLUGIN_AUTHOR
#    PLUGIN_NAME 最多 16 个字符（插件管理卡片标题单行显示，超出会被宿主拒绝加载）
cmake -S . -B build -G "MinGW Makefiles" -DOURLAND_SDK_INCLUDE_DIR="D:\PrivateProject\OurLand-Plugins\include"
cmake --build build -j

# 2. 产物自动整理到 build/dist/（含 plugin.json 与 .exe），用工具校验并打包：
powershell -File "D:\PrivateProject\OurLand-Plugins\tools\check_plugin.ps1" -PluginDir "build\dist"
powershell -File "D:\PrivateProject\OurLand-Plugins\tools\package_plugin.ps1" -PluginDir "build\dist" -OutZip "my-ourland-plugin.zip"
```
