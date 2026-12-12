# GHR's unit tests (tests/unit/unit_tests.cpp): one plain program, registered with CTest. It links only the pure-logic
# sources it tests, so it needs neither the recompiled game code nor a display.
#
# From the top level: -DKAMITE_BUILD_TESTS=ON, then ctest. On its own (no game code at all):
#   cmake -S tests/unit -B build/unit -G Ninja && ninja -C build/unit && ctest --test-dir build/unit
cmake_minimum_required(VERSION 3.21)
if(NOT PROJECT_NAME)
    project(GhrUnitTests LANGUAGES C CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    enable_testing()
endif()

set(KAMITE_UNIT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
cmake_path(NORMAL_PATH KAMITE_UNIT_ROOT)

# The tar.gz tests need raylib's inflate (sinfl.h), the one GHR's updater uses. In the full build it is already fetched
# (runtime/ps2xRuntime); on its own, only its source is fetched (same release, nothing of it is built).
include(FetchContent)
FetchContent_GetProperties(raylib)
if(NOT raylib_POPULATED AND NOT raylib_SOURCE_DIR)
    FetchContent_Declare(raylib_unit_tests
        GIT_REPOSITORY "https://github.com/raysan5/raylib.git"
        GIT_TAG "5.5"
        SOURCE_SUBDIR "does-not-exist") # source only: no add_subdirectory
    FetchContent_MakeAvailable(raylib_unit_tests)
    set(KAMITE_UNIT_SINFL_DIR "${raylib_unit_tests_SOURCE_DIR}/src/external")
else()
    set(KAMITE_UNIT_SINFL_DIR "${raylib_SOURCE_DIR}/src/external")
endif()

add_executable(ghr_unit_tests
    unit_tests.cpp
    sinfl_impl.c
    "${KAMITE_UNIT_ROOT}/src/kamite/ini_file.cpp"
    "${KAMITE_UNIT_ROOT}/src/kamite/mod_list.cpp"
    "${KAMITE_UNIT_ROOT}/src/kamite/mod_zip.cpp" # the GPU driver packs
    "${KAMITE_UNIT_ROOT}/src/kamite/paths.cpp"
    "${KAMITE_UNIT_ROOT}/src/kamite/portal_file_chooser.cpp"
    "${KAMITE_UNIT_ROOT}/src/kamite/steam_deck.cpp"
    "${KAMITE_UNIT_ROOT}/src/kamite/steam_shortcuts.cpp"
    "${KAMITE_UNIT_ROOT}/src/kamite/update_archive.cpp"
    "${KAMITE_UNIT_ROOT}/runtime/ps2xRuntime/src/lib/ps2_touch_pad.cpp") # its plain logic (Android's touch controls)
target_include_directories(ghr_unit_tests PRIVATE "${KAMITE_UNIT_ROOT}/src" "${CMAKE_CURRENT_LIST_DIR}"
                                                  "${KAMITE_UNIT_ROOT}/runtime/ps2xRuntime/include"
                                                  "${KAMITE_UNIT_ROOT}/runtime/ps2xRuntime/src/lib"
                                                  "${KAMITE_UNIT_ROOT}/runtime/ps2xIOP/include")
target_include_directories(ghr_unit_tests PRIVATE "${KAMITE_UNIT_SINFL_DIR}")
target_compile_definitions(ghr_unit_tests PRIVATE KAMITE_SOURCE_DIR="${KAMITE_UNIT_ROOT}")
if(MSVC)
    target_compile_options(ghr_unit_tests PRIVATE /utf-8 /W3)
else()
    target_compile_options(ghr_unit_tests PRIVATE -Wall -Wextra)
endif()

add_test(NAME ghr_unit_tests COMMAND ghr_unit_tests)

add_executable(vu_draw_stream_test vu_draw_stream_test.cpp)
target_include_directories(vu_draw_stream_test PRIVATE "${KAMITE_UNIT_ROOT}/runtime/ps2xRuntime/include")
add_test(NAME vu_draw_stream COMMAND vu_draw_stream_test)

# The file chooser portal's D-Bus side (src/kamite/portal_file_chooser.cpp, the Flatpak's picker): portal_pick_test asks
# through libdbus-1 as the launcher does, against a fake org.freedesktop.portal.Desktop on a private dbus-daemon
# (portal_bus.py, python3 + jeepney). Skipped (77) without dbus-daemon or jeepney; a failure under
# KAMITE_REQUIRE_ALL_TESTS=1 (the Nix check).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
    # Android's Vulkan warm-up list and handle ownership, using fake handles on the host.
    find_package(Threads REQUIRED)
    add_executable(gs_warm_test gs_warm_test.cpp)
    target_include_directories(gs_warm_test PRIVATE "${KAMITE_UNIT_ROOT}/thirdparty/pcsx2-gs/compat")
    target_link_libraries(gs_warm_test PRIVATE Threads::Threads)
    add_test(NAME gs_warm COMMAND gs_warm_test)

    add_executable(portal_pick_test portal_pick_test.cpp "${KAMITE_UNIT_ROOT}/src/kamite/portal_file_chooser.cpp")
    target_include_directories(portal_pick_test PRIVATE "${KAMITE_UNIT_ROOT}/src")
    target_compile_options(portal_pick_test PRIVATE -Wall -Wextra)
    target_link_libraries(portal_pick_test PRIVATE ${CMAKE_DL_LIBS})
    target_link_libraries(ghr_unit_tests PRIVATE ${CMAKE_DL_LIBS})
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME portal_bus
            COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_LIST_DIR}/portal_bus.py" "$<TARGET_FILE:portal_pick_test>")
    else() # registered all the same: a skip, or a failure where every test must run
        add_test(NAME portal_bus COMMAND portal_pick_test missing-python)
    endif()
    set_tests_properties(portal_bus PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)
endif()
