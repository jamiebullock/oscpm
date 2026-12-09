# Performance

The figures for oscpm on a desktop processor and on a microcontroller, and how each was measured.

## Desktop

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

### Slowest Pattern

The slowest pattern found for its length is `//*{`, then empty members up to a final `}`, such as `//*{,,,}`. It matches every registered address, so a space with more addresses than its `InlineResults` does not keep its matches and takes this time on every `visit`. oscpm-bench builds it in `longestDispatchPattern` in `src/space.cpp`. One `visit` of it into the 1,856 addresses of the dispatch table above takes, on an Apple M4:
- 33 ms at 256 bytes, `kMaxPatternLength`
- 8.2 ms at 64 bytes

The time grows about in proportion to the length of the pattern. A receiver with a shorter deadline can refuse a pattern longer than its senders need before it calls `visit` or `dispatch`, as [Embedded Use](README.md#embedded-use) shows.

## Microcontroller

These figures were measured with the settings of [Embedded Use](README.md#embedded-use) on an ESP32-DevKitC at 240 MHz, with oscpm v0.12.0 and the `esp32:esp32` core 3.3.12, receiving through MicroOsc over Wi-Fi UDP. The space held synth and mixer addresses such as `/synth/1/cutoff` and `/mixer/8/level`, 32 in all, and in a second run also `/fx/1/param1` to `/fx/8/param12`, 128 in all. A sender sent 200 messages a second for 60 seconds:
- 94% to registered literal addresses
- 5% wildcard patterns such as `/mixer/*/mute` and `/synth/[1-4]/gate`
- 1% to addresses not registered

Each `dispatch` was timed in CPU cycles:

| | 32 addresses | 128 addresses |
| --- | ---: | ---: |
| Heap used by the space | 2,164 bytes | 8,316 bytes |
| Literal address: median, 99th percentile, maximum (microseconds) | 5.6, 7.8, 38 | 3.2, 4.8, 30 |
| Wildcard pattern: median, 99th percentile, maximum (microseconds) | 75, 122, 153 | 125, 173, 193 |

The [slowest pattern found](#slowest-pattern), sent once a second in the same traffic with the cap set to its length, took:
- 7.7 ms at 32 bytes into 32 addresses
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
