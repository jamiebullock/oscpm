/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#pragma once

#include <oscpm/detail/compiler.h>
#include <oscpm/detail/validate.h>
#include <oscpm/error.h>
#include <oscpm/expected.h>

#include <cstdlib>
#include <optional>
#include <string_view>

namespace oscpm
{

/// An OSC address that has been checked for validity.
///
/// An Address does not own its text. It holds a view of the string it was
/// created from, so that string must stay alive and unmodified for as long
/// as the Address is in use. Copying an Address copies the view.
///
/// @see Pattern, AddressSpace
class Address
{
public:
    /// Creates an Address from text, or returns the first error found in
    /// the text.
    [[nodiscard]] static constexpr Expected<Address, AddressError> parse(std::string_view text OSCPM_LIFETIMEBOUND) noexcept;

    /// Creates an Address from text that is known to be valid.
    ///
    /// Invalid text calls `std::abort`, or fails to compile when this is
    /// evaluated in a constant expression. Use `parse` for text that comes
    /// from outside the program.
    constexpr explicit Address(std::string_view text OSCPM_LIFETIMEBOUND) noexcept
        : m_text(text)
    {
        if (detail::validateAddress(text).has_value())
        {
            std::abort();
        }
    }

    /// Returns the text the address was created from.
    constexpr std::string_view text() const noexcept
    {
        return m_text;
    }

private:
    struct Validated
    {
    };

    constexpr Address(Validated, std::string_view text) noexcept
        : m_text(text)
    {
    }

    std::string_view m_text;
};

constexpr Expected<Address, AddressError> Address::parse(std::string_view text) noexcept
{
    const std::optional<AddressError> fault = detail::validateAddress(text);
    if (fault.has_value())
    {
        return *fault;
    }
    return Address(Validated { }, text);
}

}
