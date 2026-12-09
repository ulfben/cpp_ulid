# cpp_ulid roadmap

Package `cpp_ulid` as a single-header C++23 library, then add caller-supplied randomness and caller-owned monotonic sequences. Keep both caller-managed and one-line generation in `<ulid.hpp>`. Use upstream `cpp_prngs` in an optional example.

Students use the source and README together. Preserve comments that explain the implementation, and use plain language to explain new shifts, masks, and carries. End substantially AI-generated PR descriptions with a “Written by” line naming the model that did the primary work.

## Progress

- [x] Share one per-thread PRNG. [PR #1](https://github.com/ulfben/cpp_ulid/pull/1)
- [x] Reject monotonic counter overflow. [PR #2](https://github.com/ulfben/cpp_ulid/pull/2)
- [x] 1. [Package the library and run GoogleTest in CI](#1-package-the-library-and-run-googletest-in-ci) · [PR #3](https://github.com/ulfben/cpp_ulid/pull/3)
- [x] 2. [Add checked value construction and stateless generation](#2-add-checked-value-construction-and-stateless-generation) · [PR #4](https://github.com/ulfben/cpp_ulid/pull/4)
- [x] 3. [Expose a caller-owned monotonic generator](#3-expose-a-caller-owned-monotonic-generator) · [PR #5](https://github.com/ulfben/cpp_ulid/pull/5)
- [x] 4. [Add optional randomness adapters](#4-add-optional-randomness-adapters) · [PR #6](https://github.com/ulfben/cpp_ulid/pull/6)
- [x] 5. [Replace the default PRNG and remove the copied headers](#5-replace-the-default-prng-and-remove-the-copied-headers) · [PR #8](https://github.com/ulfben/cpp_ulid/pull/8)
- [x] 6. [Build a demo against upstream cpp_prngs](#6-build-a-demo-against-upstream-cpp_prngs) · [PR #9](https://github.com/ulfben/cpp_ulid/pull/9)
- [x] 7. [Fix the readable timestamp boundary](#7-fix-the-readable-timestamp-boundary) · [PR #7](https://github.com/ulfben/cpp_ulid/pull/7)

## Release preparation

The original roadmap is complete. [Implementation refactoring checklist](https://github.com/ulfben/cpp_ulid/issues/11) · [Stable release checklist](https://github.com/ulfben/cpp_ulid/issues/21)

## 1. Package the library and run GoogleTest in CI

Move the public header to `include/ulid.hpp` and the test source to `tests/`. Put the copied PRNG headers under a detail directory until PR 5. Export the CMake `INTERFACE` target `cpp_ulid::cpp_ulid` with its C++23 requirement, and support both `add_subdirectory()` and installed `find_package(cpp_ulid CONFIG REQUIRED)`.

Keep the test source in this repo. Use one opt-in CMake test target with pinned GoogleTest and `gtest_discover_tests()`, shared by Visual Studio and GitHub Actions. Run CI on pull requests and pushes to `master`, and add a README badge that links to the workflow and shows `master` status. Retire the hand-maintained `.slnx`, `.vcxproj`, and `packages.config` after the CMake workflow passes the Visual Studio checks below. [CMake package exports](https://cmake.org/cmake/help/guide/importing-exporting/index.html) · [Visual Studio CTest integration](https://learn.microsoft.com/en-us/visualstudio/test/how-to-use-ctest-for-cpp?view=visualstudio) · [GitHub status badges](https://docs.github.com/en/actions/how-tos/monitor-workflows/add-a-status-badge)

Run the Linux test job with AddressSanitizer (ASan) and UndefinedBehaviorSanitizer (UBSan). Apply the instrumentation to the test executable at compile and link time, and make either sanitizer's diagnostics fail the job. Keep the sanitizer settings private to the test build so consumers can choose their own compiler flags.

**Checks before merge**

- [x] Run all 34 tests on MSVC x64 in Debug and Release, and under ASan and UBSan on Linux.
- [x] Open the CMake folder in Visual Studio and verify the configured developer build through CTest.
- [x] Confirm individual tests appear in Visual Studio Test Explorer and debug one test from there.
- [x] Build a separate consumer through `add_subdirectory()` and again against a relocated install through `find_package()`, with dependency fetching disabled.

## 2. Add checked value construction and stateless generation

Add `from_parts(timestamp_ms, bytes)` and an overload that accepts a callable filling `std::span<std::uint8_t, 10>`. Require the callable to initialize the whole field. Support explicit timestamps and check system time before converting it to unsigned milliseconds. Treat any time before the Unix epoch or beyond the 48-bit range as invalid.

`from_parts()` and `try_generate()` return `std::nullopt` on an invalid timestamp. The throwing `generate` path reports it with `std::out_of_range`. Exceptions from the supplied filler propagate. The explicit-timestamp path can run at compile time. The `try_generate` paths are conditionally `noexcept` based on the filler, including the overload that reads the system clock.

**Checks before merge**

- [x] Test timestamp zero, the 48-bit maximum, one past the maximum, and a simulated pre-epoch clock including a negative sub-millisecond value.
- [x] Verify valid input invokes the filler once, invalid input skips it, and an exception from it reaches the caller.
- [x] Use `static_assert` to cover conditional `noexcept` and verify the full canonical representation `000000001A0000000000000000` for timestamp `42` with an all-zero suffix.

## 3. Expose a caller-owned monotonic generator

Promote the overflow fix’s internal helper to `ulid::monotonic_generator`, with one previous ULID per instance. Delete copy and move operations. Commit a candidate only after successful generation. Offer throwing `generate` and conditionally `noexcept` `try_generate` with both explicit and system timestamps. Route the existing per-thread convenience method through this implementation.

`generate()` throws `std::overflow_error` on exhaustion, and `try_generate()` returns `std::nullopt`. Apply the same invalid-timestamp and filler-exception policy as in PR 2. Failure preserves the previous ULID, including when a filler throws after writing part of a candidate. The caller owns any changes to its randomness source.

**Checks before merge**

- [x] Cover first use, carry, repeated timestamps, rollback, exhaustion, and recovery at a newer timestamp.
- [x] Count filler calls to verify increments use the stored suffix. Simulate a partially written candidate followed by an exception and verify the previous state still advances correctly on retry.
- [x] Check the copy and move restrictions at compile time and verify two instances maintain separate sequences.

## 4. Add optional randomness adapters

Add `from_byte_source()` and `from_urbg()` as optional helpers in `<ulid.hpp>`. Both borrow their source. Start with URBGs whose advertised range contains a power-of-two number of outcomes and at least 256 values. Derive the number of usable bits from that range, including when a 32-bit engine uses a wider result type. Normalize a supported nonzero minimum before extracting bits.

**Checks before merge**

- [x] Use deterministic fixtures to verify exact bytes, including full-width ranges and their arithmetic boundaries. Check two draws for a 64-bit engine and three for a 32-bit engine.
- [x] Check unsupported ranges at compile time, borrowed-source behavior, `constexpr` where supported, and conditional `noexcept` or exception propagation.

## 5. Replace the default PRNG and remove the copied headers

Keep the engine type private. Have the zero-argument methods share one `std::mt19937_64` per thread, initialized on the first default generation call in that thread. Seed it with multiple `std::random_device` draws via `std::seed_seq` and propagate entropy initialization errors. The caller-supplied overloads use the supplied filler directly. Remove `ulid_t::PRNG` and the copied `random.hpp` and `romuduojr.hpp`. Document the seeding error and show the caller-supplied path.

**Checks before merge**

- [x] Verify with fresh threads and a fixed seed that the convenience methods share the stream and that a failed initialization can be retried.
- [x] Compile and link an installed-package consumer using `<ulid.hpp>` and a custom filler. Verify that stateless and monotonic calls with a supplied filler leave the default engine uninitialized.

## 6. Build a demo against upstream cpp_prngs

Add an opt-in example that includes `<ulid.hpp>` and links to upstream `cpp_prngs::cpp_prngs`. Pin the newest upstream revision that passes the demo build. The current upstream `Random<>::fill_bits()` fills a ten-byte field from RomuDuoJr in two draws. [Upstream implementation](https://github.com/ulfben/cpp_prngs/blob/main/include/rnd/random.hpp) · [Upstream CMake target](https://github.com/ulfben/cpp_prngs/blob/main/CMakeLists.txt)

```cpp
rnd::Random<rnd::RomuDuoJr> rng{42}; // Reproducible demo seed
auto fill = [&rng](ulid::random_field_view bytes) noexcept {
    rng.fill_bits(bytes.data(), bytes.size());
};
auto id = ulid::ulid_t::generate(fill);
```

Finish the README API table and show default generation, a compile-time ULID, a caller-owned monotonic sequence, and the bulk filler. Explain that monotonic order applies within an instance or a default per-thread sequence. The randomness source determines collision resistance across sequences.

**Checks before merge**

- [x] Build and run the demo against the pinned revision in CI.
- [x] Compile the README examples and exercise the core build with examples disabled.

## 7. Fix the readable timestamp boundary

This PR can land any time after packaging. Keep the 35-character readable format for UTC years 1970 through 9999. Throw `std::out_of_range` for readable formatting at year 10000 and later. Start parsing arithmetic in a millisecond-based time point to avoid the intermediate overflow observed on MSVC.

**Checks before merge**

- [x] Round-trip `9999-12-31T23:59:59.999Z`. Reject readable formatting for the first millisecond of year 10000 and the maximum 48-bit timestamp. Round-trip that maximum in canonical Base32.
- [x] Keep calendar validation and Crockford aliases. Verify the simplified parser at compile time.
