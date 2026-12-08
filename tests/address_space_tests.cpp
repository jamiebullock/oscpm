/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#include "allocation_counter.h"
#include "corpus.h"
#include "faults.h"

#include <oscpm/address_space.h>
#include <oscpm/detail/address_index.h>
#include <oscpm/detail/dispatch_memo.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <ostream>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

using oscpm::Address;
using oscpm::AddressSpace;
using oscpm::Pattern;
using oscpm::PatternError;
using oscpm_test::faults;

namespace
{

using Addresses = std::vector<std::string>;

Pattern parsed(std::string_view text)
{
    const oscpm::Expected<Pattern, oscpm::PatternError> result = Pattern::parse(text);
    REQUIRE(result);
    return *result;
}

template <typename Space>
Addresses visitAddresses(const Space& space, std::string_view pattern, oscpm::MatchResult& result)
{
    Addresses found;
    result = space.visit(pattern, [&](std::string_view address, const auto&)
        { found.emplace_back(address); });
    return found;
}

template <typename Space>
Addresses matchingAddresses(const Space& space, std::string_view pattern)
{
    oscpm::MatchResult result { 0, std::nullopt };
    Addresses found = visitAddresses(space, pattern, result);
    REQUIRE_FALSE(result.error.has_value());
    REQUIRE(result.matched == found.size());
    return found;
}

template <typename Space>
Addresses allAddresses(const Space& space)
{
    Addresses found;
    space.visit([&](std::string_view address, const auto&)
        { found.emplace_back(address); });
    return found;
}

template <typename Space>
void populate(Space& space, const Addresses& addresses)
{
    for (const std::string& address : addresses)
    {
        REQUIRE(space.add(Address(address), 0));
    }
}

std::optional<std::size_t> indexedPosition(const oscpm::detail::AddressIndex& index, const Addresses& sorted, const std::string& address)
{
    std::size_t position = 0;
    const bool found = index.find(oscpm::detail::hashOf(address), [&](std::size_t candidate)
        { return sorted[candidate] == address; }, position);
    return found ? std::optional<std::size_t>(position) : std::nullopt;
}

void requireIndexed(const oscpm::detail::AddressIndex& index, const Addresses& sorted)
{
    for (std::size_t expected = 0; expected < sorted.size(); ++expected)
    {
        REQUIRE(indexedPosition(index, sorted, sorted[expected]) == expected);
    }
}

Addresses expectedMatches(const std::set<std::string>& registered, std::string_view pattern)
{
    Addresses expected;
    const Pattern value = parsed(pattern);
    for (const std::string& address : registered)
    {
        if (value.matches(*Address::parse(address)))
        {
            expected.push_back(address);
        }
    }
    return expected;
}

struct ValueFailure
{
};

constexpr std::size_t kNever = std::numeric_limits<std::size_t>::max();
std::size_t g_numValueCopiesAllowed = kNever;

void countValueCopy()
{
    if (g_numValueCopiesAllowed == kNever)
    {
        return;
    }
    if (g_numValueCopiesAllowed == 0)
    {
        g_numValueCopiesAllowed = kNever;
        throw ValueFailure();
    }
    --g_numValueCopiesAllowed;
}

struct FailingValue
{
    explicit FailingValue(int initial)
        : number(initial)
    {
    }

    FailingValue(const FailingValue& other)
        : number(other.number)
    {
        countValueCopy();
    }

    FailingValue& operator=(const FailingValue& other)
    {
        countValueCopy();
        number = other.number;
        return *this;
    }

    FailingValue(FailingValue&&) noexcept = default;
    FailingValue& operator=(FailingValue&&) noexcept = default;

    int number;
};

struct ValueWhoseMoveMayThrow
{
    explicit ValueWhoseMoveMayThrow(int initial)
        : number(initial)
    {
    }

    ValueWhoseMoveMayThrow(const ValueWhoseMoveMayThrow& other)
        : number(other.number)
    {
        countValueCopy();
    }

    ValueWhoseMoveMayThrow(ValueWhoseMoveMayThrow&& other) noexcept(false)
        : number(other.number)
    {
        countValueCopy();
    }

    ValueWhoseMoveMayThrow& operator=(const ValueWhoseMoveMayThrow&) = default;
    ValueWhoseMoveMayThrow& operator=(ValueWhoseMoveMayThrow&&) = default;

    int number;
};

template <bool MoveMayThrow>
struct OverloadsAddressOperator
{
    explicit OverloadsAddressOperator(int initial) noexcept
        : number(initial)
    {
    }

    OverloadsAddressOperator(const OverloadsAddressOperator&) = default;
    OverloadsAddressOperator& operator=(const OverloadsAddressOperator&) = default;

    OverloadsAddressOperator(OverloadsAddressOperator&& other) noexcept(!MoveMayThrow)
        : number(other.number)
    {
    }

    OverloadsAddressOperator& operator=(OverloadsAddressOperator&&) = default;

    OverloadsAddressOperator* operator&() noexcept
    {
        return nullptr;
    }

    const OverloadsAddressOperator* operator&() const noexcept
    {
        return nullptr;
    }

    int number;
};

struct CopiesFromConstOnly
{
    explicit CopiesFromConstOnly(int initial) noexcept
        : number(initial)
    {
    }

    CopiesFromConstOnly(CopiesFromConstOnly&) = delete;

    CopiesFromConstOnly(const CopiesFromConstOnly& other)
        : number(other.number)
    {
    }

    CopiesFromConstOnly(CopiesFromConstOnly&& other) noexcept(false)
        : number(other.number)
    {
    }

    int number;
};

/// While one is alive, one copy of a `FailingValue`, or one copy or move
/// construction of a `ValueWhoseMoveMayThrow`, throws `ValueFailure`: the one
/// that follows `numAllowed` others.
class FailedValueCopy
{
public:
    explicit FailedValueCopy(std::size_t numAllowed) noexcept
    {
        g_numValueCopiesAllowed = numAllowed;
    }

    ~FailedValueCopy()
    {
        g_numValueCopiesAllowed = kNever;
    }

