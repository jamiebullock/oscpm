/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#include "mixed_ndebug.h"

std::size_t countMatchesWithNdebug(oscpm::AddressSpace<int, false>& space, std::string_view pattern)
{
    std::size_t numMatches = 0;
    space.visit(pattern, [&](std::string_view, int&)
        { ++numMatches; });
    return numMatches;
}
