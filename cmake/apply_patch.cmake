# Applies the patch PATCH_FILE to the git checkout in the current directory, unless it is already applied:
#
#     cmake -DPATCH_FILE=FILE.patch -P cmake/apply_patch.cmake
#
# FetchContent runs it as the PATCH_COMMAND of a library (see cmake/dependencies.cmake), and may run it again on
# sources that are already patched, e.g. those of CI's cache, where a plain `git apply` would fail.

if(NOT PATCH_FILE)
    message(FATAL_ERROR "PATCH_FILE isn't set")
endif()
# In sources without a repository of their own, such as an unpacked archive, git would find the repository of the game
# above them, skip the paths of the patch as being outside the directory, and report success.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
    message(FATAL_ERROR "${CMAKE_CURRENT_SOURCE_DIR} isn't a git checkout, so ${PATCH_FILE} can't be applied")
endif()
find_package(Git REQUIRED)

# The patch can be taken back only from sources that have it.
execute_process(
    COMMAND "${GIT_EXECUTABLE}" apply --reverse --check "${PATCH_FILE}"
    RESULT_VARIABLE already_applied
    OUTPUT_QUIET ERROR_QUIET
)
if(already_applied EQUAL 0)
    message(STATUS "Already applied: ${PATCH_FILE}")
    return()
endif()

execute_process(COMMAND "${GIT_EXECUTABLE}" apply "${PATCH_FILE}" RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "Can't apply ${PATCH_FILE}. Either it doesn't match the library's version, or the sources have an older "
        "version of the patch: then delete the library's -src and -subbuild directories in _deps of the build "
        "directory. See cmake/patches/README.md."
    )
endif()
message(STATUS "Applied: ${PATCH_FILE}")
