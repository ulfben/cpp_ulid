#pragma once
#include <assert.h>
#include <stdint.h> // AVR-libc provides <stdint.h>, but not the C++ <cstdint> wrapper.
#include <limits.h>

#if __cplusplus >= 202002L || (defined(_MSVC_LANG) && _MSVC_LANG >= 202002L)
#include <bit>
#endif

namespace rnd::detail {
    template <class T>
    [[nodiscard]] constexpr T rotl(T value, unsigned shift) noexcept{
#if defined(__cpp_lib_bitops) && __cpp_lib_bitops >= 201907L
        return std::rotl(value, static_cast<int>(shift));
#else
        constexpr unsigned digits = sizeof(T) * CHAR_BIT;
        const unsigned amount = shift % digits;
        return amount == 0 ? value : static_cast<T>((value << amount) | (value >> (digits - amount)));
#endif
    }

    template <class T>
    [[nodiscard]] constexpr T rotr(T value, unsigned shift) noexcept{
#if defined(__cpp_lib_bitops) && __cpp_lib_bitops >= 201907L
        return std::rotr(value, static_cast<int>(shift));
#else
        constexpr unsigned digits = sizeof(T) * CHAR_BIT;
        const unsigned amount = shift % digits;
        return amount == 0 ? value : static_cast<T>((value >> amount) | (value << (digits - amount)));
#endif
    }
}


/*
  RomuDuoJr - Modern C++ Port

  Based on "xromu2jr.h" by Rhet Butler (public domain):
  https://github.com/Almightygir/rhet_RNG/blob/main/xromu2jr.h

  "xromu2jr.h" is based on Mark Overton's Romu family:
  https://romu-random.org/

  Featured as a top performer in Rhet Butler's "RNG Battle Royale" (2020):
  https://web.archive.org/web/20220704174727/https://rhet.dev/wheel/rng-battle-royale-47-prngs-9-consoles/

  The seed initializer uses mixing derived from Pelle Evensen's public-domain NASAM mixer family:
  https://mostlymangling.blogspot.com/2020/01/nasam-not-another-strange-acronym-mixer.html

  C++ port and modifications by Ulf Benjaminsson, 2025
  https://github.com/ulfben/cpp_prngs/

  Licensed under the MIT License. See LICENSE.md for details.
*/
namespace rnd {

    class RomuDuoJr final{
        using u64 = uint64_t;
        u64 x;
        u64 y;

        struct Direct{}; //tag for from_state()
        //private constructor to allow factory function from_state() to bypass the seeding routines.
        constexpr RomuDuoJr(u64 xstate, u64 ystate, Direct) noexcept
            : x(xstate), y(ystate){
            assert((x | y) != 0 && "RomuDuoJr all-zero state is invalid");
        }
    public:
        using result_type = u64;
        using seed_type = u64;
        struct state_type{
            u64 x;
            u64 y;
        };

        constexpr RomuDuoJr() noexcept : RomuDuoJr(0xFEEDFACEFEEDFACEULL){}

        explicit constexpr RomuDuoJr(seed_type seed) noexcept
            : x(0x9E6C63D0676A9A99ULL), y(~seed - seed){
            // Initialize x to a fixed odd constant, y to ~seed – seed.
            // Then do two rounds of NASAM-style mixing + a rotate‐multiply step on x.  
            // Rhet Butler empirically tuned this and proved it robust even with low-entropy seeds:
                // - All 32-bit seeds tested, no output cycles found in first 2^24 outputs
                // - All 16-bit seeds tested, no output cycles found in first 2^36 outputs
            // ergo: the initializer reliably avoids short-period or degenerate states, even when under-seeded.
            y *= x;
            y = y ^ (y >> 23) ^ (y >> 51);
            y *= x;
            x *= rnd::detail::rotl(y, 27);
            y = y ^ (y >> 23) ^ (y >> 51);
        }

        constexpr void seed() noexcept{
            *this = RomuDuoJr{};
        }

        constexpr void seed(seed_type seed) noexcept{
            *this = RomuDuoJr{seed};
        }

        //factory function to create a RomuDuoJr from a state, bypassing the seeding routines.
        constexpr state_type state() const noexcept{
            return {x, y};
        }

        static constexpr RomuDuoJr from_state(state_type state) noexcept{
            return RomuDuoJr{state.x, state.y, Direct{}};
        }

        constexpr result_type next() noexcept{
            const u64 old_x = x;
            x = y * 15241094284759029579ULL;
            y = rnd::detail::rotl(y - old_x, 27);
            return old_x;
        }

        constexpr result_type operator()() noexcept{
            return next();
        }

        constexpr void discard(result_type n) noexcept{
            while(n--){
                next();
            }
        }

        static constexpr result_type(min)() noexcept{ // Parentheses prevent expansion of Arduino's min macro.
            return result_type{0};
        }

        static constexpr result_type(max)() noexcept{ // Parentheses prevent expansion of Arduino's max macro.
           // Equivalent to std::numeric_limits<result_type>::max(), but <limits> is not available on AVR-libc.
            return static_cast<result_type>(~result_type{0});
        }

        constexpr bool operator==(const RomuDuoJr& rhs) const noexcept{
            return x == rhs.x && y == rhs.y;
        }
        constexpr bool operator!=(const RomuDuoJr& rhs) const noexcept{
            return !(*this == rhs);
        }
    };

} // namespace rnd
