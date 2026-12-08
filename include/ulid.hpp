#pragma once
#include "ulid/detail/random.hpp" // from https://github.com/ulfben/cpp_prngs/
#include "ulid/detail/romuduojr.hpp" // from https://github.com/ulfben/cpp_prngs/
#include <array>
#include <chrono>
#include <compare>
#include <concepts>
#include <cstdint>
#include <optional>
#include <ostream>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <format>
#include <charconv>

// cpp_ulid - A small header-only C++23 library for generating, parsing,
// and manipulating ULIDs (Universally Unique Lexicographically Sortable
// Identifiers).
//
// Author: Ulf Benjaminsson
// License: MIT
// Repository: https://github.com/ulfben/cpp_ulid
//
// A ULID is:
//   - a 128-bit value
//   - encoded as 16 big-endian bytes
//   - represented canonically as a 26-character Crockford Base32 string
//   - lexicographically sortable by timestamp
//
// Layout (big-endian):
//   - 48 bits: milliseconds since Unix epoch
//   - 80 bits: randomness
//
// Generating a ULID
// -----------------
//   - ulid_t::generate()
//       Create a ULID using the current timestamp and a per-thread PRNG.
//       IDs from the same millisecond can appear in either order.
//       Throws std::out_of_range if the clock is outside the ULID range.
//
//   - ulid_t::generate(fill), ulid_t::generate(timestamp_ms, fill)
//       Use the system clock or pass a timestamp in milliseconds since the
//       Unix epoch. Your filler receives a random_field_view and writes all
//       ten random bytes. An invalid timestamp throws std::out_of_range.
//
//   - ulid_t::try_generate(fill), ulid_t::try_generate(timestamp_ms, fill)
//       Use the same inputs and get std::nullopt for an invalid timestamp.
//
// Monotonic generation
// --------------------
//   - ulid_t::generate_monotonic()
//       Use the system clock and keep an increasing sequence on this
//       thread. Shares the per-thread PRNG with ulid_t::generate().
//
//   - monotonic_generator
//       Keep an increasing sequence in an object you own. Pass a filler to
//       generate(fill) or try_generate(fill), with an optional explicit
//       timestamp as the first argument. The first call and each newer
//       timestamp use the filler. If the clock stays put or goes backward,
//       keep the previous timestamp and add one to its random field.
//       Each object owns its counter and cannot be copied or moved.
//
// The throwing monotonic methods report an invalid timestamp with
// std::out_of_range and an exhausted random field with std::overflow_error.
// The field is exhausted if every byte is 0xFF and time has not advanced.
// monotonic_generator::try_generate() returns std::nullopt for those errors.
// After a failure, the generator still remembers the last ID it handed out.
//
// All generation methods that take a filler pass its exceptions to the
// caller. A noexcept filler also makes try_generate() noexcept. Pass a
// timestamp and a constexpr filler to generate at compile time.
//
// Adapting a random source
// ------------------------
//   - from_byte_source(next_byte)
//       Fill the random field by calling a byte-returning function ten times.
//
//   - from_urbg(engine)
//       Fill the field from a uniform random bit generator. The engine's
//       output range must have a power-of-two number of values and at least
//       256 values. One draw can supply several bytes.
//
// Both adapters borrow the source. Keep it alive while using the filler.
//
// Constructing and parsing ULIDs
// ------------------------------
//   - ulid_t::from_parts(timestamp_ms, randomness)
//       Build a ULID from a timestamp and ten bytes you already have.
//       Returns std::nullopt if the timestamp won't fit in six bytes.
//
//   - ulid_t::from_string(string_view)
//       Parse a 26-character canonical Crockford Base32 ULID.
//       Accepts lowercase and ambiguous input; returns std::nullopt on error.
//
//   - ulid_t::from_readable_string(string_view)
//       Parse the 35-character human-readable form with a four-digit year
//       "YYYYMMDDThhmmssmmmZxxxxxxxxxxxxxxxx".
//       Can run at compile time and returns std::nullopt on invalid input.
//
//   - ulid_t::from_bytes(span<const byte,16>)
//       Construct a ULID directly from its 16-byte big-endian form.
//
//   - ulid_t::from_uint64s(uint64_t hi, uint64_t lo)
//       Construct from two 64-bit words representing the 128-bit value.
//
// Conversion
// ----------
//   - ulid_t::to_string(), explicit conversion to std::string, operator<<
//       Encode as canonical 26-character Crockford Base32.
//
//   - ulid_t::to_readable_string() const
//       Show the UTC date and time followed by the same random suffix.
//       The 35-character form covers years 1970 through 9999.
//       Later dates throw std::out_of_range.
//
//   - ulid_t::to_bytes() const
//       Return the 16 bytes in big-endian order.
//
//   - ulid_t::as_bytes() const
//       Borrow a span over the 16 bytes.
//
//   - ulid_t::timestamp_ms() const
//       Extract the 48-bit timestamp as milliseconds since Unix epoch.
//
//   - ulid_t::to_uint64s() const
//       Return the 128-bit value as a {hi, lo} pair of 64-bit words.
//
// Ordering
// --------
//   - operator<=>, operator==
//       Compare all 16 bytes, starting with the timestamp.
//
// Notes
// -----
//   - Uses RomuDuoJr by default, but the PRNG backend is pluggable.
//
// Many thanks to Marius Bancila for inspiration:
//   https://mariusbancila.ro/blog/2025/11/27/universally-unique-lexicographically-sortable-identifiers-ulids/