    FailedValueCopy(const FailedValueCopy&) = delete;
    FailedValueCopy& operator=(const FailedValueCopy&) = delete;
};

template <typename T>
using SmallMemoSpace = AddressSpace<T, true, 4, 64>;

using Contents = std::vector<std::pair<std::string, std::string>>;

template <typename T>
T valueNumbered(int number)
{
    if constexpr (std::is_same_v<T, std::string>)
    {
        return "a value too long for the small-string buffer, number " + std::to_string(number);
    }
    else
    {
        return T(number);
    }
}

std::string textOf(const std::string& value)
{
    return value;
}

std::string textOf(const FailingValue& value)
{
    return std::to_string(value.number);
}

std::string textOf(const ValueWhoseMoveMayThrow& value)
{
    return std::to_string(value.number);
}

template <typename Space>
Contents contentsOf(const Space& space)
{
    Contents contents;
    space.visit([&](std::string_view address, const auto& value)
        { contents.emplace_back(std::string(address), textOf(value)); });
    return contents;
}

Addresses matchesAmong(const Addresses& held, std::string_view pattern)
{
    Addresses expected;
    const Pattern value = parsed(pattern);
    for (const std::string& address : held)
    {
        if (value.matches(Address(address)))
        {
            expected.push_back(address);
        }
    }
    return expected;
}

template <typename Space>
void requireVisitsWhatItHolds(Space& space)
{
    const Addresses held = allAddresses(space);
    REQUIRE(held.size() == space.size());
    for (const std::string_view pattern : { "/m/1?", "/?/*/*", "//" })
    {
        INFO("pattern " << pattern);
        const Addresses expected = matchesAmong(held, pattern);
        std::size_t numVisited = 0;
        space.visit(pattern, [&](std::string_view, const auto&)
            { ++numVisited; });
        REQUIRE(numVisited == expected.size());
        REQUIRE(matchingAddresses(space, pattern) == expected);
    }
}

template <typename Space>
void requireFindsWhatItHolds(Space& space)
{
    for (const std::string& address : allAddresses(space))
    {
        INFO("address " << address);
        REQUIRE(space.find(address) != nullptr);
        REQUIRE(matchingAddresses(space, address) == Addresses { address });
    }
}

/// Runs `operation` on a copy of `start` once for each point at which a
/// `Fault` can fail it, and calls `afterFailure` with each copy it failed on.
template <typename Fault, typename Space, typename Operation, typename AfterFailure>
void failAtEachPoint(const Space& start, Operation operation, AfterFailure afterFailure)
{
    bool failed = true;
    for (std::size_t numAllowed = 0; failed; ++numAllowed)
    {
        INFO("failure after " << numAllowed << " allocations or value copies");
        Space space(start);
        failed = false;
        try
        {
            const Fault fault(numAllowed);
            operation(space);
        }
        catch (const std::bad_alloc&)
        {
            failed = true;
        }
        catch (const ValueFailure&)
        {
            failed = true;
        }
        if (failed)
        {
            afterFailure(space);
        }
    }
}

struct Step
{
    bool adds;
    std::string address;
};

std::vector<Step> addsAndRemoves()
{
    const std::string longPart = "/a-part-too-long-for-the-small-string-buffer";
    std::vector<Step> steps;
    for (int i = 0; i < 12; ++i)
    {
        steps.push_back({ true, "/m/" + std::to_string(10 + 2 * i) + longPart });
    }
    for (int i = 0; i < 12; ++i)
    {
        steps.push_back({ true, "/m/" + std::to_string(11 + 2 * i) });
    }
    for (int i = 0; i < 20; ++i)
    {
        steps.push_back({ true, "/a/" + std::to_string(i) });
    }
    steps.push_back({ false, "/a/0" });
    steps.push_back({ false, "/m/21" });
    steps.push_back({ false, "/m/32" + longPart });
    steps.push_back({ true, "/m/21" });
    steps.push_back({ false, "/m/10" + longPart });
    return steps;
}

using Model = std::map<std::string, std::string>;

Contents contentsOf(const Model& model)
{
    return Contents(model.begin(), model.end());
}

template <typename T>
void apply(const Step& step, int number, SmallMemoSpace<T>& space)
{
    if (step.adds)
    {
        const T value = valueNumbered<T>(number);
        space.add(Address(step.address), value);
    }
    else
    {
        space.remove(Address(step.address));
    }
}

template <typename T>
void apply(const Step& step, int number, Model& model)
{
    if (step.adds)
    {
        model.emplace(step.address, textOf(valueNumbered<T>(number)));
    }
    else
    {
        model.erase(step.address);
    }
}

template <typename Space>
void requireHolds(Space& space, const Contents& expected)
{
    REQUIRE(contentsOf(space) == expected);
    requireVisitsWhatItHolds(space);
    requireFindsWhatItHolds(space);
}

template <typename Fault, typename T>
void failEachAdd()
{
    SmallMemoSpace<T> start;
    Model before;
    int number = 0;
    for (const Step& step : addsAndRemoves())
    {
        INFO(std::string_view(step.adds ? "add " : "remove ") << step.address);
        ++number;
        Model after = before;
        apply<T>(step, number, after);
        requireVisitsWhatItHolds(start);
        failAtEachPoint<Fault>(
            start, [&](SmallMemoSpace<T>& space)
            { apply(step, number, space); }, [&](SmallMemoSpace<T>& space)
            {
                requireHolds(space, contentsOf(before));
                apply(step, number, space);
                requireHolds(space, contentsOf(after)); });
        apply(step, number, start);
        REQUIRE(contentsOf(start) == contentsOf(after));
        before = after;
    }
}

template <typename Fault, typename T>
void failCopyAssignment()
{
    const std::string longPart = "/a-part-too-long-for-the-small-string-buffer";
    SmallMemoSpace<T> target;
    SmallMemoSpace<T> source;
    for (int i = 0; i < 4; ++i)
    {
        REQUIRE(target.add(Address("/m/" + std::to_string(10 + i) + longPart), valueNumbered<T>(i)));
    }
    for (int i = 0; i < 20; ++i)
    {
        REQUIRE(source.add(Address("/s/" + std::to_string(10 + i) + longPart), valueNumbered<T>(100 + i)));
    }
    requireVisitsWhatItHolds(target);
    requireVisitsWhatItHolds(source);
    const Contents before = contentsOf(target);

    failAtEachPoint<Fault>(target, [&](SmallMemoSpace<T>& space)
        { space = source; }, [&](SmallMemoSpace<T>& space)
        { requireHolds(space, before); });

    target = source;
    requireHolds(target, contentsOf(source));
}

void failAddToMovedFromSpace()
{
    SmallMemoSpace<std::string> source;
    REQUIRE(source.add(Address("/m/10"), valueNumbered<std::string>(0)));
    const SmallMemoSpace<std::string> taken(std::move(source));
    const Address address("/m/11/a-part-too-long-for-the-small-string-buffer");
    const std::string value = valueNumbered<std::string>(1);
    const Contents after { { std::string(address.text()), value } };
    std::size_t numFailures = 0;

    failAtEachPoint<oscpm_test::FailedAllocation>(
        source, [&](SmallMemoSpace<std::string>& space)
        { space.add(address, value); }, [&](SmallMemoSpace<std::string>& space)
        {
            ++numFailures;
            requireHolds(space, { });
            REQUIRE(space.add(address, value));
            requireHolds(space, after); });
    CHECK(numFailures > 0);
}

using MemoUnderTest = oscpm::detail::DispatchMemo<0, 4>;

struct MemoMethod
{
    std::string address;
    int value;
};

struct MemoReader
{
    std::vector<MemoMethod> methods { { "/a", 1 }, { "/b", 2 } };
    Addresses served;
    std::size_t numVisited = 0;

    template <typename Visitor>
    bool visit(MemoUnderTest& memo, std::string_view text, Visitor& visitor)
    {
        return memo.visit(text, oscpm::detail::hashOf(text), methods, visitor, numVisited);
    }

    bool serve(MemoUnderTest& memo, std::string_view text)
    {
        const auto record = [this](std::string_view address, int&)
        { served.emplace_back(address); };
        return visit(memo, text, record);
    }
};

void storeOneResult(MemoUnderTest& memo, std::string_view text, std::uint32_t methodIndex)
{
    const MemoUnderTest::Results results { methodIndex };
    memo.store(text, oscpm::detail::hashOf(text), results, 1);
}

}

TEST_CASE("add registers an address once")
{
    AddressSpace<int> space;
    CHECK(space.add(Address("/synth/1/freq"), 1));
    CHECK_FALSE(space.add(Address("/synth/1/freq"), 2));
    CHECK(space.size() == 1);
    CHECK(*space.find("/synth/1/freq") == 1);
}

TEST_CASE("remove unregisters an address that is registered")
{
    AddressSpace<int> space;
    populate(space, { "/a", "/b" });
    CHECK_FALSE(space.remove(Address("/c")));
    CHECK(space.remove(Address("/a")));
    CHECK_FALSE(space.remove(Address("/a")));
    CHECK(allAddresses(space) == Addresses { "/b" });
}

