# Part of oscpm
#
# SPDX-FileCopyrightText: 2026 Jamie Bullock
# SPDX-License-Identifier: Zlib

# Checks VERSION against the newest release in CHANGELOG.md. VERSION may name
# that release or a later one, the release in development. With -DRELEASE=ON
# it must name that release, as a commit pushed to main must. -DROOT=<dir>
# checks the two files in that directory.

if(NOT DEFINED ROOT)
    get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
endif()

file(READ "${ROOT}/VERSION" contents)
if(NOT contents MATCHES "^([0-9]+\\.[0-9]+\\.[0-9]+)\r?\n$")
    message(FATAL_ERROR "VERSION must hold one line of the form X.Y.Z and nothing else")
endif()
set(version "${CMAKE_MATCH_1}")

file(STRINGS "${ROOT}/CHANGELOG.md" heading REGEX "^## " LIMIT_COUNT 1)
if(NOT heading MATCHES "^## \\[([0-9]+\\.[0-9]+\\.[0-9]+)\\] - ")
    message(FATAL_ERROR "CHANGELOG.md has no release heading of the form '## [X.Y.Z] - YYYY-MM-DD'")
endif()
set(newest "${CMAKE_MATCH_1}")

if(version VERSION_LESS newest)
    message(FATAL_ERROR "VERSION holds ${version}, which is behind ${newest}, the newest release in CHANGELOG.md")
endif()
if(RELEASE AND NOT version VERSION_EQUAL newest)
    message(FATAL_ERROR "VERSION holds ${version} and the newest release in CHANGELOG.md is ${newest}: a release needs its section in the changelog")
endif()