namespace ulid{

	using random_field_view = std::span<std::uint8_t, 10>;

	// Give the filler a view of the random field. It must write all ten bytes.
	template<class Fill>
	concept random_field_source = requires(Fill& fill, random_field_view bytes){
		{ fill(bytes) } -> std::same_as<void>;
	};

	template<class NextByte>
		requires requires(NextByte& next_byte){
			{ next_byte() } -> std::same_as<std::uint8_t>;
		}
	[[nodiscard]] constexpr auto from_byte_source(NextByte& next_byte) noexcept{
		return [&next_byte](random_field_view bytes) constexpr noexcept(noexcept(next_byte())){
			for(auto& byte : bytes){
				byte = next_byte();
			}
		};
	}

	class monotonic_generator;

	namespace detail{
		template<std::uniform_random_bit_generator Rng>
		constexpr int urbg_bit_width() noexcept{
			// Shift the range down to start at zero. If it has 2^n values,
			// its largest offset is n ones in binary. Count those ones at
			// compile time. Any bits left over mean the range is uneven.
			auto largest_offset = Rng::max() - Rng::min();
			int bits = 0;
			while((largest_offset & 1) != 0){
				++bits;
				largest_offset >>= 1;
			}
			return largest_offset == 0 ? bits : 0;
		}

		template<class Rng>
		concept byte_range_urbg = std::uniform_random_bit_generator<Rng> && (urbg_bit_width<Rng>() >= 8);

		// A 1 in bit 48 would need a seventh byte. Subtract one to get
		// the largest number that fits in the six timestamp bytes.
		inline constexpr std::uint64_t max_timestamp_ms = (std::uint64_t{1} << 48) - 1;

		template<class Duration>
		constexpr std::optional<std::uint64_t> timestamp_from_clock(std::chrono::sys_time<Duration> time) noexcept{
			const auto elapsed = time.time_since_epoch();
			// Check before converting to whole milliseconds. A time just before
			// the epoch would otherwise round to zero.
			if(elapsed < Duration::zero()){
				return std::nullopt;
			}
			const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
			if(ms > static_cast<std::chrono::milliseconds::rep>(max_timestamp_ms)){
				return std::nullopt;
			}
			return static_cast<std::uint64_t>(ms);
		}
	}

	template<detail::byte_range_urbg Rng>
	[[nodiscard]] constexpr auto from_urbg(Rng& engine) noexcept{
		return [&engine](random_field_view bytes) constexpr noexcept(noexcept(engine())){
			constexpr auto minimum = Rng::min();
			constexpr int bits_per_draw = detail::urbg_bit_width<Rng>();
			std::size_t written = 0;
			while(written < bytes.size()){
				const auto value = engine() - minimum;
				int remaining_bits = bits_per_draw;
				while(remaining_bits >= 8 && written < bytes.size()){
					// Take the next byte from the high end. Shift it to the
					// bottom, then use 0xFF to keep just those eight bits.
					remaining_bits -= 8;
					bytes[written] = static_cast<std::uint8_t>((value >> remaining_bits) & 0xFF);
					++written;
				}
			}
		};
	}

