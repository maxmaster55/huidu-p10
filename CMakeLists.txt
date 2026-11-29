cmake_minimum_required(VERSION 3.16)

set(HD_CORE_SRCS src/hd_proto.c src/hd_text.c src/hd_client.c
    src/hd_utf8.c src/hd_unidata.c src/hd_shape.c src/hd_bidi.c src/hd_render.c
    src/hd_font.c src/hd_font5x7.c
    src/fonts/hd_font_latin8.c src/fonts/hd_font_arabic12.c src/fonts/hd_font_unifont16.c
    src/hd_layout.c)

if(ESP_PLATFORM)
    # ESP-IDF component build
    idf_component_register(
        SRCS ${HD_CORE_SRCS} ports/esp-idf/hd_port_esp.c
        INCLUDE_DIRS include ports/esp-idf
        REQUIRES lwip esp_timer freertos)
    return()
endif()

project(huidu C)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_library(huidu ${HD_CORE_SRCS})
target_include_directories(huidu PUBLIC include)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(huidu PRIVATE -Wall -Wextra -Wpedantic -Wconversion)
endif()

# POSIX port (sockets) + CLI
add_library(huidu_posix STATIC ports/posix/hd_port_posix.c)
target_include_directories(huidu_posix PUBLIC ports/posix)
target_compile_definitions(huidu_posix PRIVATE _POSIX_C_SOURCE=200809L)
target_link_libraries(huidu_posix PUBLIC huidu)

add_executable(hdctl ports/posix/hdctl.c)
target_compile_definitions(hdctl PRIVATE _POSIX_C_SOURCE=200809L)
target_link_libraries(hdctl PRIVATE huidu_posix)

# Offline preview of the text renderer (ASCII art)
add_executable(hdrender ports/posix/hdrender.c)
target_link_libraries(hdrender PRIVATE huidu)

option(HUIDU_BUILD_TESTS "Build tests" ON)
if(HUIDU_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
