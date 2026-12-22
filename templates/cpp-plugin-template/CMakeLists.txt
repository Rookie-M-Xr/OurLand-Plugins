cmake_minimum_required(VERSION 3.20)

# 1. 修改为你的插件工程名与版本
project(MyOurLandPlugin VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 2. 定位 OurLand Plugin SDK 头文件目录
#    默认假设本模板位于 OurLand-Plugins 仓库内，也支持通过 -DOURLAND_SDK_INCLUDE_DIR=... 指定外部路径
set(OURLAND_SDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../include" CACHE PATH "Path to OurLand-Plugins/include")
if(NOT EXISTS "${OURLAND_SDK_INCLUDE_DIR}/ourland_plugin/plugin_sdk.hpp")
    message(FATAL_ERROR "找不到 ourland_plugin/plugin_sdk.hpp，请通过 -DOURLAND_SDK_INCLUDE_DIR=<路径> 指定 SDK include 目录")
endif()

set(PLUGIN_ID "com.example.my-plugin" CACHE STRING "Unique lowercase plugin id")
set(PLUGIN_NAME "我的第一个 OurLand 插件" CACHE STRING "Display name")
set(PLUGIN_AUTHOR "YourName" CACHE STRING "Plugin author")
set(PLUGIN_EXE_NAME "my-ourland-plugin.exe")

add_executable(my_ourland_plugin src/main.cpp)
set_target_properties(my_ourland_plugin PROPERTIES OUTPUT_NAME "my-ourland-plugin")
target_include_directories(my_ourland_plugin PRIVATE "${OURLAND_SDK_INCLUDE_DIR}")

if(MINGW)
    # 静态链接 MinGW 运行时，确保打包后的 .exe 可在任意 Windows 机器直接运行
    target_link_options(my_ourland_plugin PRIVATE -static -static-libgcc -static-libstdc++)
    target_compile_options(my_ourland_plugin PRIVATE -Wall -Wextra)
endif()

# 3. 构建后自动生成可打包目录 dist/（包含 plugin.json 与可执行文件）
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/plugin.json.in"
    "${CMAKE_CURRENT_BINARY_DIR}/dist/plugin.json"
    @ONLY
)
add_custom_command(TARGET my_ourland_plugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:my_ourland_plugin>"
        "${CMAKE_CURRENT_BINARY_DIR}/dist/${PLUGIN_EXE_NAME}"
    COMMENT "Assembling distributable plugin folder at ${CMAKE_CURRENT_BINARY_DIR}/dist"
)
