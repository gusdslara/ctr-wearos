cmake_minimum_required(VERSION 3.20)
project(CTR-Native C CXX)
include(CheckCCompilerFlag)

set(CTR_NATIVE_VERSION "0.1.0-beta.8.1")

if(NOT ANDROID)
    if(NOT CMAKE_C_COMPILER_TARGET MATCHES "i.86" AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "i.86")
        set(CMAKE_C_FLAGS "-m32 ${CMAKE_C_FLAGS}")
        set(CMAKE_EXE_LINKER_FLAGS "-m32 ${CMAKE_EXE_LINKER_FLAGS}")
    endif()
endif()

set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE NEVER)

execute_process(
    COMMAND git rev-parse --short=12 HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE CTR_NATIVE_GIT_HASH
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(NOT CTR_NATIVE_GIT_HASH)
    set(CTR_NATIVE_GIT_HASH "unknown")
endif()

execute_process(
    COMMAND git diff --quiet --exit-code
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    RESULT_VARIABLE CTR_NATIVE_GIT_DIRTY
    ERROR_QUIET
)
if(CTR_NATIVE_GIT_DIRTY EQUAL 0)
    set(CTR_NATIVE_BUILD_ID "${CTR_NATIVE_GIT_HASH}")
else()
    set(CTR_NATIVE_BUILD_ID "${CTR_NATIVE_GIT_HASH}-dirty")
endif()

if(NOT ANDROID)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -msse")
endif()
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-error -g")

function(ctr_native_add_label_warning_if_supported target warning flag_check)
    set(saved_required_flags "${CMAKE_REQUIRED_FLAGS}")
    if(CMAKE_C_COMPILER_ID MATCHES "Clang")
        set(CMAKE_REQUIRED_FLAGS "${CMAKE_REQUIRED_FLAGS} -Werror=unknown-warning-option")
    endif()

    check_c_compiler_flag("${warning}" "${flag_check}")
    set(CMAKE_REQUIRED_FLAGS "${saved_required_flags}")

    if(${flag_check})
        target_compile_options(${target} PRIVATE "${warning}")
    endif()
endfunction()

# arm64-v8a keeps the game's 32-bit pointers (docs/MEMORY_MODEL.md, "64-bit builds"): main.c goes through
# tools/ptr32 and becomes libctr_game.so, and libctr_native.so is a small loader for it.
set(CTR_PTR32 OFF)
if(ANDROID AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(CTR_PTR32 ON)
    # Devices with 16 KiB pages.
    add_link_options("LINKER:-z,max-page-size=16384")
endif()

# SDL3
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_RENDER ON CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
set(SDL_SENSOR ON CACHE BOOL "" FORCE)
if(ANDROID)
    set(SDL_DIALOG OFF CACHE BOOL "" FORCE)
else()
    # Desktop: native file picker to import the user's own disc on first run.
    set(SDL_DIALOG ON CACHE BOOL "" FORCE)
endif()
set(SDL_TRAY OFF CACHE BOOL "" FORCE)
set(SDL_POWER ON CACHE BOOL "" FORCE)
set(SDL_VULKAN OFF CACHE BOOL "" FORCE)
if(ANDROID)
    set(SDL_OPENGLES ON CACHE BOOL "" FORCE)
else()
    set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
endif()
set(SDL_OFFSCREEN OFF CACHE BOOL "" FORCE)
set(SDL_SNDIO OFF CACHE BOOL "" FORCE)
set(SDL_SNDIO_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_X11_XSCRNSAVER OFF CACHE BOOL "" FORCE)
set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)
add_subdirectory(externals/SDL)

# CTR Native
if(CTR_PTR32)
    include(cmake/ptr32.cmake)
    ctr_add_ptr32_game()
elseif(ANDROID)
    add_library(ctr_native SHARED main.c platform/native_android.c)
else()
    add_executable(ctr_native main.c platform/gl_updater.c)
endif()
if(NOT CTR_PTR32)
set_target_properties(ctr_native PROPERTIES LINKER_LANGUAGE CXX)
target_include_directories(ctr_native PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_compile_definitions(ctr_native PRIVATE
    CTR_NATIVE
    BUILD=926
    CTR_INTERNAL
    CTR_NATIVE_VERSION=\"${CTR_NATIVE_VERSION}\"
    CTR_NATIVE_BUILD_ID=\"${CTR_NATIVE_BUILD_ID}\"
)
if(CTR_NATIVE_MSVC_FRONTEND)
    target_compile_options(ctr_native PRIVATE
        /W4 #TODO(aalhendi): fix warnings
        /bigobj
        /arch:SSE2
        /wd4152
        /wd4244
        /wd4245
        /wd4310
        /wd5287
    )
else()
    if(NOT ANDROID)
        target_compile_options(ctr_native PRIVATE -msse)
    endif()
    target_compile_options(ctr_native PRIVATE
        -Wenum-conversion
        -Wenum-compare
        -Wswitch-enum
        -Wformat
        -Wparentheses
        -Wno-error
        -Wno-format-security
        -Wno-implicit-function-declaration
        $<$<CONFIG:Release>:-O2>
        $<$<CONFIG:Release>:-g>
    )

    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(ctr_native PRIVATE -Wall -Wextra -Wstrict-aliasing=2)
        ctr_native_add_label_warning_if_supported(ctr_native -Wfree-labels CTR_HAS_WFREE_LABELS)
    elseif(CMAKE_C_COMPILER_ID MATCHES "Clang")
        ctr_native_add_label_warning_if_supported(ctr_native -Wc23-extensions CTR_HAS_WC23_EXTENSIONS)
    endif()
endif()
target_link_libraries(ctr_native SDL3::SDL3)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_link_options(ctr_native PRIVATE -static-libgcc)
endif()
target_link_libraries(ctr_native SDL3::SDL3)
if(ANDROID)
    target_link_libraries(ctr_native log GLESv2 android)
endif()
target_link_options(ctr_native PRIVATE -static-libgcc)
if(WIN32)
    target_link_options(ctr_native PRIVATE -static)
endif()
if(NOT ANDROID AND NOT WIN32 AND NOT APPLE)
    # Find the bundled libSDL3.so next to the executable in release packages.
    set_target_properties(ctr_native PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "\$ORIGIN")
endif()
if(NOT ANDROID)
    # Put the SDL3 shared library next to ctr_native so the build dir already matches a release package.
    set_target_properties(SDL3-shared PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
endif() # NOT CTR_PTR32

# .chd -> raw .bin when importing the player's own disc (libchdr, BSD-3-Clause): on Android in
# the ROM inbox / disc import (chdconv JNI library), on desktop in the first-run importer.
# Built in a function so its cache options do not leak into SDL or the game.
function(ctr_add_libchdr)
    set(CHDR_WANT_TESTS OFF CACHE BOOL "" FORCE)
    set(CHDR_WANT_RAW_DATA_SECTOR ON CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF)
    add_subdirectory(externals/libchdr EXCLUDE_FROM_ALL)
endfunction()
ctr_add_libchdr()
if(NOT ANDROID)
    target_link_libraries(ctr_native chdr-static)
endif()
if(ANDROID)
    add_library(chdconv SHARED android/wear/src/main/cpp/chd_jni.c)
    target_compile_definitions(chdconv PRIVATE CHD_JAVA_CLASS="com/ctrnative/Chd")
    target_link_libraries(chdconv PRIVATE chdr-static)
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(NAME ctr_native_version COMMAND $<TARGET_FILE:ctr_native> --version)
    set_tests_properties(ctr_native_version PROPERTIES PASS_REGULAR_EXPRESSION "^CTR Native ")
    if(NOT ANDROID)
        # First-run disc importer, with synthetic disc images (no game data).
        add_executable(disc_import_test tests/disc_import_test.c)
        target_include_directories(disc_import_test PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/include)
        target_link_libraries(disc_import_test PRIVATE SDL3::SDL3 chdr-static)
        if(NOT WIN32 AND NOT APPLE)
            set_target_properties(disc_import_test PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "\$ORIGIN")
        endif()
        add_test(NAME disc_import COMMAND disc_import_test ${CMAKE_CURRENT_BINARY_DIR}/disc_import_scratch)
        set_tests_properties(disc_import PROPERTIES FIXTURES_REQUIRED disc_import_dir)
        add_test(NAME disc_import_clean COMMAND ${CMAKE_COMMAND} -E rm -rf ${CMAKE_CURRENT_BINARY_DIR}/disc_import_scratch)
        set_tests_properties(disc_import_clean PROPERTIES FIXTURES_SETUP disc_import_dir)
    endif()
endif()
