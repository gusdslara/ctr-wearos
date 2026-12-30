# Host tool used by ./build-with-rom.sh: checks the player's own disc image and writes ctr-u.bin.
cmake_minimum_required(VERSION 3.20)
project(ctr_disc_prepare C)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CHDR_WANT_TESTS OFF CACHE BOOL "" FORCE)
set(CHDR_WANT_RAW_DATA_SECTOR ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF)
add_subdirectory(../../externals/libchdr ${CMAKE_BINARY_DIR}/libchdr EXCLUDE_FROM_ALL)

add_executable(ctr_disc_prepare ctr_disc_prepare.c)
target_compile_definitions(ctr_disc_prepare PRIVATE _FILE_OFFSET_BITS=64)
target_link_libraries(ctr_disc_prepare PRIVATE chdr-static)
