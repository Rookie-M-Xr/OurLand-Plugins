cmake_minimum_required(VERSION 3.20)
project(ourland_ex03_extension_register LANGUAGES CXX)

if(NOT TARGET OurLand::PluginSDK)
    # 支持单独配置该示例目录进行独立构建
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    add_library(ourland_plugin_sdk_standalone INTERFACE)
    target_include_directories(ourland_plugin_sdk_standalone INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/../../include")
    if(MINGW)
        target_link_options(ourland_plugin_sdk_standalone INTERFACE -static -static-libgcc -static-libstdc++)
    endif()
    add_library(OurLand::PluginSDK ALIAS ourland_plugin_sdk_standalone)
endif()

add_executable(ourland_ex03_extension_register main.cpp)
set_target_properties(ourland_ex03_extension_register PROPERTIES OUTPUT_NAME "extension-register-plugin")
target_link_libraries(ourland_ex03_extension_register PRIVATE OurLand::PluginSDK)

if(MINGW OR CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ourland_ex03_extension_register PRIVATE -Wall -Wextra -Wpedantic)
endif()