TEST_CASE("remove is declared noexcept and allocates nothing")
{
    static_assert(noexcept(std::declval<AddressSpace<std::string>&>().remove(std::declval<const Address&>())));
    AddressSpace<std::string> space;
    Addresses addresses;
    for (int i = 10; i < 50; ++i)
    {
        addresses.push_back("/m/" + std::to_string(i));
        REQUIRE(space.add(Address(addresses.back()), valueNumbered<std::string>(i)));
    }
    const Address first(addresses.front());
    const Address middle(addresses[addresses.size() / 2]);
    const Address last(addresses.back());
    REQUIRE(matchingAddresses(space, "/m/*") == addresses);

    const std::size_t before = oscpm_test::allocationCount();
    const bool removedMiddle = space.remove(middle);
    const bool removedFirst = space.remove(first);
    const bool removedLast = space.remove(last);
    const bool removedAgain = space.remove(last);
    const std::size_t after = oscpm_test::allocationCount();

    CHECK(after == before);
    CHECK(removedMiddle);
    CHECK(removedFirst);
    CHECK(removedLast);
    CHECK_FALSE(removedAgain);
    CHECK(space.size() == addresses.size() - 3);
}

TEST_CASE("visit without a pattern reaches every address in bytewise address order whatever the insertion order")
{
    AddressSpace<int> space;
    populate(space, { "/b", "/a/b", "/a", "/B", "/a/a", "/~", "/a-" });
    CHECK(allAddresses(space) == Addresses { "/B", "/a", "/a-", "/a/a", "/a/b", "/b", "/~" });
}

TEST_CASE("a literal pattern finds exactly the address equal to its text")
{
    AddressSpace<int> space;
    populate(space, { "/synth/1/freq", "/synth/1/freqs", "/synth/1", "/synth/10/freq" });
    CHECK(matchingAddresses(space, "/synth/1/freq") == Addresses { "/synth/1/freq" });
    CHECK(matchingAddresses(space, "/synth/1/fre") == Addresses { });
    CHECK(matchingAddresses(space, "/synth/1/freq/") == Addresses { });
    CHECK(matchingAddresses(space, "/synth/1/freq]") == Addresses { });
    CHECK(matchingAddresses(space, "/") == Addresses { });
}

TEST_CASE("a wildcard pattern finds every matching address in address order")
{
    AddressSpace<int> space;
    populate(space, { "/synth/2/amp", "/synth/1/freq", "/synth/1/amp", "/mixer/1/amp", "/synth/12/amp" });
    CHECK(matchingAddresses(space, "/synth/*/amp") == Addresses { "/synth/1/amp", "/synth/12/amp", "/synth/2/amp" });
    CHECK(matchingAddresses(space, "/synth/?/{amp,freq}") == Addresses { "/synth/1/amp", "/synth/1/freq", "/synth/2/amp" });
    CHECK(matchingAddresses(space, "//amp") == Addresses { "/mixer/1/amp", "/synth/1/amp", "/synth/12/amp", "/synth/2/amp" });
    CHECK(matchingAddresses(space, "//gain") == Addresses { });
    CHECK(matchingAddresses(space, "//") == allAddresses(space));
}

TEST_CASE("visit returns the number of values visited and lets the visitor change the value")
{
    AddressSpace<int> space;
    populate(space, { "/a/1", "/a/2", "/b/1" });
    const oscpm::MatchResult result = space.visit("/a/*", [](std::string_view, int& value)
        { value += 10; });
    CHECK(result.matched == 2);
    CHECK_FALSE(result.error.has_value());
    std::map<std::string, int> values;
    space.visit([&](std::string_view address, const int& value)
        { values[std::string(address)] = value; });
    CHECK(values == std::map<std::string, int> { { "/a/1", 10 }, { "/a/2", 10 }, { "/b/1", 0 } });
}

TEST_CASE("find returns the value registered under an address and null when there is none")
{
    AddressSpace<int> space;
    REQUIRE(space.add(Address("/synth/1/freq"), 440));
    REQUIRE(space.add(Address("/synth/2/freq"), 220));

    int* const found = space.find("/synth/1/freq");
    REQUIRE(found != nullptr);
    CHECK(*found == 440);
    *found = 550;
    int visited = 0;
    space.visit("/synth/1/freq", [&](std::string_view, int& value)
        { visited = value; });
    CHECK(visited == 550);

    for (const char* absent : { "/synth/3/freq", "/synth/1", "/synth/1/freq/", "/synth/*/freq", "synth/1/freq", "/", "" })
    {
        INFO("address " << absent);
        CHECK(space.find(absent) == nullptr);
    }

    REQUIRE(space.remove(Address("/synth/1/freq")));
    CHECK(space.find("/synth/1/freq") == nullptr);
    REQUIRE(space.find("/synth/2/freq") != nullptr);
    CHECK(*space.find("/synth/2/freq") == 220);
}

TEST_CASE("find through a const space returns a pointer to a const value")
{
    AddressSpace<int> space;
    REQUIRE(space.add(Address("/a"), 7));
    const AddressSpace<int>& constSpace = space;
    static_assert(std::is_same_v<decltype(constSpace.find("/a")), const int*>);
    static_assert(std::is_same_v<decltype(space.find("/a")), int*>);
    REQUIRE(constSpace.find("/a") != nullptr);
    CHECK(*constSpace.find("/a") == 7);
    CHECK(constSpace.find("/b") == nullptr);
}

TEST_CASE("find reaches a move-only value and a value in a space without a memo")
{
    AddressSpace<std::unique_ptr<int>> moveOnly;
    REQUIRE(moveOnly.add(Address("/a"), std::make_unique<int>(3)));
    REQUIRE(moveOnly.find("/a") != nullptr);
    CHECK(**moveOnly.find("/a") == 3);

    AddressSpace<int, false> unmemoised;
    REQUIRE(unmemoised.add(Address("/a"), 4));
    REQUIRE(unmemoised.find("/a") != nullptr);
    CHECK(*unmemoised.find("/a") == 4);
    CHECK(unmemoised.find("/b") == nullptr);
}

TEST_CASE("a visitor may call find on the space that called it")
{
    AddressSpace<int> space;
    REQUIRE(space.add(Address("/a/1"), 1));
    REQUIRE(space.add(Address("/a/2"), 2));
    REQUIRE(space.add(Address("/total"), 0));
    const oscpm::MatchResult result = space.visit("/a/*", [&](std::string_view, int& value)
        { *space.find("/total") += value; });
    CHECK(result.matched == 2);
    CHECK(*space.find("/total") == 3);
}

TEST_CASE("visit reaches the addresses a pattern matches and none for a pattern that matches nothing")
{
    AddressSpace<int> space;
    populate(space, { "/synth/1/freq", "/synth/1/amp", "/synth/2/freq", "/mixer/gain" });
    const struct
    {
        const char* pattern;
        Addresses expected;
    } cases[] = {
        { "/synth/1/freq", { "/synth/1/freq" } },
        { "/synth/*/freq", { "/synth/1/freq", "/synth/2/freq" } },
        { "//amp", { "/synth/1/amp" } },
        { "/synth/3/*", { } },
    };
    for (const auto& expectation : cases)
    {
        INFO("pattern " << expectation.pattern);
        oscpm::MatchResult result { 0, std::nullopt };
        CHECK(visitAddresses(space, expectation.pattern, result) == expectation.expected);
        CHECK(result.matched == expectation.expected.size());
        CHECK_FALSE(result.error.has_value());
    }
}

TEST_CASE("visit reports a malformed pattern and visits nothing")
{
    AddressSpace<int> space;
    populate(space, { "/synth/1/freq" });
    const AddressSpace<int>& constSpace = space;
    const struct
    {
        const char* pattern;
        PatternError kind;
    } cases[] = {
        { "synth/1/freq", PatternError::MissingLeadingSlash },
        { "/synth/[1/freq", PatternError::UnterminatedClass },
        { "/synth/{1/freq", PatternError::UnterminatedBraces },
    };
    for (const auto& malformed : cases)
    {
        INFO("pattern " << malformed.pattern);
        std::size_t visits = 0;
        const oscpm::MatchResult mutableResult = space.visit(malformed.pattern, [&](std::string_view, int&)
            { ++visits; });
        const oscpm::MatchResult constResult = constSpace.visit(malformed.pattern, [&](std::string_view, const int&)
            { ++visits; });
        CHECK(visits == 0);
        for (const oscpm::MatchResult& result : { mutableResult, constResult })
        {
            CHECK(result.matched == 0);
            REQUIRE(result.error.has_value());
            CHECK(faults(result.error, malformed.kind));
        }
    }
}

