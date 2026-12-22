cmake_minimum_required(VERSION 3.16)
project(ourland-pomodoro VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(ourland-pomodoro
    src/main.cpp
)

if(TARGET OurLand::PluginSDK)
    target_link_libraries(ourland-pomodoro PRIVATE OurLand::PluginSDK)
else()
    target_include_directories(ourland-pomodoro PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/../../include"
    )
    if(MINGW)
        target_link_options(ourland-pomodoro PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
endif()

if(MSVC)
    target_compile_options(ourland-pomodoro PRIVATE /utf-8 /W4 /permissive-)
else()
    target_compile_options(ourland-pomodoro PRIVATE
        -Wall -Wextra -Wpedantic
        -finput-charset=UTF-8
        -fexec-charset=UTF-8
    )
endif()

set_target_properties(ourland-pomodoro PROPERTIES
    OUTPUT_NAME "ourland-pomodoro"
)
