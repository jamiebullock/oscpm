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

/// The default `CacheBits` of an `AddressSpace`.
constexpr unsigned kDefaultCacheBits = 6;

/// The default `InlineResults` of an `AddressSpace`.
constexpr std::size_t kDefaultInlineResults = 1024;

/// Values of type `T` registered under well-formed addresses, which a pattern
/// selects for `visit` and `dispatch`. When `T` is callable, each value is an
/// OSC method and `dispatch` calls the methods a pattern matches. No
/// member function allocates unless its documentation says so; copying the
/// space allocates. Not safe for concurrent use, `const` calls included: a
/// `const` `visit` or `dispatch` may write to the space.
/// @tparam T a move-constructible object type; copying the space also needs
/// it to be copyable. A `T` whose move construction or move assignment may
/// throw, or that is not move-assignable, is stored in an allocation of its
/// own, which `add` makes
/// @tparam Memo whether the matches of a pattern are kept until the next `add`
/// or `remove`
/// @tparam CacheBits the memo has `1 << CacheBits` entries, each holding one
/// pattern of up to `kMaxMemoPatternLength` bytes
/// @tparam InlineResults the most matches a kept result lists; a pattern that
/// matches more, or is too long, is delivered in full but not kept
template <typename T, bool Memo = true, unsigned CacheBits = kDefaultCacheBits, std::size_t InlineResults = kDefaultInlineResults>
class AddressSpace
{
    static_assert(std::is_object_v<T> && std::is_move_constructible_v<T>, "AddressSpace needs a T that is an object type and move-constructible");
    static_assert(CacheBits < std::numeric_limits<std::size_t>::digits, "AddressSpace needs a CacheBits smaller than the number of bits in std::size_t");

public:
    /// Constructs an empty space. With `Memo` true it allocates the memo,
    /// about `(1 << CacheBits) * (kMaxMemoPatternLength + 4 * InlineResults +
    /// 32)` bytes: 280,576 at the defaults on a 64-bit target.
    AddressSpace() = default;

    /// Registers `value` under `address`; allocates. Returns false, and
    /// registers nothing, when the address is already registered. If it
    /// throws, the space is unchanged. A build without `NDEBUG` asserts when
    /// the bytes the address views do not parse as an address. An `add` or
    /// `remove` that changes the space takes time at least proportional to
    /// the number of registered addresses. The first `add` to a moved-from
    /// space allocates its memo again.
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

    /// Removes `address`. Returns false when the address is not registered,
    /// and asserts as `add` does. It allocates only what moving a `T` does.
    bool remove(const Address& address) noexcept
    {
        assert(m_openVisits.none() && "a visitor must not add to or remove from the space that called it");
        assert(!detail::validateAddress(address.text()) && "the bytes an Address views must stay unchanged after it is parsed");
        return m_table.erase(address.text());
    }

    /// The value registered under `address`, or null when there is none. The
    /// pointer is valid until the next `add` or `remove`.
    [[nodiscard]] T* find(std::string_view address) noexcept
    {
        return unboxed(m_table.find(address));
    }

    /// The `const` overload; returns `const T*`.
    [[nodiscard]] const T* find(std::string_view address) const noexcept
    {
        return unboxed(m_table.find(address));
    }

    /// Parses `pattern` and calls `visitor(std::string_view address, T& value)`
    /// for every registered address it matches, in bytewise address order. A
    /// malformed pattern visits nothing and is returned as the result's
    /// `error`. The visitor may call `visit`, `dispatch` and `find` on this
    /// space and copy it, but must not add to it, remove from it, move from it
    /// or assign to it; a build without `NDEBUG` asserts when it adds or
    /// removes.
    template <typename Visitor>
    MatchResult visit(std::string_view pattern, Visitor&& visitor)
    {
        static_assert(std::is_invocable_v<Visitor&, std::string_view, T&>, "visit needs a visitor callable as visitor(std::string_view address, T& value)");
        [[maybe_unused]] const typename OpenVisits::Scope scope(m_openVisits);
        auto&& tableVisitor = forTable(visitor);
        return m_table.visit(pattern, tableVisitor);
    }

    /// The `const` overload; the visitor receives `const T&`.
    template <typename Visitor>
    MatchResult visit(std::string_view pattern, Visitor&& visitor) const
    {
        static_assert(std::is_invocable_v<Visitor&, std::string_view, const T&>, "visit needs a visitor callable as visitor(std::string_view address, const T& value)");
        [[maybe_unused]] const typename OpenVisits::Scope scope(m_openVisits);
        auto&& tableVisitor = forTable(visitor);
        return m_table.visit(pattern, tableVisitor);
    }

    /// Calls `visitor(std::string_view address, T& value)` for every
    /// registered address, in bytewise address order. The visitor is limited
    /// as in the pattern overload.
    template <typename Visitor>
    void visit(Visitor&& visitor)
    {
        static_assert(std::is_invocable_v<Visitor&, std::string_view, T&>, "visit needs a visitor callable as visitor(std::string_view address, T& value)");
        [[maybe_unused]] const typename OpenVisits::Scope scope(m_openVisits);
        auto&& tableVisitor = forTable(visitor);
        m_table.visit(tableVisitor);
    }

    /// The `const` overload; the visitor receives `const T&`.
    template <typename Visitor>
    void visit(Visitor&& visitor) const
    {
        static_assert(std::is_invocable_v<Visitor&, std::string_view, const T&>, "visit needs a visitor callable as visitor(std::string_view address, const T& value)");
        [[maybe_unused]] const typename OpenVisits::Scope scope(m_openVisits);
        auto&& tableVisitor = forTable(visitor);
        m_table.visit(tableVisitor);
    }

    /// Parses `pattern` and calls `std::invoke(value, args...)` on the value
    /// of every registered address it matches, in bytewise address order. A
    /// value it calls is limited as a visitor is in `visit`. A value that is
    /// a pointer to a member takes its object as the first of `args`. A
    /// malformed pattern calls nothing and is returned as the result's
    /// `error`. Every call receives the same `args` objects; `dispatch`
    /// itself does not move from them.
    template <typename... Args>
    MatchResult dispatch(std::string_view pattern, Args&&... args)
    {
        static_assert(std::is_invocable_v<T&, Args&...>, "dispatch needs a T that is callable with these arguments; use visit for other values");
        return visit(pattern, [&](std::string_view, T& value)
            { static_cast<void>(std::invoke(value, args...)); });
    }

    /// The `const` overload; calls `std::invoke(value, args...)` on a `const T`.
    template <typename... Args>
    MatchResult dispatch(std::string_view pattern, Args&&... args) const
    {
        static_assert(std::is_invocable_v<const T&, Args&...>, "dispatch needs a T that is callable with these arguments; use visit for other values");
        return visit(pattern, [&](std::string_view, const T& value)
            { static_cast<void>(std::invoke(value, args...)); });
    }

    /// The number of registered addresses.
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
#ifdef NDEBUG
            explicit Scope(OpenVisits&) noexcept
            {
            }
#else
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
#endif
        };

    private:
        std::size_t m_count = 0;
    };

    Table m_table;
    mutable OpenVisits m_openVisits;
};

}