TEST_CASE("a pattern of up to 64 parts and one of more are both matched in full")
{
    const auto repeated = [](const std::string& part, int count)
    {
        std::string text;
        for (int i = 0; i < count; ++i)
        {
            text += part;
        }
        return text;
    };
    AddressSpace<int> space;
    const std::string deep = repeated("/a", 70);
    populate(space, { "/a", repeated("/a", 64), repeated("/a", 64) + "/b", deep, deep + "/b" });
    CHECK(matchingAddresses(space, repeated("/*", 64)) == Addresses { repeated("/a", 64) });
    CHECK(matchingAddresses(space, repeated("/*", 65)) == Addresses { repeated("/a", 64) + "/b" });
    CHECK(matchingAddresses(space, repeated("/*", 70)) == Addresses { deep });
    CHECK(matchingAddresses(space, repeated("/*", 70) + "/b") == Addresses { deep + "/b" });
    CHECK(matchingAddresses(space, repeated("/a", 69) + "//b") == Addresses { deep + "/b" });
    CHECK(matchingAddresses(space, "/a" + repeated("//a", 69)) == Addresses { deep });
}

TEST_CASE("a space without a memo and a copy of it match parts of up to the greatest length")
{
    const std::string longest = "/" + std::string(oscpm::kMaxAddressPartLength, 'a');
    const std::string shorter = "/" + std::string(oscpm::kMaxAddressPartLength - 1, 'a');
    const std::string overHalf = "/" + std::string(oscpm::kMaxAddressPartLength / 2 + 1, 'a');
    AddressSpace<int, false> space;
    populate(space, { longest, longest + "/b", shorter + "/b", overHalf + "/c", longest + longest + "/b", "/b" + longest, "/b" });
    const AddressSpace<int, false> copy(space);
    for (const AddressSpace<int, false>* held : { &std::as_const(space), &copy })
    {
        CHECK(matchingAddresses(*held, "/*/b") == Addresses { shorter + "/b", longest + "/b" });
        CHECK(matchingAddresses(*held, "/*/*/b") == Addresses { longest + longest + "/b" });
        CHECK(matchingAddresses(*held, "//b") == Addresses { shorter + "/b", longest + longest + "/b", longest + "/b", "/b" });
        CHECK(matchingAddresses(*held, "/b/*") == Addresses { "/b" + longest });
        CHECK(matchingAddresses(*held, "/*/c") == Addresses { overHalf + "/c" });
        CHECK(matchingAddresses(*held, "/" + std::string(oscpm::kMaxAddressPartLength, '?')) == Addresses { longest });
    }
}

TEST_CASE("visit reports a pattern longer than the supported length and visits nothing")
{
    AddressSpace<int> space;
    populate(space, { "/a" });
    std::size_t visits = 0;
    const oscpm::MatchResult result = space.visit("/*" + std::string(oscpm::kMaxPatternLength, 'a'), [&](std::string_view, int&)
        { ++visits; });
    CHECK(visits == 0);
    CHECK(result.matched == 0);
    REQUIRE(result.error.has_value());
    CHECK(std::string(oscpm::toString(*result.error)) == "PatternTooLong");
}

TEST_CASE("visit through a const space passes a const value")
{
    AddressSpace<int> space;
    populate(space, { "/a/1", "/a/2" });
    const AddressSpace<int>& constSpace = space;
    int sum = 0;
    const oscpm::MatchResult result = constSpace.visit("/a/*", [&](std::string_view, const int& value)
        { sum += value + 1; });
    CHECK(result.matched == 2);
    CHECK_FALSE(result.error.has_value());
    CHECK(sum == 2);
}

TEST_CASE("a repeated visit gives the same result and a change to the space is seen at once")
{
    AddressSpace<int> space;
    populate(space, { "/a/1", "/a/2" });
    const Addresses first = matchingAddresses(space, "/a/*");
    CHECK(matchingAddresses(space, "/a/*") == first);
    CHECK(first == Addresses { "/a/1", "/a/2" });

    REQUIRE(space.add(Address("/a/0"), 0));
    CHECK(matchingAddresses(space, "/a/*") == Addresses { "/a/0", "/a/1", "/a/2" });
    REQUIRE(space.remove(Address("/a/1")));
    CHECK(matchingAddresses(space, "/a/*") == Addresses { "/a/0", "/a/2" });
    CHECK(matchingAddresses(space, "/a/*") == Addresses { "/a/0", "/a/2" });
}

TEST_CASE("a single-bucket memo serves alternating patterns correctly")
{
    AddressSpace<int, true, 0, 4> space;
    populate(space, { "/a/1", "/a/2", "/b/1" });
    for (int round = 0; round < 3; ++round)
    {
        CHECK(matchingAddresses(space, "/a/*") == Addresses { "/a/1", "/a/2" });
        CHECK(matchingAddresses(space, "/b/*") == Addresses { "/b/1" });
        CHECK(matchingAddresses(space, "/*/1") == Addresses { "/a/1", "/b/1" });
    }
}

TEST_CASE("a visitor may visit the same space while a memoised result is delivered")
{
    AddressSpace<int, true, 0, 4> space;
    populate(space, { "/a/1", "/a/2", "/a/3", "/b/1", "/b/2" });
    const auto nested = [&](std::string_view pattern)
    {
        Addresses outer;
        Addresses inner;
        oscpm::MatchResult innerResult { };
        const oscpm::MatchResult outerResult = space.visit("/a/*", [&](std::string_view address, int&)
            {
                if (outer.empty())
                {
                    inner = visitAddresses(space, pattern, innerResult);
                }
                outer.emplace_back(address); });
        CHECK(outerResult.matched == 3);
        CHECK(outer == Addresses { "/a/1", "/a/2", "/a/3" });
        return inner;
    };

    CHECK(nested("/b/*") == Addresses { "/b/1", "/b/2" });
    CHECK(nested("/b/*") == Addresses { "/b/1", "/b/2" });
    CHECK(nested("/c/1").empty());
    CHECK(nested("/c/1").empty());
    CHECK(nested("/a/*") == Addresses { "/a/1", "/a/2", "/a/3" });
    CHECK(matchingAddresses(space, "/b/*") == Addresses { "/b/1", "/b/2" });
    CHECK(matchingAddresses(space, "/a/*") == Addresses { "/a/1", "/a/2", "/a/3" });
}

TEST_CASE("a result larger than the inline limit and a pattern longer than the memo limit are still delivered in full")
{
    CHECK(oscpm::kMaxMemoPatternLength == 256);
    const std::string longAddress = "/a/" + std::string(200, 'b') + "/" + std::string(100, 'c');
    REQUIRE(longAddress.size() > oscpm::kMaxMemoPatternLength);
    AddressSpace<int, true, 2, 2> space;
    populate(space, { "/a/1", "/a/2", "/a/3", "/a/4", longAddress });
    for (int round = 0; round < 2; ++round)
    {
        CHECK(matchingAddresses(space, "/a/*") == Addresses { "/a/1", "/a/2", "/a/3", "/a/4" });
        CHECK(matchingAddresses(space, "/a/[12]") == Addresses { "/a/1", "/a/2" });
    }
    for (int round = 0; round < 2; ++round)
    {
        CHECK(matchingAddresses(space, longAddress) == Addresses { longAddress });
    }
}

TEST_CASE("a default space serves a result of 1024 matches from its memo unchanged")
{
    AddressSpace<int> space;
    Addresses voices;
    for (int voice = 0; voice < 1024; ++voice)
    {
        voices.push_back("/voice/" + std::to_string(voice));
    }
    populate(space, voices);
    populate(space, { "/master/gain", "/master/pan" });
    std::sort(voices.begin(), voices.end());
    for (int round = 0; round < 3; ++round)
    {
        CHECK(matchingAddresses(space, "/voice/*") == voices);
        CHECK(matchingAddresses(space, "/master/*") == Addresses { "/master/gain", "/master/pan" });
    }
}