	class ulid_t final{
	public:
		using byte = std::uint8_t;
		using PRNG = rnd::Random<rnd::RomuDuoJr>;
		// Feel free to replace RomuDuoJr with any PRNG you like (e.g. std::mt19937).
		// RomuDuoJr is the default here because it is tiny, extremely fast, and produces
		// good statistical quality for non-cryptographic identifiers.
		// see: https://github.com/ulfben/cpp_prngs/ for benchmarks and more information

		[[nodiscard]] static ulid_t generate(){
			const auto timestamp_ms = current_timestamp();
			auto id = with_timestamp(timestamp_ms);
			fill_with_default_rng(timestamp_ms, id.random_bytes());
			return id;
		}

		[[nodiscard]] static ulid_t generate_monotonic();

		template<random_field_source Fill>
		[[nodiscard]] static ulid_t generate(Fill&& fill){
			return generate_at(current_timestamp(), fill);
		}

		template<random_field_source Fill>
		[[nodiscard]] constexpr static ulid_t generate(std::uint64_t timestamp_ms, Fill&& fill){
			const auto id = try_generate(timestamp_ms, fill);
			if(!id){
				throw std::out_of_range{"Timestamp does not fit in a ULID"};
			}
			return *id;
		}

		template<random_field_source Fill>
		[[nodiscard]] static std::optional<ulid_t> try_generate(Fill&& fill)
			noexcept(std::is_nothrow_invocable_v<Fill&, random_field_view&>){
			const auto timestamp_ms = now_ms();
			if(!timestamp_ms){
				return std::nullopt;
			}
			return generate_at(*timestamp_ms, fill);
		}

		template<random_field_source Fill>
		[[nodiscard]] constexpr static std::optional<ulid_t> try_generate(std::uint64_t timestamp_ms, Fill&& fill)
			noexcept(std::is_nothrow_invocable_v<Fill&, random_field_view&>){
			if(timestamp_ms > detail::max_timestamp_ms){
				return std::nullopt;
			}
			return generate_at(timestamp_ms, fill);
		}

		[[nodiscard]] constexpr static std::optional<ulid_t>
		from_parts(std::uint64_t timestamp_ms, std::span<const byte, 10> randomness) noexcept{
			if(timestamp_ms > detail::max_timestamp_ms){
				return std::nullopt;
			}
			auto id = with_timestamp(timestamp_ms);
			auto bytes = id.random_bytes();
			for(std::size_t i = 0; i < bytes.size(); ++i){
				bytes[i] = randomness[i];
			}
			return id;
		}

		[[nodiscard]] constexpr static ulid_t from_bytes(std::span<const byte, 16> bytes) noexcept{
			ulid_t ulid{}; // manual copy to avoid pulling in <algorithm>. sorry for the crime scene!
			ulid.data = {bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7],
				bytes[8], bytes[9], bytes[10],bytes[11],bytes[12],bytes[13],bytes[14],bytes[15]
			};
			return ulid;
		}

		[[nodiscard]] constexpr static ulid_t from_uint64s(std::uint64_t hi, std::uint64_t lo) noexcept{
			ulid_t ulid{};
			write_big_endian<8>(hi, ulid.high_bytes());
			write_big_endian<8>(lo, ulid.low_bytes());
			return ulid;
		}

