# cpp_ulid

[![C++ CI](https://github.com/ulfben/cpp_ulid/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/ulfben/cpp_ulid/actions/workflows/ci.yml)

A small, header-only C++ library for generating, parsing, and manipulating [ULIDs](https://github.com/ulid/spec) (Universally Unique Lexicographically Sortable Identifiers).

Provides fast generation, optional per-thread monotonicity, canonical [Crockford Base32 encoding](https://www.crockford.com/base32.html), and a compact, modern API. This implementation is written in standard C++23 with no external dependencies beyond the standard library (the PRNG backend is pluggable).

It comes with an extensive test suite validating correctness, encoding/decoding, monotonicity, and spec compliance. 

[Try it on Compiler Explorer](https://compiler-explorer.com/z/f9Mfebxv5)!

## Add cpp_ulid to your project

For a manual setup, copy the `include/` tree into your project and add it to your compiler's include paths. Include `<ulid.hpp>`.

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

### What are ULIDs?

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

## Human-readable extension:
This library also supports a non-standard 35-character ULID variant with an embedded ISO8601 timestamp (`YYYYMMDDThhmmssmmmZ`). It preserves millisecond resolution and the same sort order as canonical ULIDs, while making the timestamp easier to inspect in logs, filenames, and debugging tools.

Use `to_readable_string()` and `from_readable_string()` to convert to and from this representation.

## Creation
| Function                                          | Returns            | Description                                                                                                                                  |
| ------------------------------------------------- | ------------------ | -------------------------------------------------------------------------------------------------------------------------------------------- |
| `generate() noexcept`                             | `ulid_t`           | Generates a ULID using current timestamp and a per-thread PRNG. Millisecond-sorted but not strictly monotonic.                              |
| `generate_monotonic()`                            | `ulid_t`           | Produces a strictly increasing sequence per thread, including during clock rollback. Throws `std::overflow_error` if the 80-bit random field is exhausted before the clock advances past the last generated timestamp. |
| `from_bytes(span<const byte,16>) noexcept`        | `ulid_t`           | Constructs from 16 raw bytes.                                                                                                                |                                                                                                            |
| `from_uint64s(uint64_t hi, uint64_t lo) noexcept` | `ulid_t` | Constructs a ULID from a 128-bit big-endian value split into high and low 64-bit words. |
| `from_string(string_view) noexcept`               | `optional<ulid_t>` | Parses a 26-character Base32 ULID. Accepts lowercase and ambiguous input, returns canonical ULID or nullopt.|
| `from_readable_string(string_view)`               | `optional<ulid_t>` | Parses the extended 35-character format (`YYYYMMDDThhmmssmmmZxxxxxxxxxxxxxxxx`). Human-readable timestamp + 16-char ULID randomness. Returns canonical ULID or `nullopt` on invalid input. |


## Conversion
| Method                                          | Returns    | Description                                          |
| ----------------------------------------------- | ---------- | ---------------------------------------------------- |
| `to_string() const`                      | `string`   | 26-character canonical uppercase Crockford Base32 representation. |
| `to_readable_string() const`                      | `string`   | 35-character representation with human-readable ISO8601-form timestamp (`YYYYMMDDThhmmssmmmZ`). |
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

GitHub Actions runs the suite on Windows with MSVC and on Linux with ASan and UBSan. To enable the same instrumentation in a local Linux test build, configure with `-DCPP_ULID_BUILD_TESTS=ON -DCPP_ULID_ENABLE_SANITIZERS=ON`.

## Roadmap

See [ROADMAP.md](ROADMAP.md) for the next pull requests and their test checklists.
