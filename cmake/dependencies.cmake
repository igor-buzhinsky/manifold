# The libraries that CMake downloads, with their versions. CMakeLists.txt includes this file and makes them available.
#
# CI caches the downloaded sources and keys the cache on the hash of this file and of the patches in cmake/patches/, so
# keep here only what decides what is downloaded: any change to this file makes CI download every library again, and
# one to how a library is built belongs in CMakeLists.txt.

include(FetchContent)

# SYSTEM hides warnings coming from third-party headers.
FetchContent_Declare(glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG 1.0.1
    GIT_SHALLOW TRUE
    SYSTEM
)

# SDL3 is patched against an assertion and a wrong device when an audio device is plugged in, with PipeWire or ALSA:
# see cmake/patches/README.md.
FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.16
    GIT_SHALLOW TRUE
    PATCH_COMMAND ${CMAKE_COMMAND} -DPATCH_FILE=${CMAKE_CURRENT_LIST_DIR}/patches/sdl3-audio-handle-reuse.patch
        -P ${CMAKE_CURRENT_LIST_DIR}/apply_patch.cmake
    SYSTEM
)

# stb has no CMake support, so it is only downloaded and exposed as an include directory.
FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 003501f6d7a8668ce8b6d875e34dd97ad0d5d5b5
)

# nlohmann/json reads and writes save files. The release archive has only the headers and the CMake files, which
# is much smaller than the repository.
FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM
)

# Dear ImGui draws the debug overlay. It has no CMake support, so its sources are built in CMakeLists.txt.
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.93.0
    GIT_SHALLOW TRUE
)

# Recast builds navigation meshes from the level geometry, Detour finds paths on them and DetourCrowd moves monsters
# along the paths. Their sources are built in CMakeLists.txt rather than by their own CMake files, which would also add
# their install rules and demo. SOURCE_SUBDIR names a directory without a CMakeLists.txt, so only the sources are
# downloaded.
FetchContent_Declare(recastnavigation
    GIT_REPOSITORY https://github.com/recastnavigation/recastnavigation.git
    GIT_TAG v1.6.0
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR do-not-add
)

# Only downloaded when the tests are built.
FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.17.0
    GIT_SHALLOW TRUE
    SYSTEM
)
