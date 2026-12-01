/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#pragma once

#include <memory>
#include <string_view>
#include <utility>

namespace oscpm::detail
{

/// A `T` in an allocation of its own, so that moving the box moves a pointer
/// and cannot throw. Copying it copies the `T`.
template <typename T>
class Boxed
{
public:
    explicit Boxed(T&& value)
        : m_value(std::make_unique<T>(std::move(value)))
    {
    }

    Boxed(const Boxed& other)
        : m_value(std::make_unique<T>(*other.m_value))
    {
    }

    Boxed(Boxed&&) noexcept = default;
    Boxed& operator=(Boxed&&) noexcept = default;

    T& operator*() noexcept
    {
        return *m_value;
    }

    const T& operator*() const noexcept
    {
        return *m_value;
    }

private:
    std::unique_ptr<T> m_value;
};

template <typename Visitor>
struct Unboxing
{
    Visitor& visitor;

    template <typename Box>
    void operator()(std::string_view address, Box& box)
    {
        visitor(address, *box);
    }
};

}