TEST_CASE("a memo that keeps no list of matches still delivers every match")
{
    AddressSpace<int, true, 2, 0> space;
    populate(space, { "/a/1", "/a/2", "/b/1" });
    for (int round = 0; round < 2; ++round)
    {
        CHECK(matchingAddresses(space, "/a/*") == Addresses { "/a/1", "/a/2" });
        CHECK(matchingAddresses(space, "/c/*").empty());
        CHECK(matchingAddresses(space, "/c/1").empty());
        CHECK(matchingAddresses(space, "/b/1") == Addresses { "/b/1" });
    }
    REQUIRE(space.add(Address("/c/1"), 0));
    CHECK(matchingAddresses(space, "/c/*") == Addresses { "/c/1" });
    CHECK(matchingAddresses(space, "/c/1") == Addresses { "/c/1" });
}

TEST_CASE("an address space without a memo finds every match on each visit and after an add")
{
    AddressSpace<int, false> space;
    populate(space, { "/a/1", "/a/2", "/b/1" });
    CHECK(matchingAddresses(space, "/a/*") == Addresses { "/a/1", "/a/2" });
    CHECK(matchingAddresses(space, "/a/*") == Addresses { "/a/1", "/a/2" });
    CHECK(matchingAddresses(space, "/a/1") == Addresses { "/a/1" });
    REQUIRE(space.add(Address("/a/0"), 0));
    CHECK(matchingAddresses(space, "/a/*") == Addresses { "/a/0", "/a/1", "/a/2" });
}

TEST_CASE("visit sees every add and remove after a pattern has been visited")
{
    AddressSpace<int> space;
    populate(space, { "/a" });
    oscpm::MatchResult result { 0, std::nullopt };
    for (int round = 0; round < 2; ++round)
    {
        CHECK(visitAddresses(space, "/b", result) == Addresses { });
        CHECK(visitAddresses(space, "/*", result) == Addresses { "/a" });
    }
    REQUIRE(space.add(Address("/b"), 0));
    CHECK(visitAddresses(space, "/b", result) == Addresses { "/b" });
    CHECK(visitAddresses(space, "/*", result) == Addresses { "/a", "/b" });
    REQUIRE(space.remove(Address("/a")));
    CHECK(visitAddresses(space, "/a", result) == Addresses { });
    CHECK(visitAddresses(space, "/*", result) == Addresses { "/b" });
}

TEST_CASE("the address index finds every address it holds and none it has erased through interleaved inserts and erases")
{
    oscpm::detail::AddressIndex index;
    Addresses sorted;
    std::mt19937 generator(11);
    for (int step = 0; step < 3000; ++step)
    {
        const std::string address = "/m/" + std::to_string(generator() % 400);
        const auto place = std::lower_bound(sorted.begin(), sorted.end(), address);
        const auto offset = static_cast<std::size_t>(place - sorted.begin());
        if (place != sorted.end() && *place == address)
        {
            sorted.erase(place);
            index.erase(offset);
        }
        else
        {
            index.reserveForInsert();
            if (generator() % 3 != 0)
            {
                sorted.insert(place, address);
                index.insert(offset, oscpm::detail::hashOf(address));
            }
        }
        if (step % 25 != 0)
        {
            continue;
        }
        requireIndexed(index, sorted);
        REQUIRE_FALSE(indexedPosition(index, sorted, "/m/400").has_value());
    }
    CHECK_FALSE(sorted.empty());
}

TEST_CASE("the address index holds the same entries after an allocation fails while it makes room for another")
{
    oscpm::detail::AddressIndex index;
    Addresses sorted;
    for (int number = 100; number < 170; ++number)
    {
        INFO("with " << sorted.size() << " entries");
        failAtEachPoint<oscpm_test::FailedAllocation>(
            index, [](oscpm::detail::AddressIndex& copy)
            { copy.reserveForInsert(); }, [&](oscpm::detail::AddressIndex& copy)
            {
                requireIndexed(copy, sorted);
                REQUIRE_FALSE(indexedPosition(copy, sorted, "/m/99").has_value()); });
        index.reserveForInsert();
        sorted.push_back("/m/" + std::to_string(number));
        index.insert(sorted.size() - 1, oscpm::detail::hashOf(sorted.back()));
    }
    requireIndexed(index, sorted);
}

TEST_CASE("a copied address space and a moved-from one visit correctly")
{
    AddressSpace<int> source;
    populate(source, { "/a/1", "/a/2" });
    oscpm::MatchResult result { 0, std::nullopt };
    CHECK(visitAddresses(source, "/a/1", result) == Addresses { "/a/1" });
    CHECK(visitAddresses(source, "/a/*", result) == Addresses { "/a/1", "/a/2" });

    const AddressSpace<int> copy(source);
    REQUIRE(source.remove(Address("/a/1")));
    CHECK(visitAddresses(copy, "/a/1", result) == Addresses { "/a/1" });
    CHECK(visitAddresses(copy, "/a/*", result) == Addresses { "/a/1", "/a/2" });
    CHECK(visitAddresses(source, "/a/1", result) == Addresses { });
    CHECK(visitAddresses(source, "/a/*", result) == Addresses { "/a/2" });

    const AddressSpace<int> moved(std::move(source));
    CHECK(visitAddresses(moved, "/a/2", result) == Addresses { "/a/2" });
    CHECK(visitAddresses(source, "/a/2", result) == Addresses { });
    CHECK(visitAddresses(source, "/a/*", result) == Addresses { });
}

TEST_CASE("a space copied or moved during a visit starts outside any visit")
{
    AddressSpace<int> space;
    populate(space, { "/a/1", "/a/2" });
    Addresses copied;
    Addresses moved;
    space.visit("/a/1", [&](std::string_view, int&)
        {
            AddressSpace<int> copy(space);
            REQUIRE(copy.add(Address("/b"), 0));
            REQUIRE(copy.remove(Address("/a/2")));
            copied = allAddresses(copy);
            AddressSpace<int> taken(std::move(copy));
            REQUIRE(taken.add(Address("/c"), 0));
            moved = allAddresses(taken); });
    CHECK(copied == Addresses { "/a/1", "/b" });
    CHECK(moved == Addresses { "/a/1", "/b", "/c" });
    CHECK(allAddresses(space) == Addresses { "/a/1", "/a/2" });
}

TEST_CASE("a memo copied while it is being read accepts a new result afterwards")
{
    MemoReader reader;
    MemoUnderTest memo;
    storeOneResult(memo, "/a", 0);

    std::optional<MemoUnderTest> copy;
    const auto copyWhileReading = [&](std::string_view, int&)
    { copy.emplace(memo); };
    REQUIRE(reader.visit(memo, "/a", copyWhileReading));
    REQUIRE(copy.has_value());

    storeOneResult(*copy, "/b", 1);
    CHECK(reader.serve(*copy, "/b"));
    CHECK(reader.served == Addresses { "/b" });
}

TEST_CASE("a moved address space keeps its values and the moved-from one stays usable")
{
    AddressSpace<int> source;
    populate(source, { "/a/1", "/a/2" });
    CHECK(matchingAddresses(source, "/a/*") == Addresses { "/a/1", "/a/2" });

    AddressSpace<int> constructed(std::move(source));
    CHECK(matchingAddresses(constructed, "/a/*") == Addresses { "/a/1", "/a/2" });
    CHECK(matchingAddresses(constructed, "/a/*") == Addresses { "/a/1", "/a/2" });
    CHECK(matchingAddresses(source, "/a/*") == Addresses { });
    REQUIRE(source.add(Address("/b"), 0));
    CHECK(matchingAddresses(source, "/*") == Addresses { "/b" });
    CHECK(matchingAddresses(source, "/*") == Addresses { "/b" });

    AddressSpace<int> assigned;
    assigned = std::move(constructed);
    CHECK(matchingAddresses(assigned, "/a/*") == Addresses { "/a/1", "/a/2" });
    REQUIRE(constructed.add(Address("/c"), 0));
    CHECK(matchingAddresses(constructed, "//") == Addresses { "/c" });
    CHECK(matchingAddresses(constructed, "//") == Addresses { "/c" });
}

