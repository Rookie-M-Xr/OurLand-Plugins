cmake_minimum_required(VERSION 3.20)

project(OurLandPluginSDK
    VERSION 1.0.0
    DESCRIPTION "Official Plugin Development SDK, ABI Specification, and Examples for OurLand"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Public header-only SDK target: OurLand::PluginSDK
# Zero Qt / internal host dependencies; usable by any C++17 toolchain.
# ---------------------------------------------------------------------------
add_library(ourland_plugin_sdk INTERFACE)
add_library(OurLand::PluginSDK ALIAS ourland_plugin_sdk)

target_include_directories(ourland_plugin_sdk
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)
target_compile_features(ourland_plugin_sdk INTERFACE cxx_std_17)

if(MINGW)
    # 推荐静态链接 MinGW 运行时，使产物 .exe 可独立打包分发给未安装 MinGW 的用户
    option(OURLAND_PLUGIN_STATIC_MINGW_RUNTIME "Statically link libgcc/libstdc++/winpthread on MinGW" ON)
    if(OURLAND_PLUGIN_STATIC_MINGW_RUNTIME)
        target_link_options(ourland_plugin_sdk INTERFACE -static -static-libgcc -static-libstdc++)
    endif()
endif()

option(OURLAND_BUILD_OFFICIAL "Build official standalone C++17 D2 plugins" ON)
option(OURLAND_BUILD_EXAMPLES "Build the 5 zero-dependency C++17 SDK plugin examples" ON)
option(OURLAND_BUILD_DEMO_D2_CLOCK "Also build legacy demo-d2-clock (requires Qt6 if configured)" OFF)

if(OURLAND_BUILD_OFFICIAL)
    add_subdirectory(official/ourland-pomodoro)
endif()

if(OURLAND_BUILD_EXAMPLES)
    add_subdirectory(examples/01-minimal-plugin)
    add_subdirectory(examples/02-host-service-plugin)
    add_subdirectory(examples/03-extension-register-plugin)
    add_subdirectory(examples/04-lifecycle-plugin)
    add_subdirectory(examples/05-abi-version-check-plugin)
endif()

if(OURLAND_BUILD_DEMO_D2_CLOCK)
    add_subdirectory(examples/demo-d2-clock)
endif()
