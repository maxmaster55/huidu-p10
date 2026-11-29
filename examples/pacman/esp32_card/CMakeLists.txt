cmake_minimum_required(VERSION 3.16)
# Self-contained: compiles the huidu C library, the ESP-IDF UDP port and the
# Pac-Man core straight from the repo (no component-name dependency on the checkout dir).
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(pacman_card)