TEST_CASE("a moved-from memo that has its buckets again keeps a result and serves it")
{
    MemoReader reader;
    const auto requireServesAfterEnsuring = [&](MemoUnderTest& memo)
    {
        REQUIRE_FALSE(memo.accepts("/*"));
        memo.ensureBuckets();
        REQUIRE(memo.accepts("/*"));
        CHECK_FALSE(reader.serve(memo, ""));
        CHECK_FALSE(reader.serve(memo, "/*"));
        storeOneResult(memo, "/*", 1);
        CHECK(reader.serve(memo, "/*"));
        CHECK(reader.numVisited == 1);
        CHECK(reader.served == Addresses { "/b" });
    };

    MemoUnderTest source;
    storeOneResult(source, "/*", 0);

    SUBCASE("after move construction")
    {
        const MemoUnderTest taken(std::move(source));
        requireServesAfterEnsuring(source);
    }
    SUBCASE("after move assignment")
    {
        MemoUnderTest taken;
        taken = std::move(source);
        requireServesAfterEnsuring(source);
    }
    SUBCASE("a memo that has its buckets keeps its results")
    {
        source.ensureBuckets();
        CHECK(reader.serve(source, "/*"));
        CHECK(reader.served == Addresses { "/a" });
    }
}

TEST_CASE("a moved-from space that is given addresses again visits what it holds through every change")
{
    SmallMemoSpace<int> source;
    populate(source, { "/m/10", "/m/11", "/a/b/c" });
    requireVisitsWhatItHolds(source);
    const auto requireUsable = [](SmallMemoSpace<int>& space)
    {
        requireVisitsWhatItHolds(space);
        REQUIRE(space.size() == 0);
        REQUIRE(space.add(Address("/m/12"), 0));
        REQUIRE_FALSE(space.add(Address("/m/12"), 0));
        for (int round = 0; round < 2; ++round)
        {
            CHECK(matchingAddresses(space, "/m/1?") == Addresses { "/m/12" });
            CHECK(matchingAddresses(space, "/m/2?").empty());
        }
        REQUIRE(space.add(Address("/m/13"), 0));
        for (int round = 0; round < 2; ++round)
        {
            CHECK(matchingAddresses(space, "/m/1?") == Addresses { "/m/12", "/m/13" });
        }
        REQUIRE(space.remove(Address("/m/12")));
        for (int round = 0; round < 2; ++round)
        {
            CHECK(matchingAddresses(space, "/m/1?") == Addresses { "/m/13" });
        }
    };

    SUBCASE("after move construction")
    {
        const SmallMemoSpace<int> taken(std::move(source));
        requireUsable(source);
        CHECK(allAddresses(taken) == Addresses { "/a/b/c", "/m/10", "/m/11" });
    }
    SUBCASE("after move assignment")
    {
        SmallMemoSpace<int> taken;
        taken = std::move(source);
        requireUsable(source);
        CHECK(allAddresses(taken) == Addresses { "/a/b/c", "/m/10", "/m/11" });
    }
}

TEST_CASE("a space that add failed on is as it was and takes the same add afterwards")
{
// MSVC's debug containers allocate in their `noexcept` move constructors, so an allocation that fails inside `add` ends the process.
#if !defined(_ITERATOR_DEBUG_LEVEL) || _ITERATOR_DEBUG_LEVEL == 0
    SUBCASE("an allocation fails with values that allocate")
    {
        failEachAdd<oscpm_test::FailedAllocation, std::string>();
    }
    SUBCASE("an allocation fails with values that allocate nothing")
    {
        failEachAdd<oscpm_test::FailedAllocation, FailingValue>();
    }
    SUBCASE("an allocation fails with values whose move may throw")
    {
        failEachAdd<oscpm_test::FailedAllocation, ValueWhoseMoveMayThrow>();
    }
    SUBCASE("an allocation fails in the first add to a moved-from space")
    {
        failAddToMovedFromSpace();
    }
#endif
    SUBCASE("the copy of the value throws")
    {
        failEachAdd<FailedValueCopy, FailingValue>();
    }
    SUBCASE("the copy or the move of a value whose move may throw throws")
    {
        failEachAdd<FailedValueCopy, ValueWhoseMoveMayThrow>();
    }
}

TEST_CASE("a space that copy assignment failed on keeps the addresses and values it had")
{
    SUBCASE("an allocation fails with values that allocate")
    {
        failCopyAssignment<oscpm_test::FailedAllocation, std::string>();
    }
    SUBCASE("an allocation fails with values that allocate nothing")
    {
        failCopyAssignment<oscpm_test::FailedAllocation, FailingValue>();
    }
    SUBCASE("a copy of a value throws")
    {
        failCopyAssignment<FailedValueCopy, FailingValue>();
    }
    SUBCASE("an allocation fails with values whose move may throw")
    {
        failCopyAssignment<oscpm_test::FailedAllocation, ValueWhoseMoveMayThrow>();
    }
    SUBCASE("a copy of a value whose move may throw throws")
    {
        failCopyAssignment<FailedValueCopy, ValueWhoseMoveMayThrow>();
    }
}

TEST_CASE("a move-only value type is stored and reached through visit")
{
    AddressSpace<std::unique_ptr<int>> space;
    REQUIRE(space.add(Address("/a"), std::make_unique<int>(1)));
    REQUIRE(space.add(Address("/b"), std::make_unique<int>(2)));
    space.visit("/*", [](std::string_view, std::unique_ptr<int>& value)
        { *value *= 10; });
    int sum = 0;
    space.visit([&](std::string_view, const std::unique_ptr<int>& value)
        { sum += *value; });
    CHECK(sum == 30);
}

TEST_CASE("a value type whose move may throw is stored and reached as any other is")
{
    static_assert(!std::is_nothrow_move_constructible_v<ValueWhoseMoveMayThrow>);
    AddressSpace<ValueWhoseMoveMayThrow> space;
    REQUIRE(space.add(Address("/b"), ValueWhoseMoveMayThrow(2)));
    REQUIRE(space.add(Address("/a"), ValueWhoseMoveMayThrow(1)));
    CHECK_FALSE(space.add(Address("/a"), ValueWhoseMoveMayThrow(9)));
    const Contents contents { { "/a", "1" }, { "/b", "2" } };
    REQUIRE(contentsOf(space) == contents);

    SUBCASE("find returns the value and null when there is none")
    {
        ValueWhoseMoveMayThrow* const found = space.find("/a");
        REQUIRE(found != nullptr);
        found->number = 10;
        const AddressSpace<ValueWhoseMoveMayThrow>& constSpace = space;
        const ValueWhoseMoveMayThrow* const constFound = constSpace.find("/a");
        REQUIRE(constFound != nullptr);
        CHECK(constFound->number == 10);
        CHECK(space.find("/c") == nullptr);
    }
    SUBCASE("visit passes the value and lets the visitor change it")
    {
        const oscpm::MatchResult result = space.visit("/*", [](std::string_view, ValueWhoseMoveMayThrow& value)
            { value.number *= 10; });
        CHECK(result.matched == 2);
        CHECK(contentsOf(space) == Contents { { "/a", "10" }, { "/b", "20" } });
    }
    SUBCASE("a copy has values of its own")
    {
        AddressSpace<ValueWhoseMoveMayThrow> copy(space);
        copy.find("/a")->number = 10;
        CHECK(contentsOf(space) == contents);
        CHECK(contentsOf(copy) == Contents { { "/a", "10" }, { "/b", "2" } });
    }
    SUBCASE("a moved space keeps its values")
    {
        const AddressSpace<ValueWhoseMoveMayThrow> taken(std::move(space));
        CHECK(contentsOf(taken) == contents);
    }
    SUBCASE("remove unregisters an address")
    {
        CHECK(space.remove(Address("/a")));
        CHECK(space.find("/a") == nullptr);
        CHECK(contentsOf(space) == Contents { { "/b", "2" } });
    }
}

