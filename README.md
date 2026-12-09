# cpp_ulid

[![C++ CI](https://github.com/ulfben/cpp_ulid/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/ulfben/cpp_ulid/actions/workflows/ci.yml)

A small, header-only C++ library for generating, parsing, and manipulating [ULIDs](https://github.com/ulid/spec) (Universally Unique Lexicographically Sortable Identifiers).

The [source header](include/ulid.hpp) is also teaching material. It walks through the byte layout, big-endian packing, and Crockford Base32 encoding.

Provides fast generation, optional per-thread monotonicity, canonical [Crockford Base32 encoding](https://www.crockford.com/base32.html), and a compact, modern API. The library uses one C++23 header and the standard library. You can also supply your own source of random bytes.

It comes with an extensive test suite validating correctness, encoding/decoding, monotonicity, and spec compliance. 

## What are ULIDs?

A [ULID](https://github.com/ulid/spec) is a 128-bit value with the following properties:

- 48 bits timestamp in milliseconds since Unix epoch  
- 80 bits randomness  
- Encoded using [Crockford Base32](https://www.crockford.com/base32.html) into a 26-character string  
- Lexicographically sortable in timestamp order  
- Human-friendly, URL-safe, case-insensitive input, uppercase canonical output  

Great for: filenames, database keys, logs, ordering events in time, and distributed ID generation.

## Usage

```cpp
#include <ulid.hpp>

using ulid::ulid_t;

auto id  = ulid_t::generate();
auto mid = ulid_t::generate_monotonic();

std::string s = id.to_string();
auto parsed   = ulid::ulid_t::from_string(s);

if(parsed) {
    std::uint64_t ts = parsed->timestamp_ms();
}
```

The no-argument methods share one `std::mt19937_64` per thread. The engine is seeded from `std::random_device` when one of those methods first needs random bytes on that thread. If seeding fails, the exception reaches the caller.

### Randomness and security

The default Mersenne Twister (`std::mt19937_64`) is unsuitable for cryptography. Use ULIDs as identifiers and generate authentication tokens and other secrets separately.

If your application needs cryptographically secure random bytes for its IDs, supply a filler backed by your operating system or a cryptographic library. When the clock stays the same or moves backward, monotonic generation adds one to the previous random field. Those increments are predictable with any randomness source.

### Supply your own random bytes

```text
+-----------------------+-------------------------------------+
| Timestamp             | Random bytes                        |
| 6 bytes (48 bits)     | 10 bytes (80 bits)                  |
+-----------------------+-------------------------------------+
```

To use your own random number generator, pass a function that fills the last ten bytes. With your filler, `cpp_ulid` skips both initializing its default Mersenne Twister (`std::mt19937_64`) and calling `std::random_device` to seed it.

You can also pass a timestamp in milliseconds since the Unix epoch. Using the same timestamp and random bytes gives you the same ULID.

```cpp
#include <ulid.hpp>

// A fixed suffix is useful in tests. For generated IDs, supply random bytes.
constexpr auto fill_zero = [](ulid::random_field_view bytes) noexcept {
    for (auto& byte : bytes) {
        byte = 0;
    }
};

constexpr auto id = ulid::ulid_t::try_generate(42, fill_zero);
static_assert(id.has_value());
static_assert(id->to_string() == "000000001A0000000000000000");
```

If you already have the ten bytes, pass them to `from_parts(timestamp_ms, bytes)`. A timestamp that does not fit in six bytes is rejected before the filler runs. `generate()` throws `std::out_of_range` for that error, and `from_parts()` and `try_generate()` return `std::nullopt`. Exceptions from your filler reach you with either generation method. If your filler is `noexcept`, then so is `try_generate()`.

### Adapt an existing random source

`ulid::from_urbg(engine)` turns an engine into a ten-byte filler. It takes several bytes from each draw, starting at the high end. A 64-bit engine fills the field in two draws. The engine's advertised range must have a power-of-two number of values and at least 256 values. Engines such as `std::mt19937` and `std::mt19937_64` fit that range.

```cpp
#include <iostream>
#include <random>
#include <ulid.hpp>

int main() {
    std::mt19937_64 engine{42}; // Fixed seed for a repeatable example
    auto fill = ulid::from_urbg(engine);
    std::cout << ulid::ulid_t::generate(42, fill) << '\n';
}
```

If you already have a callable that returns one `std::uint8_t` at a time, use `ulid::from_byte_source(next_byte)`. It calls your source ten times per fill. Both adapters borrow their source, so keep the engine or callable alive while using the filler. You can pass either filler to `ulid_t` or to a `monotonic_generator`.

### Keep your own monotonic sequence

Use one `ulid::monotonic_generator` for IDs you want to sort in the order you created them. It remembers the previous ID. The first call and each newer timestamp use fresh random bytes from your filler. If the timestamp stays the same or moves backward, the generator keeps the previous timestamp and adds one to the random field.

Using `fill_zero` from the example above, we can see what happens when the clock goes backward:

```cpp
#include <cassert>

int main() {
    ulid::monotonic_generator sequence;
    const auto first = sequence.generate(42, fill_zero);
    const auto second = sequence.generate(41, fill_zero);

    assert(second.timestamp_ms() == 42);
    assert(second > first);
}
```

Call `sequence.generate(fill)` or `sequence.try_generate(fill)` to use the system clock. If the random field reaches all ones, the next call at the same or an earlier timestamp fails. `generate()` throws `std::overflow_error`, and `try_generate()` returns `std::nullopt`. Once the clock advances, the sequence can continue. A failed call preserves the generator's previous ID. If your filler throws, its exception still reaches you.

The order guarantee applies to each generator instance. If threads share an instance, guard calls with a mutex. Use `ulid_t::generate_monotonic()` for a ready-made sequence on the current thread. If two sequences generate IDs in the same millisecond, the chance of a collision depends on how their random bytes are produced.

### Demo with cpp_prngs

RomuDuoJr produces 64 bits per draw. `Random<>::fill_bits()` uses eight bytes from the first draw and two from the second to fill the ULID's random field. The demo prints an ordinary ULID, then two increasing ULIDs at the same timestamp. [Complete example](examples/romuduojr_ulids.cpp)

```cpp
rnd::Random<rnd::RomuDuoJr> rng{42};
constexpr std::uint64_t timestamp_ms = 42;
const auto fill = [&rng](ulid::random_field_view bytes) noexcept {
    rng.fill_bits(bytes.data(), bytes.size());
};
const auto id = ulid::ulid_t::generate(timestamp_ms, fill);
```

Enable the example to let CMake fetch the pinned upstream revision. Run it through CTest to see the three IDs.

```sh
cmake -S . -B out/examples -DCPP_ULID_BUILD_EXAMPLES=ON
cmake --build out/examples --config Release
ctest --test-dir out/examples -C Release -V -R "^cpp_ulid_cpp_prngs_demo$"
```

## Human-readable extension

This library also supports a non-standard 35-character ULID variant with an embedded ISO8601 timestamp (`YYYYMMDDThhmmssmmmZ`). For UTC dates from 1970 through 9999, it preserves millisecond resolution and the same sort order as canonical ULIDs, while making the timestamp easier to inspect in logs, filenames, and debugging tools.

Use `to_readable_string()` and `from_readable_string()` to convert to and from this representation. Formatting a later timestamp throws `std::out_of_range` because its year needs five digits. Use `to_string()` and `from_string()` for the full 48-bit timestamp range.

The readable parser can also run at compile time. It checks the calendar date and uses the same Base32 decoder as the canonical parser for the random suffix.

## Creation
| Function                                          | Returns            | Description                                                                                                                                  |
| ------------------------------------------------- | ------------------ | -------------------------------------------------------------------------------------------------------------------------------------------- |
| `generate()`                                     | `ulid_t`           | Uses the system clock and a per-thread PRNG. IDs from the same millisecond can appear in either order. Throws `std::out_of_range` for an invalid clock and propagates seeding failures. |
| `generate(fill)`, `generate(timestamp_ms, fill)`    | `ulid_t`           | Uses your filler. Throws `std::out_of_range` for an invalid timestamp. |
| `try_generate(fill)`, `try_generate(timestamp_ms, fill)` | `optional<ulid_t>` | Uses your filler. Returns `nullopt` for an invalid timestamp. The explicit-timestamp overload can run at compile time. |
| `from_parts(timestamp_ms, bytes) noexcept`          | `optional<ulid_t>` | Constructs a ULID from a timestamp and ten bytes. Returns `nullopt` for an invalid timestamp. |
| `generate_monotonic()`                            | `ulid_t`           | Produces a strictly increasing sequence per thread, including during clock rollback. Throws `std::out_of_range` for an invalid clock or `std::overflow_error` when the random field is exhausted, and propagates seeding failures. |
| `from_bytes(span<const byte,16>) noexcept`        | `ulid_t`           | Constructs from 16 raw bytes. |
| `from_uint64s(uint64_t hi, uint64_t lo) noexcept` | `ulid_t` | Constructs a ULID from a 128-bit big-endian value split into high and low 64-bit words. |
| `from_string(string_view) noexcept`               | `optional<ulid_t>` | Parses a 26-character Base32 ULID. Accepts lowercase and ambiguous input, returns canonical ULID or nullopt.|
| `from_readable_string(string_view) noexcept`      | `optional<ulid_t>` | Parses the extended 35-character format (`YYYYMMDDThhmmssmmmZxxxxxxxxxxxxxxxx`). Returns `nullopt` on invalid input. Can run at compile time. |

### Caller-owned monotonic generation

| Method | Returns | Description |
| ------ | ------- | ----------- |
| `sequence.generate(fill)`, `sequence.generate(timestamp_ms, fill)` | `ulid_t` | Returns the next ID. Throws `std::out_of_range` for an invalid timestamp or `std::overflow_error` if the random field is exhausted. |
| `sequence.try_generate(fill)`, `sequence.try_generate(timestamp_ms, fill)` | `optional<ulid_t>` | Returns `nullopt` for either error. If your filler is `noexcept`, so is the call. |

## Conversion
| Method                                          | Returns    | Description                                          |
| ----------------------------------------------- | ---------- | ---------------------------------------------------- |
| `to_string() const`                      | `string`   | 26-character canonical uppercase Crockford Base32 representation. |
| `to_readable_string() const`                      | `string`   | Produces a 35-character human-readable ULID for logs and filenames. It starts with a UTC timestamp (`YYYYMMDDThhmmssmmmZ`, for example `20250102T030405678Z`), followed by 16 Base32 characters. Throws `std::out_of_range` for UTC years after 9999. |
| `explicit operator string() const`              | `string`   | Same as `to_string()`.                               |
| `to_bytes() const noexcept`      | `array<byte,16>`    | Raw bytes in big-endian layout.                      |
| `as_bytes() const noexcept` | `span<const byte,16>`     | Borrow internal bytes.                               |
| `to_uint64s() const noexcept` | `pair<uint64_t,uint64_t>` | Returns the 128-bit value as `{hi, lo}` 64-bit words in big-endian layout. |
| `timestamp_ms() const noexcept`        | `uint64_t` | Extract 48-bit timestamp field.                      |

## Operators
| Operator     | Description                                  |
| ------------ | -------------------------------------------- |
| `<=>`        | Strong ordering across entire 128-bit value. |
| `==`         | Structural equality.                         |
| `operator<<` | Streams the canonical ULID string.           |

## Installation

For a manual setup, copy `include/ulid.hpp` into your project and add its directory to your compiler's include paths. Include `<ulid.hpp>`.

With CMake 3.24 or newer, add the checkout as a subdirectory:

```cmake
add_subdirectory(path/to/cpp_ulid)
target_link_libraries(my_app PRIVATE cpp_ulid::cpp_ulid)
```

Or install the headers and CMake package to a prefix:

```sh
cmake -S . -B out/package
cmake --install out/package --prefix out/install
```

Point your application's `CMAKE_PREFIX_PATH` at that prefix and use:

```cmake
find_package(cpp_ulid CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE cpp_ulid::cpp_ulid)
```

The target requests C++23. GoogleTest is fetched when the test build is enabled.

## Tests

The [GoogleTest suite](tests/test.cpp) covers:

- Roundtrip generation and parsing
- Monotonic ordering 
- Crockford Base32 alphabet and canonical encoding
- Spec example roundtrips
- Timestamp and byte-level correctness

In Visual Studio, use **Open a local folder** or **Open Folder** to open the repository. Select the **Developer tests** preset, build, and run or debug individual tests in **Test Explorer**.

From a terminal with CMake, Ninja, and a C++ compiler, use the same preset. On Windows, run from a Visual Studio Developer PowerShell.

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

GitHub Actions runs the suite on Windows with MSVC, macOS with Apple Clang and libc++, and Linux with ASan and UBSan. To enable the same instrumentation in a local Linux test build, configure with `-DCPP_ULID_BUILD_TESTS=ON -DCPP_ULID_ENABLE_SANITIZERS=ON`.

## Roadmap

See [ROADMAP.md](ROADMAP.md) for the next pull requests and their test checklists.
