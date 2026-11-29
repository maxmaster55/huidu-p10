# Unit tests are driven by docs/vectors/frames.json: the JSON is turned into a
# C header at configure time with CMake's string(JSON) (CMake >= 3.19).
cmake_minimum_required(VERSION 3.19)

set(VEC_JSON ${CMAKE_SOURCE_DIR}/docs/vectors/frames.json)
set(VEC_HDR ${CMAKE_CURRENT_BINARY_DIR}/vectors_gen.h)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${VEC_JSON})

file(READ ${VEC_JSON} _json)
string(JSON _n LENGTH "${_json}" vectors)
math(EXPR _last "${_n} - 1")
set(_out "/* generated from docs/vectors/frames.json - do not edit */\n")
string(APPEND _out "typedef struct { const char *name, *request_hex, *reply_hex; unsigned long local_epoch; } hd_vec_t;\n")
string(APPEND _out "static const hd_vec_t HD_VECS[] = {\n")
foreach(i RANGE ${_last})
    string(JSON _name GET "${_json}" vectors ${i} name)
    string(JSON _req GET "${_json}" vectors ${i} request_hex)
    string(JSON _rep ERROR_VARIABLE _e GET "${_json}" vectors ${i} reply_hex)
    if(_e)
        set(_rep "")
    endif()
    string(JSON _ep ERROR_VARIABLE _e GET "${_json}" vectors ${i} local_epoch)
    if(_e)
        set(_ep 0)
    endif()
    string(APPEND _out "  {\"${_name}\", \"${_req}\", \"${_rep}\", ${_ep}UL},\n")
endforeach()
string(APPEND _out "};\n")
file(WRITE ${VEC_HDR} "${_out}")

# Second vector file: the byte-exact "HI" program and its upload frames.
set(PROG_JSON ${CMAKE_SOURCE_DIR}/docs/vectors/program_hi.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PROG_JSON})
file(READ ${PROG_JSON} _pj)
string(JSON _sf GET "${_pj}" screen_file_hex)
string(JSON _bm GET "${_pj}" page_bitmap_hex)
string(JSON _u0 GET "${_pj}" upload 0 request_hex)
string(JSON _u1 GET "${_pj}" upload 1 request_hex)
string(JSON _u2 GET "${_pj}" upload 2 request_hex)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/program_gen.h
"/* generated from docs/vectors/program_hi.json - do not edit */
#define HD_SCREEN_FILE_HEX \"${_sf}\"
#define HD_PAGE_BITMAP_HEX \"${_bm}\"
#define HD_UP_START_HEX \"${_u0}\"
#define HD_UP_DATA0_HEX \"${_u1}\"
#define HD_UP_END_HEX \"${_u2}\"
")

function(hd_test name)
    add_executable(${name} ${name}.c)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${name} PRIVATE huidu)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

hd_test(test_proto)
hd_test(test_client)
hd_test(test_text)
hd_test(test_unicode)
hd_test(test_layout)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME e2e_udp
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/e2e_udp.py $<TARGET_FILE:hdctl>)
else()
    message(STATUS "python3 not found: e2e_udp test skipped")
endif()

# The ESP32 example's portable layout code, built and run on the host.
add_executable(test_layout_demo test_layout_demo.c ${CMAKE_SOURCE_DIR}/examples/esp32/main/layout_demo.c)
target_include_directories(test_layout_demo PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR}
                           ${CMAKE_SOURCE_DIR}/examples/esp32/main)
target_link_libraries(test_layout_demo PRIVATE huidu)
add_test(NAME test_layout_demo COMMAND test_layout_demo)
