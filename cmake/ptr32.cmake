# The game with 32-bit pointers on a 64-bit Android ABI. See docs/MEMORY_MODEL.md, "64-bit builds".

set(CTR_PTR32_NDK_VERSION "29.0.14206865")
set(CTR_PTR32_CLANG "" CACHE FILEPATH "clang 21+ (NDK 29) that compiles the game with 32-bit pointers")
option(CTR_PTR32_CHECKED "Abort when a pointer that does not fit reaches the game (tests)" OFF)

function(ctr_add_ptr32_game)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)

    set(clang "${CTR_PTR32_CLANG}")
    if(NOT clang)
        # Next to the NDK that builds everything else: <sdk>/ndk/<version>.
        file(GLOB clang "${CMAKE_ANDROID_NDK}/../${CTR_PTR32_NDK_VERSION}/toolchains/llvm/prebuilt/*/bin/clang${CMAKE_EXECUTABLE_SUFFIX}")
    endif()
    if(NOT clang OR NOT EXISTS "${clang}")
        message(FATAL_ERROR "The ${ANDROID_ABI} build also needs NDK ${CTR_PTR32_NDK_VERSION} "
                            "(sdkmanager \"ndk;${CTR_PTR32_NDK_VERSION}\"), or set CTR_PTR32_CLANG")
    endif()

    file(GLOB_RECURSE sources CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/game/*.[ch]" "${CMAKE_SOURCE_DIR}/include/*.h"
        "${CMAKE_SOURCE_DIR}/platform/*.[ch]" "${CMAKE_SOURCE_DIR}/tools/ptr32/*.py")
    set(object "${CMAKE_CURRENT_BINARY_DIR}/ctr_game_ptr32.o")
    set(checked "")
    if(CTR_PTR32_CHECKED)
        set(checked --checked)
    endif()
    add_custom_command(
        OUTPUT "${object}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/ptr32/ptr32_cc.py"
            --clang "${clang}" --target "${CMAKE_C_COMPILER_TARGET}" --src "${CMAKE_SOURCE_DIR}"
            --work "${CMAKE_CURRENT_BINARY_DIR}/ptr32" --out "${object}" ${checked} --
            "-I${CMAKE_SOURCE_DIR}/externals/SDL/include"
            -DCTR_NATIVE -DBUILD=926 -DCTR_INTERNAL
            "-DCTR_NATIVE_VERSION=\"${CTR_NATIVE_VERSION}\"" "-DCTR_NATIVE_BUILD_ID=\"${CTR_NATIVE_BUILD_ID}\"" -w
        DEPENDS ${sources} "${CMAKE_SOURCE_DIR}/main.c"
        COMMENT "Compiling the game with 32-bit pointers for ${ANDROID_ABI}"
        VERBATIM)

    add_library(ctr_game SHARED "${object}" platform/native_ptr32.c platform/native_android.c)
    target_include_directories(ctr_game PRIVATE "${CMAKE_SOURCE_DIR}/include")
    target_link_options(ctr_game PRIVATE "LINKER:-Bsymbolic" "LINKER:-z,defs")
    target_link_libraries(ctr_game PRIVATE SDL3::SDL3 log GLESv2 android m)

    add_library(ctr_native SHARED platform/native_android64.c platform/native_lowmem.c)
    target_include_directories(ctr_native PRIVATE "${CMAKE_SOURCE_DIR}/include")
    target_link_libraries(ctr_native PRIVATE log)
    add_dependencies(ctr_native ctr_game)
endfunction()
