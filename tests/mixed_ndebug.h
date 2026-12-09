/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#pragma once

#include <oscpm/address_space.h>

#include <cstddef>
#include <string_view>

/// Visits `pattern` in `space` and returns the number of matches, from a file
/// compiled with `NDEBUG` defined.
std::size_t countMatchesWithNdebug(oscpm::AddressSpace<int, false>& space, std::string_view pattern);
