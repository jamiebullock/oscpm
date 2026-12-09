# oscpm

Header-only C++17 OpenSoundControl (OSC) pattern matching and address space.

[![CI](https://github.com/jamiebullock/oscpm/actions/workflows/ci.yml/badge.svg?branch=develop)](https://github.com/jamiebullock/oscpm/actions/workflows/ci.yml)
[![Latest tag](https://img.shields.io/github/v/tag/jamiebullock/oscpm?sort=semver&label=tag)](https://github.com/jamiebullock/oscpm/tags)
[![Licence](https://img.shields.io/github/license/jamiebullock/oscpm?label=licence)](LICENSE)

## Features

- **Compliant:** full [OSC 1.0](https://opensoundcontrol.stanford.edu/spec-1_0.html) pattern syntax (`?`, `*`, `[...]`, `{a,b}`) plus the [OSC 1.1](https://opensoundcontrol.stanford.edu/spec-1_1.html) `//` operator
- **Address space:** register handlers or values, then `visit` or `dispatch` every match of a received pattern, with repeated patterns served from a memo
- **Allocation-free, non-throwing** matching and dispatch, usable on a real-time thread
- **Bounded time:** at most pattern length x address length whatever the pattern; no backtracking within a part, no recursion
- **Fixed stack:** every buffer sized at compile time, independent of the pattern, the address and the number of registered addresses
- **Strict validation:** a malformed pattern or address is reported as a `PatternError` or `AddressError`, never matched by accident
- **`constexpr` parsing and matching:** a literal that does not parse is a compile error
- **Header-only, C++17, standard library only:** builds on Linux, macOS, Windows and Arduino cores ([Supported Platforms](#supported-platforms))

oscpm pairs well with any packet library that leaves matching to the caller: [oscpp](https://github.com/kaoskorobase/oscpp), [oscpack](https://github.com/RossBencina/oscpack), [tinyosc](https://github.com/mhroth/tinyosc), and [MicroOsc](https://github.com/thomasfredericks/MicroOsc). See [Integration Examples](#integration-examples).

## Matching
In the simple case a match can be checked by passing the pattern and the address as two `std::string_view`:

```cpp
#include <oscpm/pattern.h>

oscpm::match("/synth/*/freq", "/synth/1/freq"); // true
oscpm::match("/synth//freq", "/synth/1/osc/freq"); // true (OSC 1.1 syntax)
oscpm::match("/synth/[1-3]/{freq,amp}", "/synth/2/amp"); // true
oscpm::match("/synth/*/freq", "/1/synth/freq"); // false (no match found)
oscpm::match("synth/*/freq", "1/synth/freq"); // false (address and pattern are not valid)
```

## Patterns
A pattern that will be matched many times can be validated once and kept as a `Pattern` object. This has the following advantages:
- A malformed pattern is reported as a `PatternError` so the caller can distinguish an invalid pattern from a non-match
- For `constexpr` patterns, validity can be checked at compile time
- Matching with `Pattern::matches()` is faster than `oscpm::match()` because the pattern is validated once, and patterns without wildcards reduce to a plain string comparison

A `Pattern` is constructed from text the program controls, and aborts if the text is malformed. For text from outside the program, `Pattern::parse()` returns the fault as a value instead:

```cpp
constexpr oscpm::Pattern pattern("/synth/*/{freq,amp}"); // a malformed literal fails to compile
static_assert(pattern.matches(oscpm::Address("/synth/12/amp")));

if (const auto result = oscpm::Pattern::parse(text))
{
    result->matches(address); // an oscpm::Address
}
else
{
    oscpm::toString(result.error()); // UnterminatedClass for "/synth/[1-3"
}
```

## Addresses
Similar to `Pattern`, `Address` is a validated OSC address:
- A malformed address is reported as an `AddressError`, one of the faults under [Malformed Addresses](#malformed-addresses)
- For `constexpr` addresses, validity can be checked at compile time
- `Pattern::matches()` takes an `Address`, so a pattern is only ever matched against a well-formed address

```cpp
#include <oscpm/address.h>
#include <oscpm/pattern.h>
#include <oscpp/client.hpp>

constexpr oscpm::Address address("/synth/1/freq"); // a malformed literal fails to compile
static_assert(oscpm::Pattern("/synth/*/freq").matches(address));

// Validate e.g. a user-typed address
if (const auto result = oscpm::Address::parse(userAddress))
{
    packet.openMessage(userAddress.c_str(), 1).float32(value).closeMessage();
}
else
{
    showError(oscpm::toString(result.error())); // IllegalByte for "/mixer/ch 1/gain"
}
```

## Address Space

`AddressSpace<T>` associates OSC addresses with values of type `T`. Depending on the type chosen for `T`, an OSC method can correspond to a callback function or a parameter the address space itself manages.

`visit` and `dispatch` take the pattern as text and return a `MatchResult` holding:
- `matched`, the number of values visited or called
- `error`, the `PatternError` when the pattern was malformed

### Registering Callbacks

In the common form:
- The caller registers a callback for each OSC address
- An OSC message is dispatched to the address space
- Each callback whose address matches the message's address pattern is called with the message as an argument

The mixer example below shows this:

```cpp
// A message received from the OSC client, e.g. { "/mixer/*/gain", 0.5f } or { "/mixer/3/mute", 1.0f }
struct Message
{
  std::string_view addressPattern;
  float argument;
};

// In a real application this would read the next incoming message
bool receive(Message& message);

// Application-side struct to hold the live channel settings
struct Channel
{
  float gain = 0.0f;
  bool mute = false;
};

int main()
{
  std::array<Channel, 8> channels;
  oscpm::AddressSpace<std::function<void(const Message&)>> handlers;

  // Add a gain and a mute handler for each channel
  for (std::size_t index = 0; index < channels.size(); ++index)
  {
      Channel& channel = channels[index];
      const std::string prefix = "/mixer/" + std::to_string(index + 1);
      
      handlers.add(oscpm::Address(prefix + "/gain"), [&channel](const Message& message) { channel.gain = message.argument; });
      handlers.add(oscpm::Address(prefix + "/mute"), [&channel](const Message& message) { channel.mute = message.argument != 0.0f; });
  }

  // The main receive loop
  Message message;
  while (receive(message))
  {
      // Dispatch the OSC message to every method whose address matches the received pattern, invoking the corresponding handler on each match
      const oscpm::MatchResult result = handlers.dispatch(message.addressPattern, message);
      if (result.error)
      {
          std::cerr << "malformed pattern " << message.addressPattern << ": " << oscpm::toString(*result.error) << '\n';
      }
      else if (result.matched == 0)
      {
          std::cerr << "no channel at " << message.addressPattern << '\n';
      }
  }

  // Print the new values set by the handlers
  for (std::size_t index = 0; index < channels.size(); ++index)
  {
      std::cout << index + 1 << ' ' << channels[index].gain << (channels[index].mute ? " muted" : "") << '\n';
  }
  return 0;
}
```

### Registering Parameters

In the alternative form, the address space stores the parameters directly.

This suits applications where:
- Each address has a value of the same kind
- Only the latest value is needed, not every intermediate one

Used as follows:
- The caller registers a _value_ for each OSC address
- A visitor is called for each address matching an incoming OSC pattern
- The visitor can then set or get the value

The lighting rig example below shows this:

```cpp
// A message received from the lighting console, e.g. { "/light/0[1-4]/level", 0.75f } or { "/light/*/level", 0.0f }
struct LevelMessage
{
  char addressPattern[64];
  float level;
};

// A lock-free single-producer single-consumer queue: the network thread pushes each received message and the output thread pops them
template <typename T>
class SpscQueue
{
public:
  bool push(const T& message);
  bool pop(T& message);
};

SpscQueue<LevelMessage> received;

// Called from the output thread on each frame
void outputFrame(oscpm::AddressSpace<float>& levels)
{
  // For each message received since the last frame, set every level whose address matches its pattern
  LevelMessage message;
  while (received.pop(message))
  {
      levels.visit(message.addressPattern, [&message](std::string_view, float& level)
          { level = message.level; });
  }

  // Read one level back by its address
  std::cout << "dimmer 3: " << *levels.find("/light/03/level") << '\n';

  // Or read every level in address order to build the frame
  levels.visit([](std::string_view address, float level)
      { std::cout << address << ' ' << level << '\n'; });
}

int main()
{
  constexpr std::size_t numDimmers = 24;
  oscpm::AddressSpace<float> levels;

  // Add a level for each dimmer, before either thread starts
  for (std::size_t dimmer = 1; dimmer <= numDimmers; ++dimmer)
  {
      char text[32];
      std::snprintf(text, sizeof text, "/light/%02zu/level", dimmer);
      levels.add(oscpm::Address(text), 0.0f);
  }

  // Start the network thread, which pushes each received message, and the output thread, which calls outputFrame(levels) on its frame timer
  return 0;
}
```

## Choosing a Call

Each entry point suits a different shape of program:
- `oscpm::match` for a pattern and an address that are each used once. It validates both and parses the pattern on every call, and it answers `false` for a malformed input as for a miss
- `Pattern` for a pattern matched against many addresses, and `Address` for an address matched against many patterns. Validation and parsing are paid once
- `AddressSpace` for a receiver that routes messages to registered addresses:
    * A literal address, or a pattern in the memo, is looked up without being matched against the registered addresses
    * Any other pattern is matched against every registered address
    * The memo keeps the matches of a bounded number of patterns until the next `add` or `remove`, and a repeating stream of patterns that fit in it is matched once per change to the space

An `AddressSpace` allocates its memo when it is constructed: 280,576 bytes with the default template arguments on a 64-bit target. A target without that much memory can use either:
- `AddressSpace<T, false>`, which has no memo and allocates nothing until the first `add`. It matches a wildcard pattern against every registered address each time
- `Pattern::matches`, for a device that tests each message against a few patterns or addresses of its own

## Integration Examples

### oscpp

[oscpp](https://github.com/kaoskorobase/oscpp) hands each message to the caller as an `OSCPP::Server::Message`, whose `address()` is the pattern to dispatch.

```cpp
#include <oscpm/address_space.h>
#include <oscpp/server.hpp>

#include <functional>

using Handler = std::function<void(const OSCPP::Server::Message&)>;

void setFrequency(const OSCPP::Server::Message& message)
{
    synth.setFrequency(OSCPP::Server::ArgStream(message.args()).float32());
}

oscpm::AddressSpace<Handler> methods;
methods.add(oscpm::Address("/synth/freq"), setFrequency);

// for each OSCPP::Server::Message received
methods.dispatch(message.address(), message); // A message with address "/synth/*" calls setFrequency()
```

### oscpack

[oscpack](https://github.com/RossBencina/oscpack) delivers messages through a subclass of `osc::OscPacketListener`, which also unpacks bundles. `Handler` is a `std::function<void(const osc::ReceivedMessage&)>`.

```cpp
#include <osc/OscPacketListener.h>

void setFrequency(const osc::ReceivedMessage& message)
{
    float frequency;
    message.ArgumentStream() >> frequency >> osc::EndMessage;
    synth.setFrequency(frequency);
}

class Listener : public osc::OscPacketListener
{
    void ProcessMessage(const osc::ReceivedMessage& message, const IpEndpointName&) override
    {
        methods.dispatch(message.AddressPattern(), message); // A message with address "/synth/*" calls setFrequency()
    }
};
```

### tinyosc

[tinyosc](https://github.com/mhroth/tinyosc) is a C library that parses a datagram in place. Because a `tosc_message` is a read cursor over the arguments, each method takes its own copy and reads from the first argument. `Handler` is a `std::function<void(tosc_message)>`.

```cpp
#include <tinyosc.h>

void setFrequency(tosc_message message)
{
    synth.setFrequency(tosc_getNextFloat(&message));
}

// for each datagram of length bytes received into buffer
tosc_message message;
if (tosc_parseMessage(&message, buffer, length) == 0)
{
    methods.dispatch(tosc_getAddress(&message), message); // A message with address "/synth/*" calls setFrequency()
}
```

### MicroOsc

[MicroOsc](https://github.com/thomasfredericks/MicroOsc) is an Arduino library that receives over UDP or SLIP serial and calls a plain function for each message. As with tinyosc, each method takes a copy because a `MicroOscMessage` is a read cursor. `Handler` is a function pointer, `void (*)(MicroOscMessage)`.


```cpp
#include <MicroOscSlip.h>

MicroOscSlip<128> osc(&Serial);

void setFrequency(MicroOscMessage message)
{
    synth.setFrequency(message.nextAsFloat());
}

void onMessage(MicroOscMessage& message)
{
    methods.dispatch(message.getOscAddress(), message); // A message with address "/synth/*" calls setFrequency()
}

void loop()
{
    osc.onOscMessageReceived(onMessage);
}
```

## Matching Rules

- A pattern and an address are split into parts on `/`
- For a match:
    * Both must have the same number of parts, except where `//` applies
    * Comparison is by byte and case-sensitive
    * Each pattern part must match the address part in the same position, by these rules:
    
| Syntax | Meaning | Example | Matches | Does not match |
| --- | --- | --- | --- | --- |
| `?` | any one byte | `/synth/?` | `/synth/1` | `/synth/10` |
| `*` | any run of zero or more bytes | `/synth*` | `/synth`, `/synth1` | `/synth/1` |
| `[abc]`, `[a-z]` | one byte from the class; `a-z` is an inclusive ASCII range | `/synth/[1-3]` | `/synth/2` | `/synth/4` |
| `[!abc]` | one byte not in the class | `/synth/[!1-3]` | `/synth/4` | `/synth/2` |
| `{foo,bar}` | exactly one of the listed strings, taken literally | `/synth/{freq,amp}` | `/synth/amp` | `/synth/pan` |
| `//` | zero or more whole parts | `/a//c` | `/a/c`, `/a/b/c` | `/ab/c` |
| anything else | itself | `/synth` | `/synth` | `/Synth` |

Patterns and addresses are ASCII, as the OSC 1.0 specification requires. A received pattern with a byte above 0x7F, such as `"/caf\xC3\xA9"` (an accented e in UTF-8):
- answers `false` from `match`
- fails with `IllegalByte` from `visit` and `dispatch`, unless the scan reaches another fault first, such as an unterminated class

`Address::parse` refuses an address with such a byte, so none can be registered.

Where the [OSC 1.0 specification](https://opensoundcontrol.stanford.edu/spec-1_0.html) leaves a case open, oscpm does the following.

### Parts and Slashes

- A wildcard, class or brace list never matches `/`: `/a*` does not match `/a/b`.
- A run of two or more slashes anywhere is one `//`, and the part before it must match whole:

  | Pattern | Matches |
  | --- | --- |
  | `//a` | `a` at any depth: `/a`, `/x/a`, `/x/y/a` |
  | `/a///b` | whatever `/a//b` matches |
  | `/a//` | `/a` and every address below it |
  | `//` | every address |

- A pattern ending in a single `/` matches no address, since an address ending in `/` is [malformed](#malformed-addresses). `/a/` and `/` are two such patterns.

### Classes

A `-` between two characters is a range. First or last, it is a member. Only a leading `!` negates.

| Class | Matches |
| --- | --- |
| `[--a]` | one byte in the range `-` to `a` |
| `[a-]`, `[-a]` | `a` or `-` |
| `[a-c-e]` | one byte in the range `a` to `c`, or `-`, or `e` |
| `[z-a]` | nothing: a reversed range is empty |
| `[]` | nothing |
| `[!]` | any one byte |
| `[a!]` | `a` or `!` |

### Brackets and Braces

- Following an opening `[`, the first `]` closes it
- Following an opening `{`, the first `}` closes it
- Inside `{` and `}`:
    * Every byte is literal and `,` always delimits, so `{a,{b,c}}` is the members `a`, `{b` and `c` followed by a literal `}`
    * An empty member matches the empty string: `{a,}` matches `a` or nothing
- Inside `[` and `]`:
    * Every byte is a member except a leading `!` and a `-` between two bytes
    * `[a*]b]` is the class `a` or `*` followed by the literals `b` and `]`

### Other Bytes

The following are treated as literals:
- `#`, space, and all control characters except null
- `]`, `}`, and `,` outside a class or brace list

None of the above bytes are valid in a well-formed address, so they never match:
- `/a b` matches no address
- `/a}` matches no address
  
Inside a class or brace list, only the member containing the byte is excluded:
- `/{a b,c}` matches `/c`
- `/[a ]` matches `/a`

### Malformed Patterns

`Pattern::parse()` rejects these patterns, and the `Pattern` constructor aborts on them:

| Fault | `PatternError` |
| --- | --- |
| no leading `/` | `MissingLeadingSlash` |
| a `[` with no `]` before the next `/` | `UnterminatedClass` |
| a `{` with no `}` before the next `/` | `UnterminatedBraces` |
| a null or a byte above 0x7F | `IllegalByte` |
| a wildcard, class, brace list or `//` in a pattern longer than `kMaxPatternLength` | `PatternTooLong` |

### Malformed Addresses

`Address::parse()` rejects these addresses, and the `Address` constructor aborts on them:

| Fault | `AddressError` |
| --- | --- |
| no leading `/` | `MissingLeadingSlash` |
| a final `/`, including the bare `/` | `TrailingSlash` |
| two adjacent slashes | `EmptyPart` |
| a byte outside printable ASCII, or one of `space`, `#`, `*`, `,`, `?`, `[`, `]`, `{`, `}` | `IllegalByte` |
| a part longer than `kMaxAddressPartLength` | `PartTooLong` |

### Conformance Corpus

[`corpus/matching.txt`](corpus/matching.txt) is the executable record of the rules in this section:
- It has one case per line, in a plain-text format other implementations can reuse
- The test suite replays it
- It has no case for the two length limits, or for a null or a control character in a pattern. The unit tests cover those

## Guarantees

Nothing in the library allocates except `AddressSpace` construction, copying and `add`.

Nothing in the library calls `std::abort` except:
- the `Address` and `Pattern` constructors on malformed text
- `Expected` dereferenced while holding an error, or `Expected::error` called while holding a value
- in a build without `NDEBUG`, the assertions in `AddressSpace::add` and `AddressSpace::remove`

`match`, `Pattern::parse`, `Pattern::matches` and `Address::parse`:
- never throw, and are declared `noexcept`
- have execution time bounded by the product of the pattern and address lengths
- have stack size fixed at compile time
- are `constexpr`, so a fixed pattern can be parsed or matched at compile time

`AddressSpace<T>` needs a move-constructible `T`. It stores a `T` in an allocation of its own, made by `add`, when either:
- its move construction or move assignment may throw
- it is not move-assignable

An `AddressSpace` is not safe for concurrent use. Calls on one space from more than one thread need synchronisation by the caller, `const` calls included:
- in a space with a memo, a `const` `visit` or `dispatch` writes its result to the memo
- every `visit` and `dispatch` counts the visits in progress

`AddressSpace::add`:
- leaves the space unchanged when it throws
- when it registers the address, takes time at least proportional to the number of registered addresses

`AddressSpace::remove`:
- never throws, and is declared `noexcept`
- when it removes the address, takes time at least proportional to the number of registered addresses

`AddressSpace::find`:
- never throws, and is declared `noexcept`
- has execution time bounded by the address length multiplied by the number of registered addresses
- has stack size fixed at compile time

`AddressSpace::visit` and `AddressSpace::dispatch`:
- only propagate exceptions thrown by the visitor or handler they call
- have execution time bounded by the pattern match time multiplied by the number of registered addresses
- have stack size fixed at compile time
- look up a literal or memoised pattern without matching it against the registered addresses

The slowest pattern found for its length is `//*{`, then empty members up to a final `}`, such as `//*{,,,}`. It matches every registered address, so a space with more addresses than its `InlineResults` does not keep its matches and takes this time on every `visit`. oscpm-bench builds it in `longestDispatchPattern` in `src/space.cpp`. One `visit` of it into the 1,856 addresses of the [Performance](#performance) space takes, on an Apple M4:
- 33 ms at 256 bytes, `kMaxPatternLength`
- 8.2 ms at 64 bytes

The time grows about in proportion to the length of the pattern. A receiver with a shorter deadline can refuse a pattern longer than its addresses need before it calls `visit` or `dispatch`. [Embedded Use](#embedded-use) gives the times on a microcontroller.

CI runs the test suite and [conformance corpus](#conformance-corpus) under `AddressSanitizer` and `UndefinedBehaviorSanitizer` on every pull request to `develop` and every push to it. A passing run means the sanitizers reported none of the following on the tested code paths:
- an out-of-bounds or use-after-free memory access
- undefined behaviour of a kind `UndefinedBehaviorSanitizer` checks

## CMake Setup

With CMake 3.26 or later, any of these provides the target `oscpm::oscpm`:

- **FetchContent**, pinned to one of the [release tags](https://github.com/jamiebullock/oscpm/tags):

  ```cmake
  include(FetchContent)
  FetchContent_Declare(oscpm
      GIT_REPOSITORY https://github.com/jamiebullock/oscpm.git
      GIT_TAG        <tag>)
  FetchContent_MakeAvailable(oscpm)
  target_link_libraries(app PRIVATE oscpm::oscpm)
  ```

- **`find_package`** after `cmake --install`, which installs the headers and a package configuration file
- **`add_subdirectory`** on a checkout or a vendored copy

A version passed to `find_package` is satisfied only by an install of the same minor version while the major version is 0, and by one of the same major version from 1.0.

Without CMake, put `include/` on the include path. `oscpm/oscpm.h` includes every public header. Nothing under `oscpm/detail/` is public API.

## Supported Platforms

| Platform | Toolchain | Checked |
| --- | --- | --- |
| Linux | GCC, Clang | built and tested in CI |
| macOS | AppleClang | built and tested in CI |
| Windows | MSVC | built and tested in CI |
| Linux on 32-bit ARM, and on big-endian s390x | GCC 13 cross compilers | tested under `qemu-user` at v0.12.0, 2026-12-08 |
| ESP32 | `esp32:esp32` core | compiled in CI, and the conformance corpus run on a board in CI |
| ESP8266 | `esp8266:esp8266` core | compiled in CI |
| Raspberry Pi Pico | `rp2040:rp2040` core | compiled in CI |
| Raspberry Pi Pico 2 | `rp2040:rp2040` core | compiled by hand at v0.12.0, 2026-12-08 |
| STM32 Nucleo F401RE | `STMicroelectronics:stm32` core | compiled by hand at v0.12.0, 2026-12-08 |
| Teensy LC, Teensy 4.1 | `teensy:avr` core | compiled by hand at v0.12.0, 2026-12-08 |
| Arduino Giga R1, Arduino UNO Q | `arduino:zephyr_main` and `arduino:zephyr` cores | compiled by hand at v0.12.0, 2026-12-08 |
| Adafruit Feather nRF52840 | `adafruit:nrf52` core, with `-std=gnu++17` and `-lstdc++` | compiled by hand at v0.12.0, 2026-12-08 |

CI builds on every pull request to `develop` and every push to it. A push to `develop` runs the corpus on the ESP32. One run goes at a time, and a newer push replaces a run still waiting.

Each Arduino row compiles the sketch in `tests/arduino` at the core's default flags, apart from the one whose core defaults to an earlier C++ standard. The sketch's address space is an `AddressSpace<float, false>`, which has no memo.

With GCC's standard library, oscpm needs libstdc++ 8 or later. The Arduino cores built on GCC 7 (`arduino:renesas_uno` and `arduino:samd`) do not compile it.

## Embedded Use

On a microcontroller:
- use `AddressSpace<T, false>`, which has no memo ([Choosing a Call](#choosing-a-call))
- register only the addresses the device handles
- refuse a pattern longer than the device's senders need before calling `dispatch`. The cap admits the longest registered address and the longest pattern a sender uses, brace lists included. The 32 bytes below suit the space measured here, whose longest address is 15 bytes

```cpp
constexpr std::size_t maxPatternLength = 32;

void onMessage(MicroOscMessage& message)
{
    const char* pattern = message.getOscAddress();
    if (std::strlen(pattern) <= maxPatternLength)
    {
        methods.dispatch(pattern, message);
    }
}
```

These figures were measured with those settings on an ESP32-DevKitC at 240 MHz, with oscpm v0.12.0 and the `esp32:esp32` core 3.3.12, receiving through MicroOsc over Wi-Fi UDP. The space held synth and mixer addresses such as `/synth/1/cutoff` and `/mixer/8/level`, 32 in all, and in a second run also `/fx/1/param1` to `/fx/8/param12`, 128 in all. A sender sent 200 messages a second for 60 seconds:
- 94% to registered literal addresses
- 5% wildcard patterns such as `/mixer/*/mute` and `/synth/[1-4]/gate`
- 1% to addresses not registered

Each `dispatch` was timed in CPU cycles:

| | 32 addresses | 128 addresses |
| --- | ---: | ---: |
| Heap used by the space | 2,164 bytes | 8,316 bytes |
| Literal address: median, 99th percentile, maximum (microseconds) | 5.6, 7.8, 38 | 3.2, 4.8, 30 |
| Wildcard pattern: median, 99th percentile, maximum (microseconds) | 75, 122, 153 | 125, 173, 193 |

The [slowest pattern found](#guarantees), sent once a second in the same traffic at the cap's length, took:
- 7.7 ms at 32 bytes into 32 addresses
- 16 ms at 64 bytes into 32 addresses
- 61 ms at 64 bytes into 128 addresses

On this board the slowest `dispatch` takes about 8 microseconds for each byte of the pattern and each registered address of three parts, and longer for addresses of more parts. While a `dispatch` runs, the receiver does not read its socket, and a datagram that arrives when the socket's buffer is full is dropped.

## Performance

[oscpm-bench](https://github.com/jamiebullock/oscpm-bench) times oscpm against other OSC pattern matchers on the cases its README defines:

- Processor: Apple M4
- Operating system: macOS 27.2.1
- Compiler: AppleClang 21.0.0.21000401, `-O3 -DNDEBUG`
- oscpm: v0.12.0, measured 2026-12-08
- oscpm-bench: 79be179, and 992787a for the two longest rows, measured 2026-12-09
- Comparators: liblo 0.36 (025f277), libo master, 2023-07-16 (874edd2), CNMAT OSC 4.0.0 (d0a965d), rtosc v0.3.1 (f3882fe), oscpkt 1.2, JUCE 9.0.4 (3fb5cbc)
- Method: median wall-clock time in nanoseconds of 10 repetitions; a ratio is the comparator's time over oscpm's, and the geometric mean is over the cases both took, leaving out the backtracking case
- Precision: a time can differ by about 20% between two builds of the same source, depending on where the linker places the code
- Blanks: cases the comparator does not take, listed in oscpm-bench's README

**Two strings in, one bool out**

| Case | oscpm::match | liblo | libo | CNMAT OSC | rtosc | oscpkt |
|---|---:|---:|---:|---:|---:|---:|
| literal | 14.6 | 24.9 (1.7x) | 50.0 (3.4x) | 5.99 (0.4x) | 40.1 (2.8x) | 17.8 (1.2x) |
| question | 30.7 | 13.4 (0.4x) | 25.1 (0.8x) | 31.9 (1.0x) | - | 9.82 (0.3x) |
| star | 52.8 | 26.9 (0.5x) | 52.0 (1.0x) | 59.3 (1.1x) | 40.6 (0.8x) | 21.2 (0.4x) |
| class | 63.3 | 26.5 (0.4x) | 49.5 (0.8x) | 57.6 (0.9x) | - | 19.8 (0.3x) |
| list | 66.1 | 32.0 (0.5x) | 60.3 (0.9x) | 62.7 (0.9x) | 39.0 (0.6x) | 25.9 (0.4x) |
| descendant | 38.7 | 27.1 (0.7x) | - | - | - | 29.2 (0.8x) |
| combined | 94.6 | 34.6 (0.4x) | 57.8 (0.6x) | 65.5 (0.7x) | - | 30.1 (0.3x) |
| combined-miss | 91.6 | 57.6 (0.6x) | 52.8 (0.6x) | 60.2 (0.7x) | - | 27.8 (0.3x) |
| backtracking | 143 | 235,055 (1645.8x) | 458,959 (3213.6x) | 558,454 (3910.2x) | - | 466,095 (3263.5x) |
| geometric mean | 1.00x | 0.58x over 8 | 0.95x over 7 | 0.79x over 7 | 1.08x over 3 | 0.44x over 8 |

**Parsed before the timed loop**

| Case | Pattern::matches | JUCE |
|---|---:|---:|
| literal | 1.50 | 3.30 (2.2x) |
| question | 19.3 | 26.3 (1.4x) |
| star | 29.8 | 47.6 (1.6x) |
| class | 35.7 | 65.7 (1.8x) |
| list | 43.7 | 170 (3.9x) |
| descendant | 25.0 | - |
| combined | 60.7 | 189 (3.1x) |
| combined-miss | 58.9 | 186 (3.1x) |
| backtracking | 128 | 599,400 (4672.4x) |
| geometric mean | 1.00x | 2.30x over 7 |

**Dispatch into a space of 1,856 addresses**

| Case | AddressSpace | liblo | rtosc |
|---|---:|---:|---:|
| literal | 4.34 | 1,305 (300.4x) | 99.2 (22.8x) |
| pattern | 49,754 | 61,370 (1.2x) | - |
| pattern-repeated | 51.6 | - | - |
| longest-256 | 33,200,443 | - | - |
| longest-64 | 8,132,264 | - | - |

### Running the Benchmarks

```
cmake --preset bench
cmake --build --preset bench
build/bench/bench/oscpm_bench
```

The tables above are produced by `report.py` in [oscpm-bench](https://github.com/jamiebullock/oscpm-bench).

## Building

Builds go through `CMakePresets.json`:

```
cmake --preset release
cmake --build --preset release
ctest --preset release
```

The presets are:
- `debug` and `release`, which use Ninja
- `windows`, which uses Visual Studio 2022
- `bench`, which is `release` with the benchmarks
- `mutation`, which is `release` with the tests compiled under clang-18 with the [Mull](https://github.com/mull-project/mull) plugin. Its build runs them once per mutant, and it needs Mull for LLVM 18 on Linux

`DEPENDENCIES.md` lists what is fetched at configure time and why.

The version is read from the `VERSION` file at the root of the source:
- on `main` and in the source of a release, it is that release
- on `develop`, it is the release in development

| Option | Default | Effect |
| --- | --- | --- |
| `BUILD_TESTING` | `ON` | builds the tests and fetches doctest. `OFF` registers nothing with CTest. Ignored when oscpm is a subproject, which never builds the tests |
| `OSCPM_BUILD_EXAMPLES` | `ON` at the top level, `OFF` as a subproject | builds the example and fetches oscpp |
| `OSCPM_CHECK_FORMAT` | `OFF` | fails the build on a clang-format violation, and adds the `format` target that rewrites the sources. The `debug`, `release` and `bench` presets set it. Needs clang-format 22.1.0, which `pip install clang-format==22.1.0` installs |
| `OSCPM_BUILD_BENCHMARKS` | `OFF` | builds the benchmarks and fetches Google Benchmark; the `bench` preset sets it |
| `OSCPM_BUILD_FUZZERS` | `OFF` | builds two libFuzzer targets under AddressSanitizer and UndefinedBehaviorSanitizer: one for the matcher, seeded from the corpus, and one that compares address spaces with a `std::map`. Needs an LLVM clang |
| `OSCPM_SANITIZE` | `OFF` | builds the tests under the same sanitizers |
| `OSCPM_MULL_PLUGIN` | empty | the Mull IR plugin to compile the tests with; adds the `mutation` target, which fails when the mutation score is below `OSCPM_MUTATION_THRESHOLD`. The `mutation` preset sets it |

## Versioning

oscpm follows [Semantic Versioning](https://semver.org/). Each release is a `vX.Y.Z` [tag](https://github.com/jamiebullock/oscpm/tags) on `main`, and from 0.11.3 each is also a [GitHub Release](https://github.com/jamiebullock/oscpm/releases) carrying its section of `CHANGELOG.md`. `develop` receives changes between releases. `CHANGELOG.md` lists what each release changed, and [CONTRIBUTING.md](CONTRIBUTING.md) describes how one is made.

From 1.0.0, a minor release adds to the API and a patch release fixes it. A change that can stop a caller's code compiling, or change an answer the [conformance corpus](#conformance-corpus) records, comes only in a major release:
- **Errors:** a new enumerator in `PatternError` or `AddressError` can come in a minor release. A `switch` on either enum needs a `default` label
- **Limits:** `kMaxAddressPartLength`, `kMaxPatternLength` and `kMaxMemoPatternLength` change only in a major release
- **Matching:** a changed answer to a corpus case is a major change. A new case is not
- **Toolchains and platforms:** the minimums of C++17, CMake 3.26 and libstdc++ 8 rise only in a major release, and a platform leaves [Supported Platforms](#supported-platforms) only in a major release
- **Behaviour:** what the header comments and [Guarantees](#guarantees) state holds in every 1.x release. A minor release can add to it, and adds `[[nodiscard]]` to a function only in a major release
- **Warnings:** the headers compile without warnings at `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror` (GCC, Clang) and `/W4 /WX /permissive-` (MSVC), on the Linux, macOS and Windows compilers CI builds with. A new warning there is a bug and is fixed in a patch release

A minor release can break code that does any of the following:
- uses anything in namespace `oscpm::detail`
- takes the address of an oscpm function, or names a function's template arguments
- forward-declares an oscpm type, or adds declarations to namespace `oscpm`
- unpacks an oscpm struct with a structured binding, or initialises one as an aggregate

## Licence

zlib. See [`LICENSE`](LICENSE).