		[[nodiscard]] constexpr static std::optional<ulid_t> from_string(std::string_view s) noexcept{
			if(s.size() != 26){ return std::nullopt; }
			std::array<std::uint64_t, 3> acc{}; // 192-bit accumulator: acc[0] = least significant 64 bits        
			for(char ch : s){
				auto v_opt = decode_crockford(ch);
				if(!v_opt){ return std::nullopt; }
				std::uint64_t carry = *v_opt; //carry = 0..31      
				for(auto& a : acc){
					const std::uint64_t new_carry = a >> (64 - 5);
					a = (a << 5) | carry;
					carry = new_carry;
				}
			}
			// Optional canonicality check: top 2 bits of 130-bit value should be zero.
			// Those are bits 128 and 129, which correspond to the lowest 2 bits of acc[2].        
			if((acc[2] & 0x3u) != 0){
				return std::nullopt;
			}
			// acc[1] holds the high half (bits 64..127), acc[0] the low half (bits 0..63).
			return from_uint64s(acc[1], acc[0]);
		}

		// Note: from_readable_string() is an extension and not part of the ULID standard.
		// Expects "YYYYMMDDThhmmssmmmZrrrrrrrrrrrrrrrr" (35 chars).
		// Timestamp ends at Z, after which follows 16-char Crockford Base32 randomness (same as canonical ULID)
		[[nodiscard]] constexpr static std::optional<ulid_t> from_readable_string(std::string_view s) noexcept{
			if(s.size() != 35 || s[8] != 'T' || s[18] != 'Z'){
				return std::nullopt;
			}			

			auto parse_u32 = [](std::string_view s, std::size_t pos, std::size_t len) noexcept -> std::optional<unsigned>{
				unsigned v{}; 
				const char* first = s.data() + pos; 
				const char* last = first + len;
				auto rc = std::from_chars(first, last, v);
				if(rc.ec != std::errc{} || rc.ptr != last){
					return std::nullopt;
				}
				return v;
			};

			auto year_num = parse_u32(s, 0, 4); //0..3   year
			auto month_num = parse_u32(s, 4, 2); // 4..5   month
			auto day_num = parse_u32(s, 6, 2); //6..7   day
			auto hour_num = parse_u32(s, 9, 2); //8 = 'T', 9..10  hour
			auto minute_num = parse_u32(s, 11, 2); //11..12 minute
			auto second_num = parse_u32(s, 13, 2); //13..14 second
			auto millis_num = parse_u32(s, 15, 3); //15..17 millisecond

			if(!year_num || !month_num || !day_num || !hour_num || !minute_num || !second_num || !millis_num){
				return std::nullopt;
			}
			if(*hour_num > 23 || *minute_num > 59 || *second_num > 59){
				return std::nullopt; // Reject times like 24:00 instead of rolling into the next day.
			}
			
			using namespace std::chrono;

			year_month_day ymd{
				year{static_cast<int>(*year_num)},
				month{*month_num},
				day{*day_num}
			};
			if(!ymd.ok()){ //calendar validation (feb 30 etc)
				return std::nullopt;
			}
						
			// Start from midnight UTC. Count in milliseconds from the start so
			// the intermediate hours and minutes can't overflow on distant dates.
			const sys_time<milliseconds> day_tp{sys_days{ymd}};

			// Add the time-of-day components
			// The resulting time_point will have millisecond precision.
			const auto tp =
				day_tp
				+ hours{*hour_num}
				+ minutes{*minute_num}
				+ seconds{*second_num}
			+ milliseconds{*millis_num};
			
			const auto timestamp_ms = detail::timestamp_from_clock(tp);
			if(!timestamp_ms){
				return std::nullopt;
			}

			// Both formats use the same 16 Base32 digits for the random field.
			// Give from_string() a zero timestamp and the original suffix, then
			// replace the first six bytes with the timestamp from the date.
			std::array<char, 26> canonical{};
			canonical.fill('0');
			s.copy(canonical.data() + 10, 16, 19);
			auto id = from_string(std::string_view{canonical.data(), canonical.size()});
			if(!id){
				return std::nullopt;
			}
			write_big_endian<6>(*timestamp_ms, id->timestamp_bytes());
			return id;
		}

		[[nodiscard]] constexpr std::string to_string() const{
			return encode_base32(data);
		}

		[[nodiscard]] constexpr explicit operator std::string() const{
			return to_string();
		}

		[[nodiscard]] constexpr std::array<byte, 16> to_bytes() const noexcept{
			return data;
		}

		[[nodiscard]] constexpr std::span<const byte, 16> as_bytes() const noexcept{
			return std::span<const byte, 16>(data);
		}

