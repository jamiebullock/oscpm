# Part of oscpm
#
# SPDX-FileCopyrightText: 2026 Jamie Bullock
# SPDX-License-Identifier: Zlib

# Makes a git archive of the commit checked out in SOURCE_DIR, unpacks it
# under WORK_DIR and configures it with GENERATOR and CXX_COMPILER. Fails
# unless the archive configures as the version of the commit's most recent v*
# tag, or as 0.0.0 when the commit has none. GIT is the git executable, of
# version 2.35 or later.

set(git "${CMAKE_COMMAND}" -E env --unset=GIT_DIR --unset=GIT_WORK_TREE "${GIT}")

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/source")

execute_process(
    COMMAND ${git} archive --format=tar "--output=${WORK_DIR}/archive.tar" HEAD
    WORKING_DIRECTORY "${SOURCE_DIR}"
    RESULT_VARIABLE result
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "git archive failed: ${result}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar xf "${WORK_DIR}/archive.tar"
    WORKING_DIRECTORY "${WORK_DIR}/source"
    RESULT_VARIABLE result
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Unpacking the archive failed: ${result}")
endif()

set(expected "0.0.0")
execute_process(
    COMMAND ${git} describe --tags --abbrev=0 --match "v[0-9]*"
    WORKING_DIRECTORY "${SOURCE_DIR}"
    OUTPUT_VARIABLE tag
    RESULT_VARIABLE result
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(result EQUAL 0 AND tag MATCHES "([0-9]+\\.[0-9]+\\.[0-9]+)")
    set(expected "${CMAKE_MATCH_1}")
endif()

execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${WORK_DIR}/source" -B "${WORK_DIR}/build" -G "${GENERATOR}"
        "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}" -DBUILD_TESTING=OFF -DOSCPM_BUILD_EXAMPLES=OFF -DOSCPM_CHECK_FORMAT=OFF
    OUTPUT_QUIET
    ERROR_QUIET
    RESULT_VARIABLE result
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Configuring the archive failed: ${result}")
endif()

file(STRINGS "${WORK_DIR}/build/CMakeCache.txt" configured REGEX "^CMAKE_PROJECT_VERSION:")
if(NOT configured MATCHES "=${expected}$")
    message(FATAL_ERROR "The archive configured as \"${configured}\", and the version of the commit is ${expected}")
endif()
