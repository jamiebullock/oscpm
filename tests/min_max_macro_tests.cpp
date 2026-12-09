/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#include <doctest/doctest.h>

#ifdef _WIN32
#include <windows.h>
#else
// The standard headers come first: libstdc++ 14's do not compile under Clang
// once the macros below, which <windows.h> defines without NOMINMAX, exist.
#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

#include <oscpm/oscpm.h>

TEST_CASE("the headers compile and match where min and max are function-like macros")
{
    CHECK(oscpm::match("/{ab,c}*/x", "/abc/x"));
    oscpm::AddressSpace<int> space;
    REQUIRE(space.add(oscpm::Address("/abc"), 1));
    CHECK(space.visit("/a*", [](std::string_view, int&) { }).matched == 1);
}