		[[nodiscard]] constexpr std::pair<std::uint64_t, std::uint64_t> to_uint64s() const noexcept{
			const auto bytes = as_bytes();
			const std::uint64_t hi = read_big_endian_u64(bytes.first<8>());
			const std::uint64_t lo = read_big_endian_u64(bytes.last<8>());
			return {hi, lo};
		}	

		// Note: to_readable_string() is an extension and not part of the ULID standard.
		// It rewrites the ULID timestamp: the first 10 Base32 chars are replaced with
		// a 19-character UTC datetime in compact ISO8601 form (YYYYMMDDThhmmssmmmZ).
		// The random 16-character suffix is preserved unchanged.
		// With a four-digit year, the result has 35 characters, keeps millisecond
		// precision, and sorts in the same order as the canonical ULID.
		[[nodiscard]] std::string to_readable_string() const{
			using namespace std::chrono;
			using sys_ms = std::chrono::sys_time<std::chrono::milliseconds>;
			const auto tp = sys_ms{milliseconds{timestamp_ms()}};
			constexpr auto first_five_digit_year = sys_days{year{10000}/January/1};
			if(tp >= first_five_digit_year){
				throw std::out_of_range{"Readable ULID format requires a four-digit year"};
			}
			const auto ms = duration_cast<milliseconds>(tp.time_since_epoch());
			std::string out = std::format("{:%Y%m%dT%H%M%S}{}Z", //YYYYMMDDThhmmssnnnZ, 19 chars for date-time
				floor<std::chrono::seconds>(tp),
				std::format("{:03}", ms.count() % 1000) //handle milliseconds manually
			);
			const auto full = to_string();				// 26 chars: 10 ts + 16 random
			out.append(full.begin() + 10, full.end());  // append last 16 chars			
			return out; // Final form: "YYYYMMDDThhmmssmmmZrrrrrrrrrrrrrrrr" (35 chars)
		}

		[[nodiscard]] constexpr std::uint64_t timestamp_ms() const noexcept{
			std::uint64_t ts = 0;
			for(const byte b : timestamp_bytes()){
				ts = (ts << 8) | static_cast<std::uint64_t>(b);
			}
			return ts;
		}

		constexpr auto operator<=>(const ulid_t&) const = default;

	private:
		friend class monotonic_generator;

		static constexpr char ENCODING[32] = {
			'0','1','2','3','4','5','6','7','8','9',
			'A','B','C','D','E','F','G','H','J','K',
			'M','N','P','Q','R','S','T','V','W','X',
			'Y','Z'
		};

		std::array<byte, 16> data{};

		// Put the timestamp in the first six bytes. The last ten start at zero.
		constexpr static ulid_t with_timestamp(std::uint64_t timestamp_ms) noexcept{
			ulid_t id{};
			write_big_endian<6>(timestamp_ms, id.timestamp_bytes());
			return id;
		}

		template<random_field_source Fill>
		constexpr static ulid_t generate_at(std::uint64_t timestamp_ms, Fill& fill)
			noexcept(std::is_nothrow_invocable_v<Fill&, random_field_view&>){
			auto id = with_timestamp(timestamp_ms);
			auto bytes = id.random_bytes();
			fill(bytes);
			return id;
		}

		// Both default generation methods draw from the same engine on this thread.
		static void fill_with_default_rng(std::uint64_t timestamp_ms, random_field_view bytes) noexcept{
			static thread_local auto rng = PRNG{salted_seed(timestamp_ms)};
			for(auto& b : bytes){
				b = rng.bits_as<byte>();
			}
		}

		constexpr std::span<byte, 6> timestamp_bytes() noexcept{
			return std::span<byte, 6>{data.begin(), 6};
		}
		constexpr std::span<const byte, 6> timestamp_bytes() const noexcept{
			return std::span<const byte, 6>{data.cbegin(), 6};
		}
		constexpr random_field_view random_bytes() noexcept{
			return random_field_view{data.begin() + 6, 10};
		}
		constexpr std::span<byte, 8> high_bytes() noexcept{
			return std::span<byte, 8>{data.begin(), 8};
		}
		constexpr std::span<byte, 8> low_bytes() noexcept{
			return std::span<byte, 8>{data.begin() + 8, 8};
		}

