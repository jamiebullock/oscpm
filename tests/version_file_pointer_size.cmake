# Part of oscpm
#
# SPDX-FileCopyrightText: 2026 Jamie Bullock
# SPDX-License-Identifier: Zlib

# Fails unless the package version file VERSION_FILE accepts a request for
# VERSION from a project whose pointers are 4 bytes and from one whose
# pointers are 8, as find_package asks it.

string(REPLACE "." ";" versionParts ${VERSION})
list(GET versionParts 0 PACKAGE_FIND_VERSION_MAJOR)
list(GET versionParts 1 PACKAGE_FIND_VERSION_MINOR)
set(PACKAGE_FIND_VERSION ${VERSION})

foreach(pointerSize 4 8)
    set(CMAKE_SIZEOF_VOID_P ${pointerSize})
    unset(PACKAGE_VERSION_UNSUITABLE)
    unset(PACKAGE_VERSION_COMPATIBLE)
    include(${VERSION_FILE})
    if(PACKAGE_VERSION_UNSUITABLE OR NOT PACKAGE_VERSION_COMPATIBLE)
        message(FATAL_ERROR "${VERSION_FILE} refuses a project whose pointers are ${pointerSize} bytes")
    endif()
endforeach()
