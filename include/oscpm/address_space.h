/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#pragma once

#include <oscpm/address.h>
#include <oscpm/detail/boxed.h>
#include <oscpm/detail/dispatch_memo.h>
#include <oscpm/detail/method_table.h>
#include <oscpm/detail/validate.h>
#include <oscpm/error.h>

#include <cassert>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <string_view>
#include <type_traits>
#include <utility>

namespace oscpm
{

constexpr unsigned kDefaultCacheBits = 6;
constexpr std::size_t kDefaultInlineResults = 1024;

/// Maps OSC addresses to values, and finds the values whose addresses match
/// an address pattern.
///
/// Register a value for each address with `add`. Then pass the address
/// pattern of each incoming message to `visit`, which calls a function of
/// yours for every match, or to `dispatch`, which calls the matching values
/// themselves when `T` is callable.
///
/// An AddressSpace allocates only when it is constructed, copied or added
/// to. `remove` moves the values that stay in the space, so it allocates
/// if moving a `T` does.
///
/// With the default template arguments the constructor allocates about
/// 280 kB for the memo on a 64-bit target.
///
/// An AddressSpace is not thread-safe, and that includes its const member
/// functions: `visit` and `dispatch` update internal state even on a const
/// space.
///
/// @tparam T              the type of value to store. It must be
///                        move-constructible, and copyable if the space is
///                        copied
/// @tparam Memo           true to give the space a memo, which caches the
///                        matches of each pattern until the next `add` or
///                        `remove`
/// @tparam CacheBits      the memo has room for `1 << CacheBits` patterns
/// @tparam InlineResults  the largest number of matches the memo stores for
///                        one pattern. A pattern with more matches is
///                        matched again on every call
///
/// @see Address, Pattern, MatchResult
template <typename T, bool Memo = true, unsigned CacheBits = kDefaultCacheBits, std::size_t InlineResults = kDefaultInlineResults>
class AddressSpace
{
    static_assert(std::is_object_v<T> && std::is_move_constructible_v<T>, "AddressSpace needs a T that is an object type and move-constructible");
    static_assert(CacheBits < std::numeric_limits<std::size_t>::digits, "AddressSpace needs a CacheBits smaller than the number of bits in std::size_t");

public:
    /// Creates an empty space.
    AddressSpace() = default;

    /// Adds a value at an address.
    ///
    /// If the address is already registered, the existing value is kept.
    /// The space stores its own copy of the address text.
    ///
    /// If this throws, the space is unchanged.
    ///
    /// @returns true if it added the value, or false if the address was
    ///          already registered
    bool add(const Address& address, T value)
    {
        assert(m_openVisits.none() && "a visitor must not add to or remove from the space that called it");
        assert(!detail::validateAddress(address.text()) && "the bytes an Address views must stay unchanged after it is parsed");
        if constexpr (kValueIsBoxed)
        {
            return m_table.insert(address.text(), Held(std::move(value)));
        }
        else
        {
            return m_table.insert(address.text(), std::move(value));
        }
    }

    /// Removes the value at an address.
    ///
    /// @returns true if it removed a value, or false if the address was
    ///          not registered
    bool remove(const Address& address) noexcept
    {
        assert(m_openVisits.none() && "a visitor must not add to or remove from the space that called it");
        assert(!detail::validateAddress(address.text()) && "the bytes an Address views must stay unchanged after it is parsed");
        return m_table.erase(address.text());
    }

    /// Returns a pointer to the value at an address, or null if the address
    /// is not registered.
    ///
    /// The pointer is valid until the next call to `add` or `remove`.
    [[nodiscard]] T* find(std::string_view address) noexcept
    {
        return unboxed(m_table.find(address));
    }

    [[nodiscard]] const T* find(std::string_view address) const noexcept
    {
        return unboxed(m_table.find(address));
    }

    /// Calls a function for each registered address that matches a pattern.
    ///
    /// The addresses are visited in bytewise order.
    ///
    /// The visitor may call `find`, `visit` and `dispatch` on this space,
    /// and may copy it. It must not call `add` or `remove`, assign to the
    /// space or move from it.
    ///
    /// @param pattern  the pattern text
    /// @param visitor  a callable taking
    ///                 `(std::string_view address, T& value)`
    /// @returns the number of addresses visited. If `pattern` is malformed
    ///          this is 0, the visitor isn't called and the result
    ///          contains the error
    /// @see dispatch
    template <typename Visitor>
    MatchResult visit(std::string_view pattern, Visitor&& visitor)
    {
        static_assert(std::is_invocable_v<Visitor&, std::string_view, T&>, "visit needs a visitor callable as visitor(std::string_view address, T& value)");
        [[maybe_unused]] const typename OpenVisits::Scope scope(m_openVisits);
        auto&& tableVisitor = forTable(visitor);
        return m_table.visit(pattern, tableVisitor);
    }

