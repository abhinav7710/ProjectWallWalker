# =====================================================================
#  WallWalker - native build (called by Gradle, you never run this by hand)
#
#  Builds ONE library, libwallwalker.so, from:
#     * wallwalker.c               (the game)
#     * raylib's own source files  (downloaded automatically the first time you sync)
#     * the NDK's android_native_app_glue.c
#
#  Offline? Put a copy of raylib's source next to this file so that
#     app/src/main/cpp/raylib/src/raylib.h   exists, and nothing is downloaded.
# =====================================================================
cmake_minimum_required(VERSION 3.22.1)
project(wallwalker C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# ---- raylib source -------------------------------------------------------
set(RAYLIB_VERSION "5.5" CACHE STRING "raylib release tag to download")
set(RAYLIB_LOCAL "${CMAKE_CURRENT_SOURCE_DIR}/raylib")

if(EXISTS "${RAYLIB_LOCAL}/src/raylib.h")
    set(RAYLIB_SRC "${RAYLIB_LOCAL}/src")
    message(STATUS "WallWalker: using local raylib source in ${RAYLIB_SRC}")
else()
    include(FetchContent)
    FetchContent_Declare(
        raylib_src
        URL "https://github.com/raysan5/raylib/archive/refs/tags/${RAYLIB_VERSION}.tar.gz"
    )
    FetchContent_GetProperties(raylib_src)
    if(NOT raylib_src_POPULATED)
        message(STATUS "WallWalker: downloading raylib ${RAYLIB_VERSION} (first sync only)...")
        FetchContent_Populate(raylib_src)
    endif()
    set(RAYLIB_SRC "${raylib_src_SOURCE_DIR}/src")
endif()

if(NOT EXISTS "${RAYLIB_SRC}/raylib.h")
    message(FATAL_ERROR
        "raylib source not found. Connect to the internet and sync again, or copy raylib's source "
        "into app/src/main/cpp/raylib (so that app/src/main/cpp/raylib/src/raylib.h exists).")
endif()

set(RAYLIB_SOURCES
    ${RAYLIB_SRC}/rcore.c
    ${RAYLIB_SRC}/rshapes.c
    ${RAYLIB_SRC}/rtextures.c
    ${RAYLIB_SRC}/rtext.c
    ${RAYLIB_SRC}/rmodels.c
    ${RAYLIB_SRC}/raudio.c)
if(EXISTS "${RAYLIB_SRC}/utils.c")          # raylib 5.x has utils.c, 6.x merged it into rcore.c
    list(APPEND RAYLIB_SOURCES ${RAYLIB_SRC}/utils.c)
endif()

# ---- Android glue (comes with the NDK) -----------------------------------
set(GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")
if(NOT EXISTS "${GLUE_DIR}/android_native_app_glue.c")
    message(FATAL_ERROR "android_native_app_glue.c not found in the NDK (${GLUE_DIR})")
endif()

# raylib + glue are third party: silence their warnings
set_source_files_properties(${RAYLIB_SOURCES} "${GLUE_DIR}/android_native_app_glue.c"
                            PROPERTIES COMPILE_FLAGS "-w")

add_library(wallwalker SHARED
    wallwalker.c
    ${RAYLIB_SOURCES}
    "${GLUE_DIR}/android_native_app_glue.c")

target_include_directories(wallwalker PRIVATE "${RAYLIB_SRC}" "${GLUE_DIR}")

target_compile_definitions(wallwalker PRIVATE
    PLATFORM_ANDROID
    GRAPHICS_API_OPENGL_ES2)

# always optimise (even in Debug builds) - the maze solver is heavy and -O0 would make big mazes slow to build
target_compile_options(wallwalker PRIVATE -O2)

# -u ANativeActivity_onCreate : keep the glue's entry point (otherwise the linker drops it and the app dies at start)
# --wrap=android_main        : lets wallwalker.c grab the native app object (for the background-music fix + vibration)
# max-page-size=16384        : needed so the library works on Android 15+ devices with 16 KB pages (Play requirement)
target_link_options(wallwalker PRIVATE
    -u ANativeActivity_onCreate
    -Wl,--wrap=android_main
    -Wl,-z,max-page-size=16384
    -Wl,-z,noexecstack)

target_link_libraries(wallwalker PRIVATE log android EGL GLESv2 OpenSLES dl m c)
