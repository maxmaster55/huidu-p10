# Pac-Man for 1-bit LED panels. Host build: core lib, terminal simulator, card
# streamer and tests. The ESP-IDF apps (esp32_card, esp32) are separate projects.
add_library(pacman_core STATIC pacman.c)
target_include_directories(pacman_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(pacman_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(pacman_sim pacman_sim.c)
target_compile_definitions(pacman_sim PRIVATE _POSIX_C_SOURCE=200809L)
target_link_libraries(pacman_sim PRIVATE pacman_core)

add_executable(pacman_card pacman_card.c)
target_compile_definitions(pacman_card PRIVATE _POSIX_C_SOURCE=200809L)
target_link_libraries(pacman_card PRIVATE pacman_core huidu_posix)
target_include_directories(pacman_card PRIVATE ${CMAKE_SOURCE_DIR}/ports/posix)

add_executable(test_marquee test_marquee.c pacman_marquee.c)
target_link_libraries(test_marquee PRIVATE huidu)
target_include_directories(test_marquee PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(HUIDU_BUILD_TESTS)
    add_executable(test_pacman test_pacman.c)
    target_link_libraries(test_pacman PRIVATE pacman_core)
    add_test(NAME test_pacman COMMAND test_pacman)
    add_test(NAME test_marquee COMMAND test_marquee)
endif()
