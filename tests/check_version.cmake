# Part of oscpm
#
# SPDX-FileCopyrightText: 2026 Jamie Bullock
# SPDX-License-Identifier: Zlib

# Runs cmake/CheckVersion.cmake, given as SCRIPT, against VERSION and
# CHANGELOG.md files written under WORK_DIR, and fails unless it passes and
# fails where it should.

function(expect outcome description version heading release)
    set(root "${WORK_DIR}/case")
    file(REMOVE_RECURSE "${root}")
    file(MAKE_DIRECTORY "${root}")
    file(WRITE "${root}/VERSION" "${version}")
    file(WRITE "${root}/CHANGELOG.md" "# Changelog\n\n${heading}\n\n### Fixed\n\n- Fix a thing\n")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" "-DROOT=${root}" "-DRELEASE=${release}" -P "${SCRIPT}"
        RESULT_VARIABLE result
        OUTPUT_QUIET
        ERROR_QUIET
    )
    if(outcome STREQUAL "pass" AND NOT result EQUAL 0)
        message(SEND_ERROR "The check fails ${description}")
    elseif(outcome STREQUAL "fail" AND result EQUAL 0)
        message(SEND_ERROR "The check passes ${description}")
    endif()
endfunction()

expect(pass "when VERSION names the newest release" "1.2.3\n" "## [1.2.3] - 2026-01-01" OFF)
expect(pass "when VERSION is ahead of the newest release" "1.3.0\n" "## [1.2.3] - 2026-01-01" OFF)
expect(fail "when VERSION is behind the newest release" "1.2.2\n" "## [1.2.3] - 2026-01-01" OFF)
expect(pass "for a release whose section is in the changelog" "1.2.3\n" "## [1.2.3] - 2026-01-01" ON)
expect(fail "for a release whose number is written differently in the changelog" "1.2.03\n" "## [1.2.3] - 2026-01-01" ON)
expect(fail "for a release with no section in the changelog" "1.3.0\n" "## [1.2.3] - 2026-01-01" ON)
expect(fail "when VERSION has no newline" "1.2.3" "## [1.2.3] - 2026-01-01" OFF)
expect(fail "when VERSION has a second line" "1.2.3\n\n" "## [1.2.3] - 2026-01-01" OFF)
expect(fail "when VERSION is not X.Y.Z" "1.2\n" "## [1.2.3] - 2026-01-01" OFF)
expect(fail "when the changelog has no release heading" "1.2.3\n" "## Unreleased" OFF)
expect(pass "when VERSION ends in a Windows line ending" "1.2.3\r\n" "## [1.2.3] - 2026-01-01" OFF)
expect(pass "when the minor has two digits" "1.10.0\n" "## [1.9.0] - 2026-01-01" OFF)
