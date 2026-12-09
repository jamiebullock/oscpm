/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#pragma once

#include <cstddef>
#include <optional>

namespace oscpm
{

/// The maximum length, in bytes, of one part of an address.
constexpr std::size_t kMaxAddressPartLength = 255;

/// The maximum length, in bytes, of a pattern containing a wildcard, class,
/// brace list or "//". A literal pattern has no limit.
constexpr std::size_t kMaxPatternLength = 256;

/// The longest pattern, in bytes, whose matches an AddressSpace caches. A
/// longer pattern is matched again on every call.
constexpr std::size_t kMaxMemoPatternLength = 256;

/// The errors `Pattern::parse` can return.
enum class PatternError
{
    MissingLeadingSlash, ///< no leading '/'
    UnterminatedClass, ///< a '[' with no ']' before the next '/'
    UnterminatedBraces, ///< a '{' with no '}' before the next '/'
    IllegalByte, ///< a null or a byte above 0x7F, which an OSC-string cannot hold
    PatternTooLong ///< a wildcard pattern longer than `kMaxPatternLength`
};

/// The errors `Address::parse` can return.
enum class AddressError
{
    MissingLeadingSlash, ///< no leading '/'
    TrailingSlash, ///< a final '/', including the bare "/"
    EmptyPart, ///< two adjacent slashes
    IllegalByte, ///< a byte outside printable ASCII or one of " #*,?[]{}"
    PartTooLong ///< a part longer than `kMaxAddressPartLength`
};

/// The result of `AddressSpace::visit` and `AddressSpace::dispatch`.
struct MatchResult
{
    std::size_t matched = 0; ///< the number of values visited or called
    std::optional<PatternError> error; ///< set if the pattern was malformed, in which case `matched` is 0
};

/// Returns the enumerator's name as a string literal.
constexpr const char* toString(PatternError error) noexcept
{
    switch (error)
    {
    case PatternError::MissingLeadingSlash:
        return "MissingLeadingSlash";
    case PatternError::UnterminatedClass:
        return "UnterminatedClass";
    case PatternError::UnterminatedBraces:
        return "UnterminatedBraces";
    case PatternError::IllegalByte:
        return "IllegalByte";
    case PatternError::PatternTooLong:
        return "PatternTooLong";
    }
    return "";
}

constexpr const char* toString(AddressError error) noexcept
{
    switch (error)
    {
    case AddressError::MissingLeadingSlash:
        return "MissingLeadingSlash";
    case AddressError::TrailingSlash:
        return "TrailingSlash";
    case AddressError::EmptyPart:
        return "EmptyPart";
    case AddressError::IllegalByte:
        return "IllegalByte";
    case AddressError::PartTooLong:
        return "PartTooLong";
    }
    return "";
}

}
