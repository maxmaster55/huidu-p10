cmake_minimum_required(VERSION 3.16)
# The library lives two directories up and is an ESP-IDF component. Its name
# is the repository directory name, so keep this checkout named "huidu-p10"
# (or change REQUIRES in main/CMakeLists.txt).
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/../..)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(huidu_text)
