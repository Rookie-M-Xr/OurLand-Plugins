cmake_minimum_required(VERSION 3.20)
project(ourland-pomodoro LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_library(ourland-pomodoro SHARED
    src/main.cpp
)

set_target_properties(ourland-pomodoro PROPERTIES
    PREFIX ""
    OUTPUT_NAME "ourland-pomodoro"
)

target_compile_definitions(ourland-pomodoro PRIVATE
    OURLAND_D3_PLUGIN_BUILD
)

target_include_directories(ourland-pomodoro PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk/include"
)

target_link_libraries(ourland-pomodoro PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)

if(WIN32 AND MINGW)
    target_link_options(ourland-pomodoro PRIVATE -static-libgcc -static-libstdc++)
endif()
