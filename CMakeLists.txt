cmake_minimum_required(VERSION 3.25)

# C is only needed for the generated glad loader.
project(Manifold VERSION 0.5.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(MANIFOLD_BUILD_TESTS "Build the unit tests" ON)

# AddressSanitizer and UndefinedBehaviorSanitizer, which a CI job turns on, for out-of-bounds accesses, uses after
# free, leaks, overflows of signed integers and other undefined behavior. Set before the libraries are added, so that
# they are built with the sanitizers too, as ASan needs for its checks of std::vector and std::string to be reliable.
# Any memory error or undefined behavior stops the program, and a leak makes it exit with 1 when it ends, so that a
# test that runs into one fails.
option(MANIFOLD_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer (GCC or Clang, not MinGW)" OFF)
if(MANIFOLD_SANITIZE)
    if(MINGW OR NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
        message(FATAL_ERROR "MANIFOLD_SANITIZE needs GCC or Clang, and doesn't work with MinGW")
    endif()
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# ThreadSanitizer, which another CI job turns on, for data races between threads: those that build the tiles of
# navigation meshes, and the watchdog of the main loop with the log that it writes. (The thread that plays the sound
# only runs in the game itself, which CI doesn't run.) It can't be combined with AddressSanitizer, so it is an option
# and a build of its own. Set before the libraries are added, like the sanitizers above, so that they are built with it
# too: it only sees the accesses of code built with it. A data race is reported, and makes the program exit with 66
# when it ends, so that a test that runs into one fails.
option(MANIFOLD_SANITIZE_THREADS "Build with ThreadSanitizer (GCC or Clang, not MinGW, not with MANIFOLD_SANITIZE)" OFF)
if(MANIFOLD_SANITIZE_THREADS)
    if(MINGW OR NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
        message(FATAL_ERROR "MANIFOLD_SANITIZE_THREADS needs GCC or Clang, and doesn't work with MinGW")
    endif()
    if(MANIFOLD_SANITIZE)
        message(FATAL_ERROR
            "MANIFOLD_SANITIZE_THREADS can't be combined with MANIFOLD_SANITIZE: use two build directories")
    endif()
    add_compile_options(-fsanitize=thread)
    add_link_options(-fsanitize=thread)
endif()

# Windows builds have debug information in every build type, also in the libraries, for the stacks that the crash
# handler logs, see below where it is moved out of manifold.exe. It doesn't change the code that is generated.
if(MINGW)
    add_compile_options(-g)
endif()

include(cmake/dependencies.cmake)
FetchContent_MakeAvailable(glm)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(SDL3)

# stb has no CMake support, so it is only exposed as an include directory.
FetchContent_MakeAvailable(stb)
add_library(stb INTERFACE)
target_include_directories(stb SYSTEM INTERFACE ${stb_SOURCE_DIR})
# stb_vorbis decodes OGG Vorbis sounds. It is one C file, built here without our warnings; the pushdata API (for
# decoding streams piece by piece) isn't needed.
add_library(stb_vorbis STATIC ${stb_SOURCE_DIR}/stb_vorbis.c)
target_compile_definitions(stb_vorbis PUBLIC STB_VORBIS_NO_PUSHDATA_API)
target_link_libraries(stb_vorbis PUBLIC stb)

FetchContent_MakeAvailable(nlohmann_json)

# Dear ImGui has no CMake support, so its sources, with the backends for SDL3 and OpenGL 3+, are built here.
FetchContent_MakeAvailable(imgui)
add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
)
target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
# The OpenGL backend loads OpenGL functions itself with dlopen, which older glibc has in libdl.
target_link_libraries(imgui PUBLIC SDL3::SDL3 PRIVATE ${CMAKE_DL_LIBS})
# Keeps the game from using names that ImGui is about to remove.
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)

# Recast, Detour and DetourCrowd: navigation meshes and the movement of monsters on them, see src/nav/.
FetchContent_MakeAvailable(recastnavigation)
set(RECAST_DIR ${recastnavigation_SOURCE_DIR})
add_library(recastnavigation STATIC
    ${RECAST_DIR}/Recast/Source/Recast.cpp
    ${RECAST_DIR}/Recast/Source/RecastAlloc.cpp
    ${RECAST_DIR}/Recast/Source/RecastArea.cpp
    ${RECAST_DIR}/Recast/Source/RecastAssert.cpp
    ${RECAST_DIR}/Recast/Source/RecastContour.cpp
    ${RECAST_DIR}/Recast/Source/RecastFilter.cpp
    ${RECAST_DIR}/Recast/Source/RecastLayers.cpp
    ${RECAST_DIR}/Recast/Source/RecastMesh.cpp
    ${RECAST_DIR}/Recast/Source/RecastMeshDetail.cpp
    ${RECAST_DIR}/Recast/Source/RecastRasterization.cpp
    ${RECAST_DIR}/Recast/Source/RecastRegion.cpp
    ${RECAST_DIR}/Detour/Source/DetourAlloc.cpp
    ${RECAST_DIR}/Detour/Source/DetourAssert.cpp
    ${RECAST_DIR}/Detour/Source/DetourCommon.cpp
    ${RECAST_DIR}/Detour/Source/DetourNavMesh.cpp
    ${RECAST_DIR}/Detour/Source/DetourNavMeshBuilder.cpp
    ${RECAST_DIR}/Detour/Source/DetourNavMeshQuery.cpp
    ${RECAST_DIR}/Detour/Source/DetourNode.cpp
    ${RECAST_DIR}/DetourCrowd/Source/DetourCrowd.cpp
    ${RECAST_DIR}/DetourCrowd/Source/DetourLocalBoundary.cpp
    ${RECAST_DIR}/DetourCrowd/Source/DetourObstacleAvoidance.cpp
    ${RECAST_DIR}/DetourCrowd/Source/DetourPathCorridor.cpp
    ${RECAST_DIR}/DetourCrowd/Source/DetourPathQueue.cpp
    ${RECAST_DIR}/DetourCrowd/Source/DetourProximityGrid.cpp
)
target_include_directories(recastnavigation SYSTEM PUBLIC
    ${RECAST_DIR}/Recast/Include ${RECAST_DIR}/Detour/Include ${RECAST_DIR}/DetourCrowd/Include)
# Optimized also in Debug builds, where building the navigation mesh of a room level would otherwise take seconds. Debug
# builds don't optimize, and -O2 here does for Recast only; we don't step through Recast in a debugger.
target_compile_options(recastnavigation PRIVATE $<$<AND:$<CONFIG:Debug>,$<CXX_COMPILER_ID:GNU,Clang>>:-O2>)
# DetourCrowd's proximity grid hashes cells by multiplying their coordinates in int (hashPos2() of
# DetourProximityGrid.cpp), which overflows for places some 60 m from the origin, as on room levels. With -fwrapv, the
# overflow wraps around, as the hash intends, rather than being undefined behavior.
target_compile_options(recastnavigation PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang>:-fwrapv>)

# glad loads OpenGL functions. It is generated code kept in the repo, see external/glad/README.md.
add_library(glad STATIC external/glad/src/gl.c)
target_include_directories(glad SYSTEM PUBLIC external/glad/include)

# Windows builds are made with MinGW-w64, usually cross-compiled on Linux with cmake/mingw-w64.cmake. Linking the C and
# C++ runtimes and winpthreads statically makes executables that need only the DLLs of Windows itself.
if(MINGW)
    add_link_options(-static)
endif()

set(MANIFOLD_WARNINGS $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic>)
# CI turns this on. Unlike CMAKE_COMPILE_WARNING_AS_ERROR, it leaves the third-party libraries alone.
option(MANIFOLD_WARNINGS_AS_ERRORS "Treat compiler warnings in Manifold's own code as errors" OFF)
if(MANIFOLD_WARNINGS_AS_ERRORS)
    list(APPEND MANIFOLD_WARNINGS $<$<CXX_COMPILER_ID:GNU,Clang>:-Werror>)
endif()

# Game logic and everything else that doesn't need a window or OpenGL lives in a library,
# so that tests can link against it.
add_library(manifold_core STATIC
    src/audio/fade.cpp
    src/audio/monster_sounds.cpp
    src/audio/sound.cpp
    src/audio/sound_set.cpp
    src/audio/spell_sounds.cpp
    src/console/console.cpp
    src/console/console_window.cpp
    src/console/game_commands.cpp
    src/data/game_data.cpp
    src/game.cpp
    src/items/equipment.cpp
    src/items/inventory.cpp
    src/items/item_catalog.cpp
    src/items/loot.cpp
    src/level/debug_layout.cpp
    src/level/layout_factory.cpp
    src/level/level.cpp
    src/level/room_layout.cpp
    src/level/texture_kind.cpp
    src/nav/monsters.cpp
    src/nav/nav_mesh.cpp
    src/party/attributes.cpp
    src/party/drowning.cpp
    src/party/fall_damage.cpp
    src/party/monster_attack.cpp
    src/party/party.cpp
    src/party/spells.cpp
    src/party/stamina.cpp
    src/physics/collision.cpp
    src/physics/raycast.cpp
    src/render/camera.cpp
    src/render/lighting.cpp
    src/render/marker.cpp
    src/render/monster_art.cpp
    src/render/shadow_map.cpp
    src/render/stb_image.cpp
    src/render/stb_image_write.cpp
    src/render/texture_image.cpp
    src/render/viewport.cpp
    src/render/water.cpp
    src/render/world_mesh.cpp
    src/save/saved_game.cpp
    src/settings/settings.cpp
    src/sim/movement_sim.cpp
    src/ui/button_list.cpp
    src/ui/crosshair.cpp
    src/ui/damage_flash.cpp
    src/ui/game_menus.cpp
    src/ui/inventory_screen.cpp
    src/ui/item_grid.cpp
    src/ui/item_split_dialog.cpp
    src/ui/menu_screen.cpp
    src/ui/message_hud.cpp
    src/ui/mouse_look.cpp
    src/ui/overlay_mesh.cpp
    src/ui/party_hud.cpp
    src/ui/party_screen.cpp
    src/ui/party_tabs.cpp
    src/ui/rename_dialog.cpp
    src/ui/screen_stack.cpp
    src/ui/spell_hud.cpp
    src/ui/spellbook_screen.cpp
    src/ui/text_field.cpp
    src/ui/ui_style.cpp
    src/util/asset_files.cpp
    src/util/asset_mapping.cpp
    src/util/diagnostics.cpp
    src/util/frame_profile.cpp
    src/util/frame_times.cpp
    src/util/log.cpp
    src/util/message_queue.cpp
    src/util/random.cpp
    src/util/text_file.cpp
    src/util/utf8_path.cpp
    src/util/watchdog.cpp
    src/world/chest.cpp
    src/world/damage.cpp
    src/world/door.cpp
    src/world/geometry.cpp
    src/world/item_pile.cpp
    src/world/monster.cpp
    src/world/monster_sprites.cpp
    src/world/obstacle.cpp
    src/world/player.cpp
    src/world/spatial_grid.cpp
    src/world/torch.cpp
    src/world/world.cpp
)
target_include_directories(manifold_core PUBLIC src)
# Threads build the tiles of navigation meshes in parallel, see src/nav/nav_mesh.hpp.
find_package(Threads REQUIRED)
target_link_libraries(manifold_core PUBLIC glm::glm stb stb_vorbis Threads::Threads
    PRIVATE nlohmann_json::nlohmann_json recastnavigation)
target_compile_options(manifold_core PRIVATE ${MANIFOLD_WARNINGS})

add_executable(manifold
    src/main.cpp
    src/platform/audio.cpp
    src/platform/crash_handler.cpp
    src/platform/terminal_input.cpp
    src/platform/window.cpp
    src/render/ambient_occlusion.cpp
    src/render/gl_util.cpp
    src/render/gpu_timer.cpp
    src/render/image_renderer.cpp
    src/render/overlay_renderer.cpp
    src/render/renderer.cpp
    src/render/screenshot.cpp
    src/ui/debug_overlay.cpp
)
target_link_libraries(manifold PRIVATE manifold_core SDL3::SDL3 glad imgui)
if(WIN32)
    # MiniDumpWriteDump() of the crash handler, see src/platform/crash_handler.hpp.
    target_link_libraries(manifold PRIVATE dbghelp)
endif()
if(MINGW)
    # The crash handler logs stacks as offsets in manifold.exe, which only debug information turns into functions and
    # lines, see DEBUGGING.md. It would make the executable several times larger, so it is moved into manifold.debug
    # next to the executable in the build directory, which isn't part of a copy of the game: keep it for each build
    # that is given to others. The executable names it, so that debuggers find it there.
    # With -p, the tools keep the time of linking in the headers of both files, which they would otherwise set to the
    # time when they run: it is the id of the build that the game logs and scripts/symbolize_log.py compares, see
    # executable_build_id() in src/platform/crash_handler.hpp. `cmake --install --strip` would strip the copy without
    # -p and so give it another id; a plain install copies the file as it is.
    add_custom_command(TARGET manifold POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -p --only-keep-debug $<TARGET_FILE:manifold>
                $<TARGET_FILE_DIR:manifold>/manifold.debug
        COMMAND ${CMAKE_STRIP} -p --strip-debug $<TARGET_FILE:manifold>
        COMMAND ${CMAKE_OBJCOPY} -p --add-gnu-debuglink=$<TARGET_FILE_DIR:manifold>/manifold.debug
                $<TARGET_FILE:manifold>
        COMMENT "Moving the debug information of manifold.exe into manifold.debug"
        VERBATIM)
endif()
# On Windows, the game is a windowed program without a console window: SDL_main.h gives it the WinMain() that this
# needs, and the log goes to a file, see manifold::set_log_file().
set_target_properties(manifold PROPERTIES WIN32_EXECUTABLE ON)
target_compile_options(manifold PRIVATE ${MANIFOLD_WARNINGS})
# Plays levels with random input and checks invariants of the player's movement, see src/sim/movement_sim.hpp. It needs
# no window, and isn't part of a copy of the game.
add_executable(manifold_sim src/sim/sim_main.cpp)
target_link_libraries(manifold_sim PRIVATE manifold_core)
target_compile_options(manifold_sim PRIVATE ${MANIFOLD_WARNINGS})
# The simulation plays with the settings of the game's data files in the source tree.
target_compile_definitions(manifold_sim PRIVATE MANIFOLD_DATA_DIR="${CMAKE_SOURCE_DIR}/data")
# Textures and sounds are read from `assets`, and the game's data such as its items from `data`, next to the executable
# if they are there, as in a copy of the game made by `cmake --install`, and otherwise from the source tree, so that
# the game in the build directory finds them too.
target_compile_definitions(manifold PRIVATE MANIFOLD_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets"
                                            MANIFOLD_DATA_DIR="${CMAKE_SOURCE_DIR}/data")
# The game's own settings are read the same way: `settings.json` next to the executable, or else the one in the source
# tree. The player's settings in the directory of the saves take priority over them.
target_compile_definitions(manifold PRIVATE MANIFOLD_SETTINGS_FILE="${CMAKE_SOURCE_DIR}/settings.json")
# The log starts with the game's version and commit, so that a log in a bug report tells which game wrote it. The
# commit is that of when CMake last configured the build, with "-dirty" if files were changed then; a release is built
# in a new build directory, so its commit is right. Without git, e.g. when built from an archive, it is "unknown".
find_package(Git QUIET)
set(MANIFOLD_COMMIT "unknown")
if(Git_FOUND)
    execute_process(COMMAND ${GIT_EXECUTABLE} describe --always --dirty
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE MANIFOLD_GIT_DESCRIBE OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
        RESULT_VARIABLE MANIFOLD_GIT_RESULT)
    if(MANIFOLD_GIT_RESULT EQUAL 0 AND MANIFOLD_GIT_DESCRIBE)
        set(MANIFOLD_COMMIT "${MANIFOLD_GIT_DESCRIBE}")
    endif()
endif()
target_compile_definitions(manifold PRIVATE MANIFOLD_VERSION="${PROJECT_VERSION}"
                                            MANIFOLD_COMMIT="${MANIFOLD_COMMIT}"
                                            MANIFOLD_BUILD_TYPE="$<CONFIG>")
# `cmake --install build --prefix DIR` makes a copy of the game that runs from anywhere: DIR/manifold and DIR/assets,
# with the game manual, DEBUGGING.md, the game's settings and the licenses of the game and of the libraries built into
# it. Releases are such copies.
# The layout isn't the usual one of /usr/local, so without --prefix the copy goes into the build directory.
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "${CMAKE_BINARY_DIR}/install" CACHE PATH "Where `cmake --install` puts the game" FORCE)
endif()
install(TARGETS manifold RUNTIME DESTINATION .)
install(DIRECTORY assets/ DESTINATION assets)
install(DIRECTORY data/ DESTINATION data)
install(FILES LICENSE GAME_MANUAL.md DEBUGGING.md settings.json DESTINATION .)
install(FILES ${sdl3_SOURCE_DIR}/LICENSE.txt DESTINATION licenses RENAME SDL3.txt)
install(FILES ${glm_SOURCE_DIR}/copying.txt DESTINATION licenses RENAME glm.txt)
install(FILES ${stb_SOURCE_DIR}/LICENSE DESTINATION licenses RENAME stb.txt)
install(FILES ${imgui_SOURCE_DIR}/LICENSE.txt DESTINATION licenses RENAME imgui.txt)
install(FILES ${nlohmann_json_SOURCE_DIR}/LICENSE.MIT DESTINATION licenses RENAME nlohmann_json.txt)
install(FILES external/glad/LICENSE DESTINATION licenses RENAME glad.txt)
install(FILES ${recastnavigation_SOURCE_DIR}/License.txt DESTINATION licenses RENAME recastnavigation.txt)
# A MinGW build has the MinGW-w64 runtime, with winpthreads, linked in, whose license asks for its notice in copies.
# Ubuntu's package of it has the notices of all its parts in one file. (GCC's own runtime libraries need none.)
if(MINGW)
    set(MANIFOLD_MINGW_LICENSE /usr/share/doc/mingw-w64-x86-64-dev/copyright CACHE FILEPATH
        "The license of the MinGW-w64 runtime, which `cmake --install` copies")
    if(EXISTS ${MANIFOLD_MINGW_LICENSE})
        install(FILES ${MANIFOLD_MINGW_LICENSE} DESTINATION licenses RENAME mingw-w64.txt)
    else()
        message(WARNING "${MANIFOLD_MINGW_LICENSE} doesn't exist, so a copy of the game would lack the license of "
                        "the MinGW-w64 runtime: install mingw-w64-x86-64-dev or set MANIFOLD_MINGW_LICENSE")
    endif()
endif()

if(MANIFOLD_BUILD_TESTS)
    enable_testing()
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    add_executable(manifold_tests
        tests/asset_files_test.cpp
        tests/asset_mapping_test.cpp
        tests/button_list_test.cpp
        tests/camera_test.cpp
        tests/chest_test.cpp
        tests/collision_test.cpp
        tests/console_test.cpp
        tests/console_window_test.cpp
        tests/crosshair_test.cpp
        tests/damage_test.cpp
        tests/damage_flash_test.cpp
        tests/door_test.cpp
        tests/drowning_test.cpp
        tests/fade_test.cpp
        tests/fall_damage_test.cpp
        tests/game_commands_test.cpp
        tests/game_test.cpp
        tests/game_water_test.cpp
        tests/inventory_screen_test.cpp
        tests/equipment_test.cpp
        tests/item_split_dialog_test.cpp
        tests/inventory_test.cpp
        tests/item_pile_test.cpp
        tests/item_catalog_test.cpp
        tests/geometry_test.cpp
        tests/debug_layout_test.cpp
        tests/diagnostics_test.cpp
        tests/frame_profile_test.cpp
        tests/frame_times_test.cpp
        tests/game_data_test.cpp
        tests/layout_factory_test.cpp
        tests/level_test.cpp
        tests/lighting_test.cpp
        tests/log_test.cpp
        tests/loot_test.cpp
        tests/marker_test.cpp
        tests/menu_screen_test.cpp
        tests/message_queue_test.cpp
        tests/monster_attack_test.cpp
        tests/monster_sprites_test.cpp
        tests/monsters_test.cpp
        tests/mouse_look_test.cpp
        tests/movement_sim_test.cpp
        tests/nav_mesh_test.cpp
        tests/overlay_mesh_test.cpp
        tests/party_hud_test.cpp
        tests/party_screen_test.cpp
        tests/spell_hud_test.cpp
        tests/spellbook_screen_test.cpp
        tests/attributes_test.cpp
        tests/party_test.cpp
        tests/stamina_test.cpp
        tests/spells_test.cpp
        tests/spell_sounds_test.cpp
        tests/monster_sounds_test.cpp
        tests/random_test.cpp
        tests/rename_dialog_test.cpp
        tests/render_water_test.cpp
        tests/raycast_test.cpp
        tests/text_field_test.cpp
        tests/room_layout_test.cpp
        tests/saved_game_test.cpp
        tests/screen_stack_test.cpp
        tests/settings_test.cpp
        tests/shadow_map_test.cpp
        tests/sound_set_test.cpp
        tests/sound_test.cpp
        tests/spatial_grid_test.cpp
        tests/text_file_test.cpp
        tests/unique_handle_test.cpp
        tests/utf8_path_test.cpp
        tests/texture_image_test.cpp
        tests/torch_test.cpp
        tests/viewport_test.cpp
        tests/watchdog_test.cpp
        tests/world_mesh_test.cpp
        tests/world_test.cpp
    )
    target_link_libraries(manifold_tests PRIVATE manifold_core GTest::gtest_main nlohmann_json::nlohmann_json)
    target_compile_options(manifold_tests PRIVATE ${MANIFOLD_WARNINGS})
    # The sound tests decode a sound of the game, since no OGG encoder is at hand to make one, the asset mapping tests
    # check the game's mapping and its files, and the item tests the game's items.
    target_compile_definitions(manifold_tests PRIVATE MANIFOLD_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets"
                                                      MANIFOLD_DATA_DIR="${CMAKE_SOURCE_DIR}/data")

    include(GoogleTest)
    # A test that runs longer than this fails, so that one that hangs, e.g. in a loop waiting for the player to land,
    # is named at once instead of stopping the whole run.
    set(MANIFOLD_TEST_TIMEOUT 60)
    # The tests are listed by running the test executable. A build for another platform runs it with
    # CMAKE_CROSSCOMPILING_EMULATOR, e.g. Wine for Windows, which cmake/mingw-w64.cmake sets if Wine is installed.
    # Without one, the tests are listed only when ctest runs, which then fails, but the build still works. Wine takes
    # longer than the default 5 s to start the first time, while it sets up its directory.
    if(CMAKE_CROSSCOMPILING AND NOT CMAKE_CROSSCOMPILING_EMULATOR)
        set(MANIFOLD_TEST_DISCOVERY DISCOVERY_MODE PRE_TEST)
    endif()
    set(MANIFOLD_TEST_DISCOVERY ${MANIFOLD_TEST_DISCOVERY} DISCOVERY_TIMEOUT ${MANIFOLD_TEST_TIMEOUT})
    gtest_discover_tests(manifold_tests PROPERTIES TIMEOUT ${MANIFOLD_TEST_TIMEOUT} ${MANIFOLD_TEST_DISCOVERY})
    # Random choices must be the same on every platform, see cmake/check_random.cmake.
    add_test(NAME PortableRandomChoices COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
             -P ${CMAKE_SOURCE_DIR}/cmake/check_random.cmake)
    set_tests_properties(PortableRandomChoices PROPERTIES TIMEOUT ${MANIFOLD_TEST_TIMEOUT})
endif()

# Code style: `format` fixes formatting in place, `lint` checks formatting and runs clang-tidy.
file(GLOB_RECURSE MANIFOLD_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/src/*.cpp
    ${CMAKE_SOURCE_DIR}/src/*.hpp
    ${CMAKE_SOURCE_DIR}/tests/*.cpp
    ${CMAKE_SOURCE_DIR}/tests/*.hpp
)
file(GLOB_RECURSE MANIFOLD_TU_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp ${CMAKE_SOURCE_DIR}/tests/*.cpp)

find_program(CLANG_FORMAT_EXE clang-format)
find_program(CLANG_TIDY_EXE clang-tidy)
# Runs clang-tidy on many files at once; it comes with clang-tidy.
find_program(RUN_CLANG_TIDY_EXE NAMES run-clang-tidy run-clang-tidy.py)

if(CLANG_FORMAT_EXE)
    add_custom_target(format
        COMMAND ${CLANG_FORMAT_EXE} -i ${MANIFOLD_SOURCES}
        COMMENT "Formatting sources with clang-format"
        VERBATIM
    )
    add_custom_target(format-check
        COMMAND ${CLANG_FORMAT_EXE} --dry-run --Werror ${MANIFOLD_SOURCES}
        COMMENT "Checking formatting with clang-format"
        VERBATIM
    )
else()
    foreach(target format format-check)
        add_custom_target(${target}
            COMMAND ${CMAKE_COMMAND} -E echo "clang-format not found: sudo apt install clang-format, then re-run cmake -S . -B build"
            COMMAND ${CMAKE_COMMAND} -E false
            VERBATIM
        )
    endforeach()
endif()

if(CLANG_TIDY_EXE AND RUN_CLANG_TIDY_EXE)
    # The file arguments are escaped, anchored regexes on paths in compile_commands.json, which keeps out
    # dependencies. Only files in the database are linted: tests only when MANIFOLD_BUILD_TESTS is on.
    set(LINT_FILE_REGEXES)
    foreach(source ${MANIFOLD_TU_SOURCES})
        string(REGEX REPLACE "([][+.*()^$?|\\{}])" "\\\\\\1" escaped_source "${source}")
        list(APPEND LINT_FILE_REGEXES "^${escaped_source}$")
    endforeach()
    add_custom_target(lint
        COMMAND ${RUN_CLANG_TIDY_EXE} -quiet -clang-tidy-binary ${CLANG_TIDY_EXE} -p ${CMAKE_BINARY_DIR}
            ${LINT_FILE_REGEXES}
        COMMENT "Running clang-tidy on all cores"
        VERBATIM
    )
else()
    add_custom_target(lint
        COMMAND ${CMAKE_COMMAND} -E echo "clang-tidy or run-clang-tidy not found: sudo apt install clang-tidy, then re-run cmake -S . -B build"
        COMMAND ${CMAKE_COMMAND} -E false
        VERBATIM
    )
endif()
add_dependencies(lint format-check)
