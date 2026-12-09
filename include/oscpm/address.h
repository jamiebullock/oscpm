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

/// A validated address. Holds a view of the caller's bytes, which must
/// outlive every use of the address and stay unchanged. `AddressSpace::add`
/// copies them, so a space does not need them once `add` has returned.
/// Copying the value copies the view.
class Address
{
public:
    /// Parses `text`, yielding the address or the first fault.
    [[nodiscard]] static constexpr Expected<Address, AddressError> parse(std::string_view text OSCPM_LIFETIMEBOUND) noexcept;

    /// Parses `text`, calling `std::abort` on the first fault. In a constant
    /// expression a fault is a compile error. Use this constructor for text
    /// the program controls, and `parse` for other text.
    constexpr explicit Address(std::string_view text OSCPM_LIFETIMEBOUND) noexcept
        : m_text(text)
    {
        if (detail::validateAddress(text).has_value())
        {
            std::abort();
        }
    }

    /// The bytes this address was parsed from.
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
