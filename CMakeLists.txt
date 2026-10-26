cmake_minimum_required(VERSION 3.20)
project(sa-cpp VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compiler flags
if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
    add_compile_options(/W4 /permissive- /utf-8)
else()
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
    add_compile_options(-Wall -Wextra -pedantic)
endif()

# Core static library
add_library(sa_core STATIC
    src/rw.cpp
    src/txd.cpp
    src/img.cpp
    src/dat.cpp
    src/col.cpp
    src/surface.cpp
    src/phys.cpp
    src/ifp.cpp
    src/ped.cpp
    src/cj.cpp
    src/vehdata.cpp
    src/suspension.cpp
    src/car.cpp
    src/world.cpp
    src/gl.cpp
    src/stream.cpp
    src/viewer.cpp
    src/game_paths.cpp
    src/timecyc.cpp
    src/weather.cpp
    src/tire_fx.cpp
    src/hudfont.cpp
    src/hud.cpp
    src/vehaudio.cpp
    src/audio.cpp
    src/combat.cpp
    src/water.cpp
    src/fx.cpp
    src/paths.cpp
    src/ped_avoid.cpp
    src/traffic.cpp
    src/police.cpp
    src/population.cpp
    src/vegetation.cpp
    src/gxt.cpp
    src/breakables.cpp
    src/pickups.cpp
    src/climb.cpp
)

target_include_directories(sa_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(sa_core PUBLIC
    opengl32
    gdi32
    user32
    winmm
)

# Main executable
add_executable(sa-cpp
    src/main.cpp
)
target_link_libraries(sa-cpp PRIVATE sa_core)

# Unit test executable
add_executable(sa-tests
    tests/test_main.cpp
)
target_link_libraries(sa-tests PRIVATE sa_core)