		static std::optional<std::uint64_t> now_ms() noexcept{
			return detail::timestamp_from_clock(std::chrono::system_clock::now());
		}

		static std::uint64_t current_timestamp(){
			const auto timestamp_ms = now_ms();
			if(!timestamp_ms){
				throw std::out_of_range{"System time is outside the ULID timestamp range"};
			}
			return *timestamp_ms;
		}

		constexpr static std::string encode_base32(std::span<const byte, 16> bytes){
			// interpret the 16 bytes as a single 128-bit big-endian integer: N = (hi << 64) | lo
			// interpret the 16 bytes as a single 128-bit big-endian integer: N = (hi << 64) | lo
			const std::uint64_t hi = read_big_endian_u64(bytes.first<8>());
			const std::uint64_t lo = read_big_endian_u64(bytes.last<8>());

			// we want 26 digits, each is 5 bits, covering bits 125..0 of the 128-bit value.
			std::string out(26, '0');
			for(int i = 0; i < 26; ++i){
				const auto digit = extract_digit(hi, lo, i);
				out[i] = ENCODING[digit];
			}
			return out;
		}

		constexpr static std::uint32_t extract_digit(std::uint64_t hi, std::uint64_t lo, int index) noexcept{
			const int shift = 125 - (5 * index); // bit index of MSB of this 5-bit digit
			if(shift == 0){ // Lowest 5 bits of N
				return static_cast<std::uint32_t>(lo & 0x1Fu);
			} else if(shift < 64){ // digit spans (possibly) across hi/lo; use the low 64 bits of (N >> shift)
				const std::uint64_t part = (hi << (64 - shift)) | (lo >> shift);
				return static_cast<std::uint32_t>(part & 0x1Fu);
			}
			return static_cast<std::uint32_t>((hi >> (shift - 64)) & 0x1Fu); // shift in [64, 125], only hits hi		 	
		}

		constexpr static bool increment_big_endian(std::span<byte, 10> rand) noexcept{
			for(auto it = rand.rbegin(); it != rand.rend(); ++it){ // ULID is big-endian, so increment from least significant byte (back)
				if(*it != 0xFF){
					++(*it);
					return true;
				}
				// 0xFF rolls over to zero, so carry the 1 to the byte on the left.
				*it = 0;
			}
			return false;
		}

		//helper for extracting bytes in big-endian order
		// Start with the most significant byte. Shift it into the bottom eight
		// bits, then keep just those eight bits with the mask 0xFF.
		template<std::size_t N>
		constexpr static void write_big_endian(std::uint64_t value, std::span<byte, N> out) noexcept{
			static_assert(N <= 8);
			for(std::size_t i = 0; i < N; ++i){
				out[i] = static_cast<byte>((value >> ((N - 1 - i) * 8)) & 0xFF);
			}
		}

		constexpr static std::uint64_t read_big_endian_u64(std::span<const byte, 8> in) noexcept{
			std::uint64_t v = 0;
			for(byte b : in){
				v = (v << 8) | static_cast<std::uint64_t>(b);
			}
			return v;
		}

		constexpr static std::optional<std::uint8_t> decode_crockford(char c) noexcept{
			using u = std::uint8_t;
			switch(c){
			case '0': case 'O': case 'o': return u{0};
			case '1': case 'I': case 'i': case 'L': case 'l': return u{1};
			case '2': return u{2};
			case '3': return u{3};
			case '4': return u{4};
			case '5': return u{5};
			case '6': return u{6};
			case '7': return u{7};
			case '8': return u{8};
			case '9': return u{9};
			case 'A': case 'a': return u{10};
			case 'B': case 'b': return u{11};
			case 'C': case 'c': return u{12};
			case 'D': case 'd': return u{13};
			case 'E': case 'e': return u{14};
			case 'F': case 'f': return u{15};
			case 'G': case 'g': return u{16};
			case 'H': case 'h': return u{17};
			case 'J': case 'j': return u{18};
			case 'K': case 'k': return u{19};
			case 'M': case 'm': return u{20};
			case 'N': case 'n': return u{21};
			case 'P': case 'p': return u{22};
			case 'Q': case 'q': return u{23};
			case 'R': case 'r': return u{24};
			case 'S': case 's': return u{25};
			case 'T': case 't': return u{26};
			case 'V': case 'v': return u{27};
			case 'W': case 'w': return u{28};
			case 'X': case 'x': return u{29};
			case 'Y': case 'y': return u{30};
			case 'Z': case 'z': return u{31};
			default:
				return std::nullopt;
			}
		}

