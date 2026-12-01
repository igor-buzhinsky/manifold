# Cross-compiles the game for Windows x86_64 on Linux with MinGW-w64, e.g. on Ubuntu 26.04 with the packages
# g++-mingw-w64-x86-64-posix (GCC 13) and, to run the tests, wine and wine64:
#
#   cmake -S . -B build-windows -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
#   cmake --build build-windows
#   ctest --test-dir build-windows --output-on-failure   # runs the tests with Wine
#
# The "posix" variant of the compilers is used, whose C++ library has std::thread and std::mutex. CMakeLists.txt links
# the executables statically, so they need only the DLLs of Windows itself.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(MANIFOLD_MINGW_PREFIX x86_64-w64-mingw32)
set(CMAKE_C_COMPILER ${MANIFOLD_MINGW_PREFIX}-gcc-posix)
set(CMAKE_CXX_COMPILER ${MANIFOLD_MINGW_PREFIX}-g++-posix)
set(CMAKE_RC_COMPILER ${MANIFOLD_MINGW_PREFIX}-windres)

# Libraries and headers come only from MinGW's directory, programs such as clang-format from the system.
set(CMAKE_FIND_ROOT_PATH /usr/${MANIFOLD_MINGW_PREFIX})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Wine runs the Windows executables of the tests, also when CMake lists the tests after building them.
find_program(MANIFOLD_WINE wine)
if(MANIFOLD_WINE)
    set(CMAKE_CROSSCOMPILING_EMULATOR ${MANIFOLD_WINE})
endif()