TEST_CASE("remove, visit and find allocate nothing for a value type whose move may throw")
{
    AddressSpace<ValueWhoseMoveMayThrow> space;
    Addresses addresses;
    for (int i = 10; i < 50; ++i)
    {
        addresses.push_back("/m/" + std::to_string(i));
        REQUIRE(space.add(Address(addresses.back()), ValueWhoseMoveMayThrow(i)));
    }
    const Address middle(addresses[addresses.size() / 2]);
    const std::string_view first = addresses.front();

    const std::size_t before = oscpm_test::allocationCount();
    const bool removed = space.remove(middle);
    int sum = 0;
    const oscpm::MatchResult result = space.visit("/m/1?", [&](std::string_view, const ValueWhoseMoveMayThrow& value)
        { sum += value.number; });
    const ValueWhoseMoveMayThrow* const found = space.find(first);
    const std::size_t after = oscpm_test::allocationCount();

    CHECK(after == before);
    CHECK(removed);
    CHECK(result.matched == 10);
    CHECK(sum == 145);
    REQUIRE(found != nullptr);
    CHECK(found->number == 10);
}

template <typename Value>
void requireFindsThroughAnOverloadedAddressOperator()
{
    AddressSpace<Value> space;
    REQUIRE(space.add(Address("/a"), Value(1)));
    Value* const found = space.find("/a");
    REQUIRE(found != nullptr);
    CHECK(found->number == 1);
    const AddressSpace<Value>& constSpace = space;
    const Value* const constFound = constSpace.find("/a");
    REQUIRE(constFound != nullptr);
    CHECK(constFound->number == 1);
}

TEST_CASE("find returns the address of a value whose type overloads the address operator")
{
    SUBCASE("a type whose moves cannot throw")
    {
        static_assert(std::is_nothrow_move_constructible_v<OverloadsAddressOperator<false>>);
        requireFindsThroughAnOverloadedAddressOperator<OverloadsAddressOperator<false>>();
    }
    SUBCASE("a type whose move may throw")
    {
        static_assert(!std::is_nothrow_move_constructible_v<OverloadsAddressOperator<true>>);
        requireFindsThroughAnOverloadedAddressOperator<OverloadsAddressOperator<true>>();
    }
}

TEST_CASE("a copy of a space copies a value whose move may throw from a const reference")
{
    AddressSpace<CopiesFromConstOnly> space;
    REQUIRE(space.add(Address("/a"), CopiesFromConstOnly(1)));
    const AddressSpace<CopiesFromConstOnly> copy(space);
    const CopiesFromConstOnly* const found = copy.find("/a");
    REQUIRE(found != nullptr);
    CHECK(found->number == 1);
}

template <typename Container>
void requireStores()
{
    AddressSpace<Container> space;
    for (const int number : { 2, 1 })
    {
        Container container;
        container.insert(container.end(), number);
        REQUIRE(space.add(Address("/" + std::to_string(number)), std::move(container)));
    }
    Container* const found = space.find("/1");
    REQUIRE(found != nullptr);
    found->insert(found->end(), 10);
    std::vector<std::size_t> sizes;
    const oscpm::MatchResult result = space.visit("/*", [&](std::string_view, const Container& container)
        { sizes.push_back(container.size()); });
    CHECK(result.matched == 2);
    CHECK(sizes == std::vector<std::size_t> { 2, 1 });
    CHECK(space.remove(Address("/1")));
    CHECK(allAddresses(space) == Addresses { "/2" });
}

TEST_CASE("a standard container is a value type whether or not its move may throw")
{
    SUBCASE("std::unordered_set")
    {
        requireStores<std::unordered_set<int>>();
    }
    SUBCASE("std::set")
    {
        requireStores<std::set<int>>();
    }
    SUBCASE("std::list")
    {
        requireStores<std::list<int>>();
    }
    SUBCASE("std::deque")
    {
        requireStores<std::deque<int>>();
    }
}

TEST_CASE("a value type that is not move-assignable is stored and called")
{
    SUBCASE("a lambda's closure type")
    {
        int sum = 0;
        const auto handler = [&sum](int amount)
        { sum += amount; };
        AddressSpace<decltype(handler)> space;
        REQUIRE(space.add(Address("/h/1"), handler));
        REQUIRE(space.add(Address("/h/2"), handler));
        CHECK(space.dispatch("/h/*", 5).matched == 2);
        CHECK(sum == 10);
    }
    SUBCASE("a type with a const member")
    {
        struct ConstMember
        {
            const int number;
        };
        AddressSpace<ConstMember> space;
        REQUIRE(space.add(Address("/a"), ConstMember { 4 }));
        const ConstMember* const found = space.find("/a");
        REQUIRE(found != nullptr);
        CHECK(found->number == 4);
    }
}

TEST_CASE("a visitor reaches every matching handler without allocating")
{
    using Handler = std::function<void(int)>;
    static_assert(std::is_nothrow_move_constructible_v<Handler> && std::is_nothrow_move_assignable_v<Handler>);
    AddressSpace<Handler> handlers;
    std::vector<std::pair<std::string_view, int>> calls;
    for (const char* address : { "/synth/1/freq", "/synth/2/freq", "/synth/2/amp" })
    {
        REQUIRE(handlers.add(Address(address), [&calls, address](int argument)
            { calls.emplace_back(address, argument); }));
    }
    calls.reserve(8);
    const auto pass = [](std::string_view, Handler& handler)
    { handler(440); };
    const auto passConst = [](std::string_view, const Handler& handler)
    { handler(220); };

    const std::size_t before = oscpm_test::allocationCount();
    const oscpm::MatchResult wildcard = handlers.visit("/synth/*/freq", pass);
    const oscpm::MatchResult literal = handlers.visit("/synth/2/amp", pass);
    const oscpm::MatchResult absent = handlers.visit("/synth/3/freq", pass);
    const oscpm::MatchResult viaConst = std::as_const(handlers).visit("/synth/2/*", passConst);
    const std::size_t after = oscpm_test::allocationCount();

    CHECK(after == before);
    CHECK(wildcard.matched == 2);
    CHECK(literal.matched == 1);
    CHECK(absent.matched == 0);
    CHECK(viaConst.matched == 2);
    const std::vector<std::pair<std::string_view, int>> expected {
        { "/synth/1/freq", 440 }, { "/synth/2/freq", 440 }, { "/synth/2/amp", 440 }, { "/synth/2/amp", 220 }, { "/synth/2/freq", 220 }
    };
    CHECK(calls == expected);
}

