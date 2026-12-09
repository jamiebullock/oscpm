/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#include <doctest/doctest.h>

#ifdef _WIN32
#include <windows.h>
#else
// The macros <windows.h> defines when NOMINMAX is not defined.
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

#include <oscpm/oscpm.h>

TEST_CASE("the headers compile and match where min and max are function-like macros")
{
    CHECK(oscpm::match("/{ab,c}*", "/abc"));
    oscpm::AddressSpace<int> space;
    REQUIRE(space.add(oscpm::Address("/abc"), 1));
    CHECK(space.visit("/a*", [](std::string_view, int&) { }).matched == 1);
}
