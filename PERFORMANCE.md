# Performance

The figures for oscpm on a desktop processor and on a microcontroller, and how each was measured.

## Desktop

[oscpm-bench](https://github.com/jamiebullock/oscpm-bench) times oscpm against other OSC pattern matchers on the cases its README defines:

- Processor: Apple M4
- Operating system: macOS 27.2.1
- Compiler: AppleClang 21.0.0.21000401, `-O3 -DNDEBUG`
- oscpm: v1.0.0, measured 2026-12-09
- oscpm-bench: 992787a
- Comparators: liblo 0.36 (025f277), libo master, 2023-07-16 (874edd2), CNMAT OSC 4.0.0 (d0a965d), rtosc v0.3.1 (f3882fe), oscpkt 1.2, JUCE 9.0.4 (3fb5cbc)
- Method: median wall-clock time in nanoseconds of 10 repetitions; a ratio is the comparator's time over oscpm's, and the geometric mean is over the cases both took, leaving out the backtracking case
- Precision: a time can differ by about 20% between two builds of the same source, depending on where the linker places the code
- Blanks: cases the comparator does not take, listed in oscpm-bench's README

**Two strings in, one bool out**

| Case | oscpm::match | liblo | libo | CNMAT OSC | rtosc | oscpkt |
|---|---:|---:|---:|---:|---:|---:|
| literal | 14.4 | 24.5 (1.7x) | 49.5 (3.4x) | 8.84 (0.6x) | 37.9 (2.6x) | 17.5 (1.2x) |
| question | 30.5 | 13.2 (0.4x) | 24.4 (0.8x) | 31.5 (1.0x) | - | 9.66 (0.3x) |
| star | 51.7 | 26.3 (0.5x) | 51.4 (1.0x) | 54.9 (1.1x) | 39.7 (0.8x) | 20.9 (0.4x) |
| class | 61.2 | 25.9 (0.4x) | 48.8 (0.8x) | 55.2 (0.9x) | - | 19.5 (0.3x) |
| list | 65.7 | 31.3 (0.5x) | 59.4 (0.9x) | 65.3 (1.0x) | 37.5 (0.6x) | 25.7 (0.4x) |
| descendant | 38.8 | 26.2 (0.7x) | - | - | - | 28.9 (0.7x) |
| combined | 93.3 | 33.8 (0.4x) | 57.8 (0.6x) | 63.0 (0.7x) | - | 29.2 (0.3x) |
| combined-miss | 89.9 | 56.6 (0.6x) | 53.2 (0.6x) | 57.7 (0.6x) | - | 27.9 (0.3x) |
| backtracking | 141 | 235,586 (1672.3x) | 451,117 (3202.3x) | 555,948 (3946.5x) | - | 462,144 (3280.6x) |
| geometric mean | 1.00x | 0.57x over 8 | 0.95x over 7 | 0.83x over 7 | 1.05x over 3 | 0.44x over 8 |

**Parsed before the timed loop**

| Case | Pattern::matches | JUCE |
|---|---:|---:|
| literal | 1.50 | 3.37 (2.2x) |
| question | 19.1 | 26.1 (1.4x) |
| star | 29.7 | 50.2 (1.7x) |
| class | 36.1 | 65.8 (1.8x) |
| list | 43.7 | 175 (4.0x) |
| descendant | 25.1 | - |
| combined | 61.4 | 191 (3.1x) |
| combined-miss | 58.9 | 189 (3.2x) |
| backtracking | 131 | 780,453 (5960.2x) |
| geometric mean | 1.00x | 2.33x over 7 |

**Dispatch into a space of 1,856 addresses**

| Case | AddressSpace | liblo | rtosc |
|---|---:|---:|---:|
| literal | 4.55 | 1,229 (270.3x) | 100 (22.0x) |
| pattern | 49,693 | 61,138 (1.2x) | - |
| pattern-repeated | 51.1 | - | - |
| longest-256 | 34,506,064 | - | - |
| longest-64 | 8,377,125 | - | - |

### Slowest Pattern

The slowest pattern found for its length is `//*{`, then empty members up to a final `}`, such as `//*{,,,}`. It matches every registered address, so a space with more addresses than its `InlineResults` does not keep its matches and takes this time on every `visit`. oscpm-bench builds it in `longestDispatchPattern` in `src/space.cpp`. One `visit` of it into the 1,856 addresses of the dispatch table above takes, on an Apple M4:
- 35 ms at 256 bytes, `kMaxPatternLength`
- 8.4 ms at 64 bytes

The time grows about in proportion to the length of the pattern. A receiver with a shorter deadline can refuse a pattern longer than its senders need before it calls `visit` or `dispatch`, as [Embedded Use](README.md#embedded-use) shows.

## Microcontroller

These figures were measured with the settings of [Embedded Use](README.md#embedded-use) on an ESP32-DevKitC at 240 MHz, with oscpm v1.0.0 and the `esp32:esp32` core 3.3.12, receiving through MicroOsc over Wi-Fi UDP. The space held synth and mixer addresses such as `/synth/1/cutoff` and `/mixer/8/level`, 32 in all, and in a second run also `/fx/1/param1` to `/fx/8/param12`, 128 in all. A sender sent 200 messages a second for 60 seconds:
- 94% to registered literal addresses
- 5% wildcard patterns such as `/mixer/*/mute` and `/synth/[1-4]/gate`
- 1% to addresses not registered

Each `dispatch` was timed in CPU cycles:

| | 32 addresses | 128 addresses |
| --- | ---: | ---: |
| Heap used by the space | 2,164 bytes | 8,316 bytes |
| Literal address: median, 99th percentile, maximum (microseconds) | 5.5, 7.4, 36 | 3.2, 4.1, 39 |
| Wildcard pattern: median, 99th percentile, maximum (microseconds) | 75, 118, 139 | 125, 174, 200 |

The [slowest pattern found](#slowest-pattern), sent once a second in the same traffic with the cap set to its length, took:
- 7.8 ms at 32 bytes into 32 addresses
- 16 ms at 64 bytes into 32 addresses
- 61 ms at 64 bytes into 128 addresses

On this board the slowest `dispatch` takes about 8 microseconds for each byte of the pattern and each registered address of three parts, and longer for addresses of more parts. While a `dispatch` runs, the receiver does not read its socket, and a datagram that arrives when the socket's buffer is full is dropped.

## Running the Benchmarks

```
cmake --preset bench
cmake --build --preset bench
build/bench/bench/oscpm_bench
```

The desktop tables are produced by `report.py` in [oscpm-bench](https://github.com/jamiebullock/oscpm-bench).
