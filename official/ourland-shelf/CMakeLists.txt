cmake_minimum_required(VERSION 3.20)
project(ourland-shelf LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_library(ourland-shelf SHARED
    src/FileShelf.h
    src/FileShelf.cpp
    src/ClipboardHistory.h
    src/ClipboardHistory.cpp
    src/ManageCard.h
    src/ManageCard.cpp
    src/ShelfTheme.h
    src/ShelfPopups.h
    src/main.cpp
)

set_target_properties(ourland-shelf PROPERTIES
    PREFIX ""
    OUTPUT_NAME "ourland-shelf"
)

target_compile_definitions(ourland-shelf PRIVATE
    OURLAND_D3_PLUGIN_BUILD
)

target_include_directories(ourland-shelf PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk/include"
)

target_link_libraries(ourland-shelf PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)

if(WIN32)
    target_link_libraries(ourland-shelf PRIVATE
        ole32
        shell32
        shlwapi
        uuid
        dwmapi
        user32
        gdi32
    )
    if(MINGW)
        target_link_options(ourland-shelf PRIVATE -static-libgcc -static-libstdc++)
    endif()
endif()
