/* Part of oscpm
 *
 * SPDX-FileCopyrightText: 2026 Jamie Bullock
 * SPDX-License-Identifier: Zlib
 */

#include "cursor_matcher.h"
#include "faults.h"

#include <oscpm/oscpm.h>

#include <doctest/doctest.h>

#include <chrono>
#include <cstddef>
#include <ostream>
#include <string>
#include <string_view>

using oscpm::match;
using oscpm::Pattern;
using oscpm::PatternError;
using oscpm_test::faults;

namespace
{

template <typename Function>
double secondsTaken(Function&& function)
{
    const auto start = std::chrono::steady_clock::now();
    function();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

constexpr double kGenerousSeconds = 5.0;
constexpr std::size_t kNumAddressRepeats = 200;

struct SlowMatchCase
{
    std::string_view description;
    std::string pattern;
    std::string address;
};

std::string repeated(std::string_view text, std::size_t numRepeats)
{
    std::string result;
    for (std::size_t i = 0; i < numRepeats; ++i)
    {
        result += text;
    }
    return result;
}

std::string longPartAddress()
{
    return "/" + repeated("a", kNumAddressRepeats) + "c";
}

SlowMatchCase manyStars()
{
    return { "many stars", "/" + repeated("*a", 20) + "*b", longPartAddress() };
}

SlowMatchCase manyBraceLists()
{
    return { "many brace lists", "/" + repeated("{a,aa}", 40) + "b", longPartAddress() };
}

SlowMatchCase manyEmptyBraceMembers()
{
    return { "a brace list with 250 empty members", "/{" + repeated(",", 250) + "}b", longPartAddress() };
}

SlowMatchCase manyDescendantOperators()
{
    return { "many // operators", repeated("//a", 20) + "//b", repeated("/a", kNumAddressRepeats) + "/c" };
}

}

TEST_CASE("every pattern construct is matched at compile time")
{
    static_assert(match("/synth/1/freq", "/synth/1/freq"));
    static_assert(!match("/synth/1/freq", "/synth/1/fre"));
    static_assert(match("/x?y", "/x1y"));
    static_assert(!match("/x?y", "/x/y"));
    static_assert(match("/a*b*c", "/axxbyyc"));
    static_assert(!match("/a*", "/a/b"));
    static_assert(match("/[a-c-e]", "/-"));
    static_assert(!match("/[z-a]", "/m"));
    static_assert(match("/[!a-z]", "/1"));
    static_assert(match("/[!]", "/a"));
    static_assert(!match("/[]", "/a"));
    static_assert(match("/{ab,a}c", "/ac"));
    static_assert(match("/x{a,}", "/x"));
    static_assert(match("//gain", "/synth/1/osc/2/gain"));
    static_assert(match("/a//b//c", "/a/x/b/y/c"));
    static_assert(!match("/a//c", "/ab/c"));
    static_assert(match("/a///", "/a/b/c"));
    static_assert(match("//", "/a"));
    static_assert(!match("/a/", "/a"));
    static_assert(!match("/", ""));
    static_assert(!match("/a", "a"));
}

TEST_CASE("a malformed pattern matches nothing")
{
    static_assert(!match("", ""));
    static_assert(!match("/[a", "/[a"));
    static_assert(!match("/{a/b}", "/a/b"));
}

TEST_CASE("an address part longer than the supported length never matches")
{
    const std::string longest(oscpm::kMaxAddressPartLength, 'a');
    const std::string tooLong(oscpm::kMaxAddressPartLength + 1, 'a');
    CHECK(match("/" + longest, "/" + longest));
    CHECK(match("/*", "/" + longest));
    CHECK_FALSE(match("/" + tooLong, "/" + tooLong));
    CHECK_FALSE(match("/*", "/" + tooLong));
}

TEST_CASE("shapeOf classifies a part by its stars and brace lists and counts its tokens against a budget")
{
    const auto shapeOf = [](std::string_view text, std::size_t maxTokens = oscpm::kMaxAddressPartLength)
    { return oscpm::detail::shapeOf(text, oscpm::detail::firstOpener(text), maxTokens); };
    CHECK(shapeOf("a?b").isDirect);
    CHECK(shapeOf("a*b").isDirect);
    CHECK(shapeOf("[ab]c").isDirect);
    CHECK(shapeOf("[a][b]").isDirect);
    CHECK(shapeOf("[!]a").isDirect);
    CHECK_FALSE(shapeOf("a*b*c").isDirect);
    CHECK_FALSE(shapeOf("a{b,c}").isDirect);
    CHECK(shapeOf("a*bc").star == 1);
    CHECK(shapeOf("a*bc").numTokensBeforeStar == 1);
    CHECK(shapeOf("a*bc").numTokensAfterStar == 2);
    CHECK(shapeOf("ab[c]?*[d]").numTokensBeforeStar == 4);
    CHECK(shapeOf("ab[c]?*[d]").numTokensAfterStar == 1);
    CHECK_FALSE(shapeOf("ab?c", 4).exceedsPart);
    CHECK(shapeOf("ab?c", 3).exceedsPart);
    CHECK(shapeOf("ab*cd", 3).exceedsPart);
    CHECK(shapeOf("[a]?{b,c}", 1).exceedsPart);
    CHECK_FALSE(shapeOf("[a]{b,c}d", 1).exceedsPart);
    CHECK_FALSE(shapeOf("a*", 0).exceedsPart);
}

TEST_CASE("matchParsed agrees with matching one part at a time on empty parts and missing slashes")
{
    const char* const texts[] = { "", "/", "//", "///", "/a", "/a/", "/a//", "//a", "/a/b", "/a//b", "/a/b/", "a", "a/b" };
    for (const char* pattern : texts)
    {
        for (const char* address : texts)
        {
            INFO("pattern \"" << pattern << "\" address \"" << address << "\"");
            CHECK(oscpm::detail::matchParsed(pattern, address) == oscpm_test::matchWithCursors(pattern, address));
        }
    }
}

TEST_CASE("a wildcard pattern longer than the supported length is reported and matches nothing")
{
    CHECK(oscpm::kMaxPatternLength == 256);
    const std::string address = "/" + std::string(oscpm::kMaxAddressPartLength, 'a');
    const std::string longest = "/*" + address.substr(2);
    const std::string tooLong = longest + "a";
    REQUIRE(longest.size() == oscpm::kMaxPatternLength);
    CHECK(Pattern::parse(longest));
    CHECK(match(longest, address));
    CHECK(faults(Pattern::parse(tooLong), PatternError::PatternTooLong));
    CHECK_FALSE(match(tooLong, address));
    const std::string many = "/" + std::string(oscpm::kMaxPatternLength, 'a');
    for (const std::string& wildcard : { many + "?", many + "*", many + "[a]", many + "{a}", many + "//a", "//" + many })
    {
        INFO("pattern " << wildcard.substr(wildcard.size() - 4));
        CHECK(faults(Pattern::parse(wildcard), PatternError::PatternTooLong));
    }
}

TEST_CASE("a literal pattern longer than the wildcard limit parses and matches")
{
    std::string literal;
    while (literal.size() <= oscpm::kMaxPatternLength)
    {
        literal += "/" + std::string(200, 'a');
    }
    CHECK(Pattern::parse(literal));
    CHECK(match(literal, literal));
    CHECK_FALSE(match(literal, literal + "c"));
}

TEST_CASE("a fault before the length limit is reported ahead of the length")
{
    CHECK(faults(Pattern::parse("/[" + std::string(2000, 'a')), PatternError::UnterminatedClass));
    CHECK(faults(Pattern::parse("/" + std::string(100, 'a') + "{" + std::string(2000, 'a')), PatternError::UnterminatedBraces));
    CHECK(faults(Pattern::parse("/" + std::string(1000, 'a') + "[" + std::string(100, 'b') + "]"), PatternError::PatternTooLong));
    CHECK(faults(Pattern::parse("/" + std::string(1100, 'a') + "["), PatternError::PatternTooLong));
}

TEST_CASE("every construct matches a part either side of each multiple of 64 bytes up to the limit")
{
    const std::size_t lengths[] = { 62, 63, 64, 65, 127, 128, 191, 192, 254, 255 };
    for (const std::size_t length : lengths)
    {
        INFO("part length " << length);
        const std::string part(length, 'a');
        const std::string lastByteDiffers = std::string(length - 1, 'a') + "b";
        const std::string allButLast(length - 1, 'a');
        const std::string allButLastTwo(length - 2, 'a');
        for (const std::string& pattern : { "/" + allButLast + "?", std::string("/*a"), "/" + allButLast + "[a-c]", "/" + allButLast + "{x,a}", std::string("/*a*"), "/" + allButLastTwo + "*a" })
        {
            INFO("pattern " << pattern);
            if (pattern.size() > oscpm::kMaxPatternLength)
            {
                CHECK(faults(Pattern::parse(pattern), PatternError::PatternTooLong));
            }
            else
            {
                CHECK(match(pattern, "/" + part));
            }
        }
        CHECK_FALSE(match("/*a", "/" + lastByteDiffers));
        CHECK_FALSE(match("/" + allButLast + "[!b]", "/" + lastByteDiffers));
        CHECK_FALSE(match("/" + allButLast + "{x,a}", "/" + lastByteDiffers));
        CHECK_FALSE(match("/" + allButLast + "??", "/" + part));
    }
}

TEST_CASE("a pattern with many ways to match a prefix parses and fails to match in bounded time")
{
    const SlowMatchCase cases[] = { manyStars(), manyBraceLists(), manyEmptyBraceMembers(), manyDescendantOperators() };
    for (const SlowMatchCase& slow : cases)
    {
        INFO(slow.description);
        REQUIRE(Pattern::parse(slow.pattern));

        bool result = true;
        const double seconds = secondsTaken([&]
            { result = match(slow.pattern, slow.address); });
        CHECK_FALSE(result);
        CHECK(seconds < kGenerousSeconds);
    }
}

TEST_CASE("a wildcard pattern of one word's length matches at run time")
{
    CHECK(match("/{ab,c}*", "/abc"));
    CHECK_FALSE(match("/{ab,c}*", "/b"));
}
