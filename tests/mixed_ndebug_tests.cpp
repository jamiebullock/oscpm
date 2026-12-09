/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#include "mixed_ndebug.h"

#include <doctest/doctest.h>

#include <cstddef>

TEST_CASE("a space visited from files with and without NDEBUG still visits and adds")
{
    oscpm::AddressSpace<int, false> space;
    REQUIRE(space.add(oscpm::Address("/a/b"), 1));

    std::size_t numMatches = 0;
    space.visit("/a/*", [&](std::string_view, int&)
        { ++numMatches; });
    CHECK(numMatches == 1);
    CHECK(countMatchesWithNdebug(space, "/a/*") == 1);

    CHECK(space.add(oscpm::Address("/a/c"), 2));
    CHECK(countMatchesWithNdebug(space, "/a/*") == 2);
}
