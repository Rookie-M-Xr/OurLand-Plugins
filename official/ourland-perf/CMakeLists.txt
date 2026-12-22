cmake_minimum_required(VERSION 3.20)
project(ourland-perf LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_library(ourland-perf SHARED
    src/SystemMetrics.h
    src/SystemMetrics.cpp
    src/DeviceBattery.h
    src/DeviceBattery.cpp
    src/DeviceBatteryHid.h
    src/DeviceBatteryHid.cpp
    src/main.cpp
)

set_target_properties(ourland-perf PROPERTIES
    PREFIX ""
    OUTPUT_NAME "ourland-perf"
)

target_compile_definitions(ourland-perf PRIVATE
    OURLAND_D3_PLUGIN_BUILD
)

target_include_directories(ourland-perf PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk/include"
)

target_link_libraries(ourland-perf PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)

if(WIN32)
    target_link_libraries(ourland-perf PRIVATE
        pdh
        iphlpapi
        psapi
        version
        setupapi
        hid
        cfgmgr32
        winmm
        ole32
        uuid
        runtimeobject
        windowsapp
    )
    if(MINGW)
        target_link_options(ourland-perf PRIVATE -static-libgcc -static-libstdc++)
    endif()
endif()