TEST_CASE("dispatch calls every matching handler with the same arguments without allocating")
{
    using Handler = std::function<void(int, const std::string&)>;
    struct Call
    {
        std::string_view address;
        int argument;
        const std::string* name;
        bool nameIntact;
        bool operator==(const Call& other) const
        {
            return address == other.address && argument == other.argument && name == other.name && nameIntact == other.nameIntact;
        }
    };
    AddressSpace<Handler> handlers;
    std::vector<Call> calls;
    for (const char* address : { "/synth/1/freq", "/synth/2/freq", "/synth/2/amp" })
    {
        REQUIRE(handlers.add(Address(address), [&calls, address](int argument, const std::string& name)
            { calls.push_back(Call { address, argument, &name, name == "note" }); }));
    }
    calls.reserve(8);
    const std::string name = "note";

    const std::size_t before = oscpm_test::allocationCount();
    const oscpm::MatchResult wildcard = handlers.dispatch("/synth/*/freq", 440, name);
    const oscpm::MatchResult literal = handlers.dispatch("/synth/2/amp", 1, name);
    const oscpm::MatchResult absent = handlers.dispatch("/synth/3/freq", 0, name);
    const oscpm::MatchResult malformed = handlers.dispatch("/synth/[1/freq", 0, name);
    const oscpm::MatchResult viaConst = std::as_const(handlers).dispatch("/synth/2/*", 220, name);
    const std::size_t after = oscpm_test::allocationCount();

    CHECK(after == before);
    CHECK(wildcard.matched == 2);
    CHECK(literal.matched == 1);
    CHECK(absent.matched == 0);
    CHECK(malformed.matched == 0);
    CHECK(faults(malformed.error, PatternError::UnterminatedClass));
    CHECK(viaConst.matched == 2);
    const std::vector<Call> expected {
        { "/synth/1/freq", 440, &name, true }, { "/synth/2/freq", 440, &name, true }, { "/synth/2/amp", 1, &name, true },
        { "/synth/2/amp", 220, &name, true }, { "/synth/2/freq", 220, &name, true }
    };
    CHECK(calls == expected);

    calls.clear();
    std::string movable = "note";
    handlers.dispatch("/synth/*/freq", 880, std::move(movable));
    REQUIRE(calls.size() == 2);
    CHECK(calls[0].name == &movable);
    CHECK(calls[1].name == &movable);
    CHECK(calls[0].nameIntact);
    CHECK(calls[1].nameIntact);
}

TEST_CASE("dispatch hands every handler that takes an argument by value its own copy, even of an rvalue")
{
    using Handler = std::function<void(std::string)>;
    AddressSpace<Handler> handlers;
    std::vector<std::string> received;
    for (const char* address : { "/synth/1/freq", "/synth/2/freq" })
    {
        REQUIRE(handlers.add(Address(address), [&received](std::string name)
            { received.push_back(std::move(name)); }));
    }

    std::string name = "a name too long for the small string buffer";
    const std::string expected = name;
    const oscpm::MatchResult result = handlers.dispatch("/synth/*/freq", std::move(name));

    CHECK(result.matched == 2);
    CHECK(received == std::vector<std::string> { expected, expected });
}

TEST_CASE("dispatch calls a member function value on the object passed first, without allocating")
{
    struct Synth
    {
        float frequency = 0.0f;
        float amplitude = 0.0f;
        void setFrequency(float value)
        {
            frequency = value;
        }
        void setAmplitude(float value)
        {
            amplitude = value;
        }
        void report(std::vector<float>& values) const
        {
            values.push_back(frequency);
        }
    };
    AddressSpace<void (Synth::*)(float)> setters;
    REQUIRE(setters.add(Address("/synth/freq"), &Synth::setFrequency));
    REQUIRE(setters.add(Address("/synth/amp"), &Synth::setAmplitude));
    AddressSpace<void (Synth::*)(std::vector<float>&) const> reporters;
    REQUIRE(reporters.add(Address("/synth/report"), &Synth::report));
    Synth synth;
    std::vector<float> reported;
    reported.reserve(1);

    const std::size_t before = oscpm_test::allocationCount();
    const oscpm::MatchResult byReference = setters.dispatch("/synth/freq", synth, 440.0f);
    const oscpm::MatchResult byPointer = setters.dispatch("/synth/amp", &synth, 0.5f);
    const oscpm::MatchResult viaConst = std::as_const(reporters).dispatch("/synth/*", std::as_const(synth), reported);
    const std::size_t after = oscpm_test::allocationCount();

    CHECK(after == before);
    CHECK(byReference.matched == 1);
    CHECK(byPointer.matched == 1);
    CHECK(viaConst.matched == 1);
    CHECK(synth.frequency == 440.0f);
    CHECK(synth.amplitude == 0.5f);
    CHECK(reported == std::vector<float> { 440.0f });
}

TEST_CASE("visit and find allocate nothing")
{
    AddressSpace<int> space;
    Addresses addresses;
    for (int i = 0; i < 100; ++i)
    {
        addresses.push_back("/synth/" + std::to_string(i) + "/freq");
    }
    populate(space, addresses);
    AddressSpace<int, false> unmemoisedSpace;
    populate(unmemoisedSpace, addresses);
    std::size_t visited = 0;
    const auto count = [&](std::string_view, const int&)
    { ++visited; };

    const std::size_t before = oscpm_test::allocationCount();
    const oscpm::MatchResult literalResult = space.visit("/synth/42/freq", count);
    const oscpm::MatchResult wildcardResult = space.visit("/synth/?/freq", count);
    const oscpm::MatchResult wildcardAgainResult = space.visit("/synth/?/freq", count);
    const oscpm::MatchResult unmemoisedResult = unmemoisedSpace.visit("/synth/*/freq", count);
    space.visit(count);
    const oscpm::MatchResult malformedResult = space.visit("/synth/[4/freq", count);
    const oscpm::MatchResult absentResult = space.visit("/synth/42/gain", count);
    const oscpm::MatchResult absentAgainResult = space.visit("/synth/42/gain", count);
    const int* const found = space.find("/synth/42/freq");
    const int* const notFound = space.find("/synth/42/gain");
    const std::size_t after = oscpm_test::allocationCount();

    CHECK(after == before);
    CHECK(visited == 1 + 10 + 10 + 100 + 100);
    CHECK(literalResult.matched == 1);
    CHECK(wildcardResult.matched == 10);
    CHECK(wildcardAgainResult.matched == 10);
    CHECK(unmemoisedResult.matched == 100);
    CHECK(malformedResult.matched == 0);
    CHECK(malformedResult.error.has_value());
    CHECK(absentResult.matched == 0);
    CHECK(absentAgainResult.matched == 0);
    CHECK(found != nullptr);
    CHECK(notFound == nullptr);
}

TEST_CASE("every well-formed corpus pattern is delivered exactly as matches says")
{
    AddressSpace<int> space;
    std::set<std::string> registered;
    std::vector<std::string> patterns;
    std::vector<oscpm_test::CorpusCase> malformed;
    for (const oscpm_test::CorpusCase& corpusCase : oscpm_test::loadCorpus(OSCPM_CORPUS_PATH))
    {
        const oscpm::Expected<Address, oscpm::AddressError> candidate = Address::parse(corpusCase.address);
        if (candidate && registered.count(corpusCase.address) == 0 && space.add(*candidate, 0))
        {
            registered.insert(corpusCase.address);
        }
        if (Pattern::parse(corpusCase.pattern))
        {
            patterns.push_back(corpusCase.pattern);
        }
        else if (corpusCase.expectation == oscpm_test::Expectation::MalformedPattern)
        {
            malformed.push_back(corpusCase);
        }
    }
    REQUIRE(space.size() == registered.size());
    REQUIRE_FALSE(malformed.empty());
    for (const std::string& pattern : patterns)
    {
        INFO("pattern " << pattern);
        const Addresses expected = expectedMatches(registered, pattern);
        oscpm::MatchResult result { 0, std::nullopt };
        CHECK(visitAddresses(space, pattern, result) == expected);
        CHECK(result.matched == expected.size());
        CHECK_FALSE(result.error.has_value());
    }
    for (const oscpm_test::CorpusCase& corpusCase : malformed)
    {
        INFO("corpus line " << corpusCase.line << ": " << corpusCase.text);
        oscpm::MatchResult result { 0, std::nullopt };
        CHECK(visitAddresses(space, corpusCase.pattern, result).empty());
        CHECK(result.matched == 0);
        REQUIRE(result.error.has_value());
        CHECK(std::string(oscpm::toString(*result.error)) == corpusCase.errorName);
    }
}