    template <typename Visitor>
    MatchResult visit(std::string_view pattern, Visitor&& visitor) const
    {
        static_assert(std::is_invocable_v<Visitor&, std::string_view, const T&>, "visit needs a visitor callable as visitor(std::string_view address, const T& value)");
        [[maybe_unused]] const typename OpenVisits::Scope scope(m_openVisits);
        auto&& tableVisitor = forTable(visitor);
        return m_table.visit(pattern, tableVisitor);
    }

    /// Calls a function for every registered address, in bytewise order.
    ///
    /// The visitor takes the same arguments as in `visit(pattern, visitor)`
    /// and the same restrictions apply to it.
    template <typename Visitor>
    void visit(Visitor&& visitor)
    {
        static_assert(std::is_invocable_v<Visitor&, std::string_view, T&>, "visit needs a visitor callable as visitor(std::string_view address, T& value)");
        [[maybe_unused]] const typename OpenVisits::Scope scope(m_openVisits);
        auto&& tableVisitor = forTable(visitor);
        m_table.visit(tableVisitor);
    }

    template <typename Visitor>
    void visit(Visitor&& visitor) const
    {
        static_assert(std::is_invocable_v<Visitor&, std::string_view, const T&>, "visit needs a visitor callable as visitor(std::string_view address, const T& value)");
        [[maybe_unused]] const typename OpenVisits::Scope scope(m_openVisits);
        auto&& tableVisitor = forTable(visitor);
        m_table.visit(tableVisitor);
    }

    /// Calls every value whose address matches a pattern.
    ///
    /// Each value is called as `std::invoke(value, args...)`, in bytewise
    /// address order. If `T` is a pointer to a member, pass the object to
    /// use it on as the first argument.
    ///
    /// Every value receives the same argument objects, so `dispatch` never
    /// moves from an argument.
    ///
    /// The restrictions on a visitor in `visit` apply to the values called.
    ///
    /// @param pattern  the pattern text
    /// @param args     the arguments to call each value with
    /// @returns the number of values called. If `pattern` is malformed this
    ///          is 0 and the result contains the error
    /// @see visit
    template <typename... Args>
    MatchResult dispatch(std::string_view pattern, Args&&... args)
    {
        static_assert(std::is_invocable_v<T&, Args&...>, "dispatch needs a T that is callable with these arguments; use visit for other values");
        return visit(pattern, [&](std::string_view, T& value)
            { static_cast<void>(std::invoke(value, args...)); });
    }

    template <typename... Args>
    MatchResult dispatch(std::string_view pattern, Args&&... args) const
    {
        static_assert(std::is_invocable_v<const T&, Args&...>, "dispatch needs a T that is callable with these arguments; use visit for other values");
        return visit(pattern, [&](std::string_view, const T& value)
            { static_cast<void>(std::invoke(value, args...)); });
    }

    /// Returns the number of registered addresses.
    std::size_t size() const noexcept
    {
        return m_table.size();
    }

private:
    static constexpr bool kValueIsBoxed = !(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>);

    using Held = std::conditional_t<kValueIsBoxed, detail::Boxed<T>, T>;
    using Table = detail::MethodTable<Held, std::conditional_t<Memo, detail::DispatchMemo<CacheBits, InlineResults>, detail::NoDispatchMemo>>;

    template <typename Visitor>
    static decltype(auto) forTable(Visitor& visitor) noexcept
    {
        if constexpr (kValueIsBoxed)
        {
            return detail::Unboxing<Visitor> { visitor };
        }
        else
        {
            return (visitor);
        }
    }

    template <typename HeldValue>
    static auto unboxed(HeldValue* held) noexcept
    {
        if constexpr (kValueIsBoxed)
        {
            return held ? std::addressof(**held) : nullptr;
        }
        else
        {
            return held;
        }
    }

    class OpenVisits
    {
    public:
        OpenVisits() = default;

        OpenVisits(const OpenVisits&) noexcept
        {
        }

        OpenVisits& operator=(const OpenVisits&) noexcept
        {
            return *this;
        }

        bool none() const noexcept
        {
            return m_count == 0;
        }

        class Scope
        {
        public:
            explicit Scope(OpenVisits& visits) noexcept
                : m_visits(visits)
            {
                ++m_visits.m_count;
            }

            ~Scope()
            {
                --m_visits.m_count;
            }

            Scope(const Scope&) = delete;
            Scope& operator=(const Scope&) = delete;

        private:
            OpenVisits& m_visits;
        };

    private:
        std::size_t m_count = 0;
    };

    Table m_table;
    mutable OpenVisits m_openVisits;
};

}
