/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#pragma once

#include <cstddef>
#include <cstdlib>
#include <memory>
#include <type_traits>
#include <utility>
#include <variant>

namespace oscpm
{

namespace detail
{

    template <typename E, bool = std::is_enum_v<E>>
    struct IsScopedEnum : std::false_type
    {
    };

    template <typename E>
    struct IsScopedEnum<E, true> : std::bool_constant<!std::is_convertible_v<E, std::underlying_type_t<E>>>
    {
    };

}

/// Holds either a value or the error that explains why there isn't one.
///
/// This is a subset of C++23's `std::expected` with the same member names.
/// Reading the value of an Expected that contains an error, or the error
/// of one that contains a value, calls `std::abort`.
///
/// @tparam T  the value type
/// @tparam E  the error type: a scoped enum that does not convert to or
///            from `T`
template <typename T, typename E>
class Expected
{
    static_assert(detail::IsScopedEnum<E>::value, "Expected needs an E that is a scoped enumeration");
    static_assert(!std::is_convertible_v<E, T> && !std::is_convertible_v<T, E>, "Expected needs a T and an E that do not convert to each other");

public:
    constexpr Expected(T value)
        : m_storage(std::in_place_index<kValue>, std::move(value))
    {
    }

    constexpr Expected(E error)
        : m_storage(std::in_place_index<kError>, error)
    {
    }

    constexpr bool has_value() const noexcept
    {
        return m_storage.index() == kValue;
    }

    constexpr explicit operator bool() const noexcept
    {
        return has_value();
    }

    constexpr const T& operator*() const&
    {
        requireValue();
        return std::get<kValue>(m_storage);
    }

    constexpr T& operator*() &
    {
        requireValue();
        return std::get<kValue>(m_storage);
    }

    constexpr T&& operator*() &&
    {
        requireValue();
        return std::get<kValue>(std::move(m_storage));
    }

    constexpr const T* operator->() const
    {
        return std::addressof(**this);
    }

    constexpr T* operator->()
    {
        return std::addressof(**this);
    }

    constexpr E error() const
    {
        requireError();
        return std::get<kError>(m_storage);
    }

private:
    static constexpr std::size_t kValue = 0;
    static constexpr std::size_t kError = 1;

    constexpr void requireValue() const noexcept
    {
        if (!has_value())
        {
            std::abort();
        }
    }

    constexpr void requireError() const noexcept
    {
        if (has_value())
        {
            std::abort();
        }
    }

    std::variant<T, E> m_storage;
};

}
