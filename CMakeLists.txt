cmake_minimum_required(VERSION 3.10)
project(OpenHV C)

add_application(OpenHV
    src/hv_mac.c
    src/hv_render.c
    src/hv_world.c
    src/hv_map.c
    src/hv_path.c
    src/OpenHV.r
    TYPE "APPL"
    CREATOR "OHVC"
)

target_include_directories(OpenHV PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(OpenHV PRIVATE -O2)
