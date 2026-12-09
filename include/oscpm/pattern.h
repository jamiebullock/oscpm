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

/// A validated address pattern. Holds a view of the caller's bytes, which
/// must outlive every use and stay unchanged; copying the value copies the
/// view.
class Pattern
{
public:
    /// Parses `text`, yielding the pattern or the first fault.
    [[nodiscard]] static constexpr Expected<Pattern, PatternError> parse(std::string_view text OSCPM_LIFETIMEBOUND) noexcept;

    /// Parses `text`, calling `std::abort` on the first fault. In a constant
    /// expression a fault is a compile error. Use this constructor for text
    /// the program controls, and `parse` for other text.
    constexpr explicit Pattern(std::string_view text OSCPM_LIFETIMEBOUND) noexcept
        : Pattern(text, detail::scanPattern(text))
    {
    }

    /// Whether this pattern matches `address`.
    [[nodiscard]] constexpr bool matches(const Address& address) const noexcept
    {
        return m_isLiteral ? address.text() == m_text : detail::matchParsed(m_text, address.text());
    }

    /// The bytes this pattern was parsed from.
    constexpr std::string_view text() const noexcept
    {
        return m_text;
    }

    /// Whether the pattern is free of wildcards, classes, brace lists and "//",
    /// so that it matches only the address equal to its text.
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

/// Whether `pattern` matches `address`, and false when either is malformed.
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