		//helper for mixing in per-thread entropy, ensuring each thread has its own random stream
		static std::uint64_t salted_seed(std::uint64_t timestamp) noexcept{
			static thread_local std::uint64_t dummy{};
			auto salt = reinterpret_cast<std::uintptr_t>(&dummy);
			return timestamp ^ static_cast<std::uint64_t>(salt);
		}

	};

	// Each object remembers the last ID in its own sequence.
	class monotonic_generator final{
	public:
		constexpr monotonic_generator() noexcept = default;

		// Two copies of the same counter could hand out the same next ID.
		monotonic_generator(const monotonic_generator&) = delete;
		monotonic_generator& operator=(const monotonic_generator&) = delete;
		monotonic_generator(monotonic_generator&&) = delete;
		monotonic_generator& operator=(monotonic_generator&&) = delete;

		template<random_field_source Fill>
		[[nodiscard]] ulid_t generate(Fill&& fill){
			return generate(ulid_t::current_timestamp(), fill);
		}

		template<random_field_source Fill>
		[[nodiscard]] constexpr ulid_t generate(std::uint64_t timestamp_ms, Fill&& fill){
			if(timestamp_ms > detail::max_timestamp_ms){
				throw std::out_of_range{"Timestamp does not fit in a ULID"};
			}
			const auto id = try_advance(timestamp_ms, fill);
			if(!id){
				throw std::overflow_error{"Monotonic ULID random field exhausted"};
			}
			return *id;
		}

		template<random_field_source Fill>
		[[nodiscard]] std::optional<ulid_t> try_generate(Fill&& fill)
			noexcept(std::is_nothrow_invocable_v<Fill&, random_field_view&>){
			const auto timestamp_ms = ulid_t::now_ms();
			if(!timestamp_ms){
				return std::nullopt;
			}
			return try_advance(*timestamp_ms, fill);
		}

		template<random_field_source Fill>
		[[nodiscard]] constexpr std::optional<ulid_t> try_generate(std::uint64_t timestamp_ms, Fill&& fill)
			noexcept(std::is_nothrow_invocable_v<Fill&, random_field_view&>){
			if(timestamp_ms > detail::max_timestamp_ms){
				return std::nullopt;
			}
			return try_advance(timestamp_ms, fill);
		}

	private:
		std::optional<ulid_t> last;

		template<random_field_source Fill>
		constexpr std::optional<ulid_t> try_advance(std::uint64_t timestamp_ms, Fill& fill)
			noexcept(std::is_nothrow_invocable_v<Fill&, random_field_view&>){
			if(!last || timestamp_ms > last->timestamp_ms()){
				// Finish filling the new ID before replacing the previous one.
				const auto next = ulid_t::generate_at(timestamp_ms, fill);
				last = next;
				return next;
			}

			// Reuse the last timestamp if the clock stays put or moves backward.
			// Increment a copy so overflow leaves the old suffix at all 0xFF.
			auto next = *last;
			if(!ulid_t::increment_big_endian(next.random_bytes())){
				return std::nullopt;
			}
			last = next;
			return next;
		}
	};

	inline ulid_t ulid_t::generate_monotonic(){
		static thread_local monotonic_generator generator;
		const auto timestamp_ms = current_timestamp();
		return generator.generate(timestamp_ms, [timestamp_ms](random_field_view bytes) noexcept{
			fill_with_default_rng(timestamp_ms, bytes);
		});
	}

	inline std::ostream& operator<<(std::ostream& os, const ulid_t& id){
		return os << id.to_string();
	}
} //namespace ulid
