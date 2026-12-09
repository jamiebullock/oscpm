/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#pragma once

#include <oscpm/address.h>
#include <oscpm/detail/compiler.h>
#include <oscpm/detail/match.h>
#include <oscpm/detail/validate.h>
#include <oscpm/error.h>
#include <oscpm/expected.h>

#include <cstddef>
#include <cstdlib>
#include <optional>
#include <string_view>

namespace oscpm
{

/// An OSC address pattern that has been checked for validity.
///
/// A Pattern does not own its text. It holds a view of the string it was
/// created from, so that string must stay alive and unmodified for as long
/// as the Pattern is in use. Copying a Pattern copies the view.
///
/// @see Address, match
class Pattern
{
public:
    /// Creates a Pattern from text, or returns the first error found in
    /// the text.
    [[nodiscard]] static constexpr Expected<Pattern, PatternError> parse(std::string_view text OSCPM_LIFETIMEBOUND) noexcept;

    /// Creates a Pattern from text that is known to be valid.
    ///
    /// Invalid text calls `std::abort`, or fails to compile when this is
    /// evaluated in a constant expression. Use `parse` for text that comes
    /// from outside the program.
    constexpr explicit Pattern(std::string_view text OSCPM_LIFETIMEBOUND) noexcept
        : Pattern(text, detail::scanPattern(text))
    {
    }

    /// Returns true if this pattern matches the address.
    [[nodiscard]] constexpr bool matches(const Address& address) const noexcept
    {
        return m_isLiteral ? address.text() == m_text : detail::matchParsed(m_text, address.text());
    }

    /// Returns the text the pattern was created from.
    constexpr std::string_view text() const noexcept
    {
        return m_text;
    }

    /// Returns true if the pattern has no wildcard, class, brace list or
    /// "//".
    ///
    /// A literal pattern matches one address: the one equal to its text.
    constexpr bool isLiteral() const noexcept
    {
        return m_isLiteral;
    }

private:
    struct Validated
    {
    };

    constexpr Pattern(std::string_view text, detail::PatternScan scan) noexcept
        : m_text(text)
        , m_isLiteral(scan.isLiteral)
    {
        if (scan.fault.has_value())
        {
            std::abort();
        }
    }

    constexpr Pattern(Validated, std::string_view text, bool isLiteral) noexcept
        : m_text(text)
        , m_isLiteral(isLiteral)
    {
    }

    std::string_view m_text;
    bool m_isLiteral;
};

constexpr Expected<Pattern, PatternError> Pattern::parse(std::string_view text) noexcept
{
    const detail::PatternScan scan = detail::scanPattern(text);
    if (scan.fault.has_value())
    {
        return *scan.fault;
    }
    return Pattern(Validated { }, text, scan.isLiteral);
}

/// Returns true if `pattern` matches `address`.
///
/// Returns false if either one is malformed.
[[nodiscard]] constexpr bool match(std::string_view pattern, std::string_view address) noexcept
{
    const Expected<Pattern, PatternError> parsedPattern = Pattern::parse(pattern);
    if (!parsedPattern)
    {
        return false;
    }
    const Expected<Address, AddressError> parsedAddress = Address::parse(address);
    return parsedAddress && parsedPattern->matches(*parsedAddress);
}

}
