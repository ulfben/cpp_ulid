#include <ulid.hpp>
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <compare>
#include <concepts>
#include <future>
#include <gtest/gtest.h>
#include <limits>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>
#include <sstream>

namespace {
	using ulid::ulid_t;

	static_assert(sizeof(ulid_t) == 16);
	static_assert(std::is_trivially_copyable_v<ulid_t>);
	static_assert(std::is_standard_layout_v<ulid_t>);
	static_assert(std::regular<ulid_t>);

	//helper
	// Crockford Base32 alphabet from the spec:
		// 0123456789ABCDEFGHJKMNPQRSTVWXYZ
	constexpr static bool is_crockford_char(char c) noexcept{
		switch(c){
		case '0': case '1': case '2': case '3': case '4':
		case '5': case '6': case '7': case '8': case '9':
		case 'A': case 'B': case 'C': case 'D': case 'E':
		case 'F': case 'G': case 'H': case 'J': case 'K':
		case 'M': case 'N': case 'P': case 'Q': case 'R':
		case 'S': case 'T': case 'V': case 'W': case 'X':
		case 'Y': case 'Z':
			return true;
		default:
			return false;
		}
	};

// Helper: construct a ULID byte array from a 48-bit timestamp
// Timestamp is encoded big-endian in bytes[0..5], rest of the bytes are set to 0.
	static std::array<ulid_t::byte, 16> make_bytes_from_timestamp(std::uint64_t ts) noexcept{
		std::array<ulid_t::byte, 16> bytes{};
		// write 48-bit big-endian timestamp into bytes[0..5]
		for(int i = 0; i < 6; ++i){
			bytes[i] = static_cast<ulid_t::byte>(
				(ts >> ((5 - i) * 8)) & 0xFFu
				);
		}
		// bytes[6..15] remain zero
		return bytes;
	}

	TEST(Ulid, AllZeroBytesRoundtrip){
		ulid_t zero{}; // default-initialized, all bytes zero
		auto str = zero.to_string();

		// Should parse back successfully
		auto parsed_opt = ulid_t::from_string(str);
		ASSERT_TRUE(parsed_opt.has_value());

		EXPECT_EQ(*parsed_opt, zero);
	}

	TEST(Ulid, ToStringHasCorrectLengthAndAlphabet){
		auto id = ulid_t::generate();
		auto s = id.to_string();

		ASSERT_EQ(s.size(), 26u);

		for(char c : s){
			ASSERT_TRUE(is_crockford_char(c))
				<< "Unexpected character in ULID string: " << c;
		}
	}

	TEST(Ulid, FromPartsStoresTimestampBeforeRandomBytes){
		constexpr std::array<ulid_t::byte, 10> random_bytes{10, 11, 12, 13, 14, 15, 16, 17, 18, 19};
		constexpr auto id = ulid_t::from_parts(0x0102'0304'0506, random_bytes);
		static_assert(id.has_value());
		constexpr std::array<ulid_t::byte, 16> expected{1, 2, 3, 4, 5, 6, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19};
		static_assert(ulid_t::from_bytes(expected) == *id);
		EXPECT_EQ(id->to_bytes(), expected);
		EXPECT_FALSE(ulid_t::from_parts(0x1'0000'0000'0000, random_bytes).has_value());
	}

	TEST(Ulid, ExplicitGenerationChecksTimestampBeforeFilling){
		constexpr std::uint64_t last_timestamp = 0xFFFF'FFFF'FFFF;
		int fill_calls = 0;
		const auto fill = [&fill_calls](ulid::random_field_view& bytes) noexcept{
			++fill_calls;
			std::fill(bytes.begin(), bytes.end(), 0xAB);
		};
		static_assert(noexcept(ulid_t::try_generate(last_timestamp, fill)));
		static_assert(noexcept(ulid_t::try_generate(fill)));

		EXPECT_FALSE(ulid_t::try_generate(last_timestamp + 1, fill).has_value());
		EXPECT_THROW(static_cast<void>(ulid_t::generate(last_timestamp + 1, fill)), std::out_of_range);
		EXPECT_EQ(fill_calls, 0);

		const auto first = ulid_t::try_generate(0, fill);
		ASSERT_TRUE(first.has_value());
		EXPECT_EQ(first->timestamp_ms(), 0u);
		EXPECT_EQ(fill_calls, 1);
		const auto last = ulid_t::generate(last_timestamp, fill);
		EXPECT_EQ(last.timestamp_ms(), last_timestamp);
		EXPECT_EQ(fill_calls, 2);
		const auto suffix = last.as_bytes().last<10>();
		EXPECT_TRUE(std::all_of(suffix.begin(), suffix.end(), [](auto byte){ return byte == 0xAB; }));
	}

	TEST(Ulid, ClockTimestampChecksEpochAndRange){
		using namespace std::chrono;
		using ulid::detail::timestamp_from_clock;
		const auto epoch = sys_time<nanoseconds>{};
		EXPECT_FALSE(timestamp_from_clock(epoch - nanoseconds{1}).has_value());
		EXPECT_EQ(timestamp_from_clock(epoch), std::uint64_t{0});
		EXPECT_EQ(timestamp_from_clock(epoch + microseconds{1500}), std::uint64_t{1});

		constexpr auto last_timestamp = milliseconds{0xFFFF'FFFF'FFFFLL};
		EXPECT_EQ(timestamp_from_clock(sys_time<milliseconds>{last_timestamp}),
			static_cast<std::uint64_t>(last_timestamp.count()));
		EXPECT_FALSE(timestamp_from_clock(sys_time<milliseconds>{last_timestamp + milliseconds{1}}).has_value());
	}

	TEST(Ulid, SystemClockGenerationUsesSuppliedRandomness){
		int fill_calls = 0;
		const auto fill = [&fill_calls](ulid::random_field_view bytes) noexcept{
			++fill_calls;
			std::fill(bytes.begin(), bytes.end(), 0x42);
		};

		const auto id = ulid_t::generate(fill);
		const auto maybe_id = ulid_t::try_generate(fill);
		ASSERT_TRUE(maybe_id.has_value());
		EXPECT_EQ(fill_calls, 2);
		std::array<ulid_t::byte, 10> expected{};
		expected.fill(0x42);
		EXPECT_TRUE(std::ranges::equal(id.as_bytes().last<10>(), expected));
		EXPECT_TRUE(std::ranges::equal(maybe_id->as_bytes().last<10>(), expected));
	}

	TEST(Ulid, FillerExceptionsPropagate){
		const auto fail = [](ulid::random_field_view bytes){
			bytes.front() = 0xFF;
			throw std::runtime_error{"Filler failed"};
		};
		static_assert(!noexcept(ulid_t::try_generate(42, fail)));
		static_assert(!noexcept(ulid_t::try_generate(fail)));
		EXPECT_THROW(static_cast<void>(ulid_t::try_generate(42, fail)), std::runtime_error);
		EXPECT_THROW(static_cast<void>(ulid_t::try_generate(fail)), std::runtime_error);
		EXPECT_THROW(static_cast<void>(ulid_t::generate(42, fail)), std::runtime_error);
		EXPECT_THROW(static_cast<void>(ulid_t::generate(fail)), std::runtime_error);
	}

	// Forty-two is 1 * 32 + 10, so its timestamp ends in "1A" in Crockford Base32.
	constexpr auto fill_zero = [](ulid::random_field_view bytes) noexcept{
		for(auto& byte : bytes){
			byte = 0;
		}
	};
	constexpr auto fixed_id = ulid_t::try_generate(42, fill_zero);
	static_assert(fixed_id.has_value());
	static_assert(fixed_id->to_string() == "000000001A0000000000000000");

	template<class Work>
	auto run_on_fresh_thread(Work work){
		// Use a new thread for clean thread-local state. The future also
		// passes any exception from the worker back to the test.
		std::packaged_task task{std::move(work)};
		auto result = task.get_future();
		std::jthread worker{std::move(task)};
		return result.get();
	}

	TEST(Ulid, ConvenienceMethodsShareOneEnginePerThread){
		std::mt19937_64 expected_engine{42};
		const auto fill = ulid::from_urbg(expected_engine);
		const auto expected_first = ulid_t::generate(42, fill);
		const auto expected_second = ulid_t::generate(42, fill);

		const auto generate_on_fresh_thread = []{
			// Use a known seed and start with an empty monotonic sequence.
			ulid::detail::default_engine([]{ return std::mt19937_64{42}; });
			return std::array{ulid_t::generate(), ulid_t::generate_monotonic()};
		};

		for(int thread = 0; thread < 2; ++thread){
			const auto [first, second] = run_on_fresh_thread(generate_on_fresh_thread);
			EXPECT_TRUE(std::ranges::equal(first.as_bytes().last<10>(), expected_first.as_bytes().last<10>()));
			EXPECT_TRUE(std::ranges::equal(second.as_bytes().last<10>(), expected_second.as_bytes().last<10>()));
		}
	}

	TEST(Ulid, DefaultEngineInitializationCanRetryAfterFailure){
		struct result{
			bool stayed_empty;
			bool reused_engine;
			int attempts;
		};

		const auto retry_on_fresh_thread = []{
			int attempts = 0;
			const auto seed = [&attempts]{
				if(++attempts == 1){
					throw std::runtime_error{"Seeding failed"};
				}
				return std::mt19937_64{42};
			};

			bool stayed_empty = false;
			try{
				ulid::detail::default_engine(seed);
			}catch(const std::runtime_error&){
				stayed_empty = !ulid::detail::default_engine_slot().has_value();
			}
			auto& first = ulid::detail::default_engine(seed);
			auto& second = ulid::detail::default_engine(seed);
			return result{stayed_empty, &first == &second, attempts};
		};

		const auto outcome = run_on_fresh_thread(retry_on_fresh_thread);
		EXPECT_TRUE(outcome.stayed_empty);
		EXPECT_TRUE(outcome.reused_engine);
		EXPECT_EQ(outcome.attempts, 2);
	}

	TEST(Ulid, CallerSuppliedFillerLeavesDefaultEngineUninitialized){
		const auto generate_on_fresh_thread = []{
			static_cast<void>(ulid_t::generate(fill_zero));
			const bool empty_after_stateless = !ulid::detail::default_engine_slot().has_value();
			ulid::monotonic_generator sequence;
			static_cast<void>(sequence.generate(fill_zero));
			return empty_after_stateless && !ulid::detail::default_engine_slot().has_value();
		};
		EXPECT_TRUE(run_on_fresh_thread(generate_on_fresh_thread));
	}

	template<class Word, Word Minimum, Word Maximum, std::size_t N>
	struct scripted_urbg{
		std::array<Word, N> values;
		std::size_t draws = 0;

		static constexpr Word min() noexcept{ return Minimum; }
		static constexpr Word max() noexcept{ return Maximum; }

		constexpr Word operator()() noexcept{
			const auto index = draws++;
			return index < values.size() ? values[index] : Minimum;
		}
	};

	template<class Source>
	concept has_urbg_adapter = requires(Source& source){ ulid::from_urbg(source); };

	static_assert(has_urbg_adapter<std::mt19937>);
	static_assert(has_urbg_adapter<std::mt19937_64>);
	static_assert(!has_urbg_adapter<std::minstd_rand>);
	static_assert(has_urbg_adapter<scripted_urbg<std::uint8_t, 0, 0xFF, 1>>);
	static_assert(!has_urbg_adapter<scripted_urbg<std::uint8_t, 0, 0x7F, 1>>);
	static_assert(!has_urbg_adapter<scripted_urbg<std::uint16_t, 0, 0x100, 1>>);
	static_assert(!has_urbg_adapter<scripted_urbg<std::uint16_t, 0, 0x2FF, 1>>);

	static_assert([]{
		std::uint8_t next = 0;
		auto next_byte = [&next]() noexcept{ return next++; };
		const auto fill = ulid::from_byte_source(next_byte);
		const auto id = ulid_t::try_generate(42, fill);
		return id && id->as_bytes().back() == 9 && next == 10;
	}());

	static_assert([]{
		scripted_urbg<std::uint64_t, 0, std::numeric_limits<std::uint64_t>::max(), 2> engine{
			{0x0102'0304'0506'0708, 0x090A'BEEF'CAFE'1234}
		};
		const auto fill = ulid::from_urbg(engine);
		const auto id = ulid_t::try_generate(42, fill);
		return id && id->as_bytes().back() == 10 && engine.draws == 2;
	}());

	TEST(Ulid, ByteSourceAdapterBorrowsAndAdvancesItsSource){
		std::uint8_t next = 0;
		auto next_byte = [&next]() noexcept{ return next++; };
		const auto fill = ulid::from_byte_source(next_byte);
		static_assert(noexcept(ulid_t::try_generate(42, fill)));
		const auto first = ulid_t::generate(42, fill);
		const auto second = ulid_t::generate(42, fill);
		constexpr std::array<ulid_t::byte, 10> first_bytes{0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
		constexpr std::array<ulid_t::byte, 10> second_bytes{10, 11, 12, 13, 14, 15, 16, 17, 18, 19};
		EXPECT_TRUE(std::ranges::equal(first.as_bytes().last<10>(), first_bytes));
		EXPECT_TRUE(std::ranges::equal(second.as_bytes().last<10>(), second_bytes));
		EXPECT_EQ(next, 20);
	}

	TEST(Ulid, UrbgAdapterPacksTenBytesInTwo64BitDraws){
		scripted_urbg<std::uint64_t, 0, std::numeric_limits<std::uint64_t>::max(), 2> engine{
			{0x0102'0304'0506'0708, 0x090A'BEEF'CAFE'1234}
		};
		const auto fill = ulid::from_urbg(engine);
		static_assert(noexcept(ulid_t::try_generate(42, fill)));
		const auto id = ulid_t::generate(42, fill);
		constexpr std::array<ulid_t::byte, 10> expected{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
		EXPECT_TRUE(std::ranges::equal(id.as_bytes().last<10>(), expected));
		EXPECT_EQ(engine.draws, 2u);
	}

	TEST(Ulid, UrbgAdapterUsesTheRangeRatherThanTheResultTypeWidth){
		// Like std::mt19937 on some platforms, this engine stores a
		// 32-bit result in a wider integer type.
		scripted_urbg<std::uint64_t, 0, 0xFFFF'FFFF, 3> engine{
			{0x0102'0304, 0x0506'0708, 0x090A'BEEF}
		};
		const auto id = ulid_t::generate(42, ulid::from_urbg(engine));
		constexpr std::array<ulid_t::byte, 10> expected{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
		EXPECT_TRUE(std::ranges::equal(id.as_bytes().last<10>(), expected));
		EXPECT_EQ(engine.draws, 3u);
	}

	TEST(Ulid, UrbgAdapterSubtractsTheMinimumAndDropsPartialBytes){
		// After subtracting 0x100, each 12-bit draw has a top byte
		// from 1 to 10 and four extra 1 bits below it.
		scripted_urbg<std::uint16_t, 0x100, 0x10FF, 10> engine{
			{0x11F, 0x12F, 0x13F, 0x14F, 0x15F, 0x16F, 0x17F, 0x18F, 0x19F, 0x1AF}
		};
		const auto id = ulid_t::generate(42, ulid::from_urbg(engine));
		constexpr std::array<ulid_t::byte, 10> expected{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
		EXPECT_TRUE(std::ranges::equal(id.as_bytes().last<10>(), expected));
		EXPECT_EQ(engine.draws, 10u);
	}

	TEST(Ulid, RandomnessAdaptersPropagateSourceExceptions){
		struct throwing_urbg{
			static constexpr unsigned min(){ return 0; }
			static constexpr unsigned max(){ return 255; }
			unsigned operator()(){ throw std::runtime_error{"Engine failed"}; }
		} engine;
		auto next_byte = []() -> std::uint8_t{ throw std::runtime_error{"Byte source failed"}; };
		const auto fill_from_byte = ulid::from_byte_source(next_byte);
		const auto fill_from_engine = ulid::from_urbg(engine);
		static_assert(!noexcept(ulid_t::try_generate(42, fill_from_byte)));
		static_assert(!noexcept(ulid_t::try_generate(42, fill_from_engine)));
		EXPECT_THROW(static_cast<void>(ulid_t::try_generate(42, fill_from_byte)), std::runtime_error);
		EXPECT_THROW(static_cast<void>(ulid_t::try_generate(42, fill_from_engine)), std::runtime_error);
	}

	static_assert(!std::is_copy_constructible_v<ulid::monotonic_generator>);
	static_assert(!std::is_copy_assignable_v<ulid::monotonic_generator>);
	static_assert(!std::is_move_constructible_v<ulid::monotonic_generator>);
	static_assert(!std::is_move_assignable_v<ulid::monotonic_generator>);
	static_assert([]{
		ulid::monotonic_generator generator;
		const auto first = generator.try_generate(42, fill_zero);
		const auto second = generator.try_generate(41, fill_zero);
		return first && second && first->timestamp_ms() == 42 &&
			second->timestamp_ms() == 42 && second->as_bytes().back() == 1;
	}());

	TEST(Ulid, RoundtripGenerate){
		// Basic property test: generate -> to_string -> from_string is identity.
		for(int i = 0; i < 1000; ++i){
			auto id = ulid_t::generate();
			auto str = id.to_string();

			auto parsed_opt = ulid_t::from_string(str);
			ASSERT_TRUE(parsed_opt.has_value()) << "Failed to parse: " << str;

			auto parsed = *parsed_opt;
			EXPECT_EQ(parsed, id);
		}
	}

	TEST(Ulid, RoundtripGenerateMonotonic){
		for(int i = 0; i < 1000; ++i){
			auto id = ulid_t::generate_monotonic();
			auto str = id.to_string();

			auto parsed_opt = ulid_t::from_string(str);
			ASSERT_TRUE(parsed_opt.has_value()) << "Failed to parse: " << str;

			auto parsed = *parsed_opt;
			EXPECT_EQ(parsed, id);
		}
	}

	TEST(Ulid, MonotonicSequenceIsStrictlyIncreasing){
		// Per-thread, generate_monotonic() should produce strictly increasing IDs.
		constexpr int N = 512;
		std::array<ulid_t, N> ids{};

		for(int i = 0; i < N; ++i){
			ids[i] = ulid_t::generate_monotonic();
		}

		for(int i = 1; i < N; ++i){
			EXPECT_LT(ids[i - 1], ids[i])
				<< "Non-monotonic at index " << i;
		}
	}

	TEST(Ulid, MonotonicOverflowPreservesStateUntilClockAdvances){
		constexpr std::uint64_t timestamp = 42;
		int fill_calls = 0;
		const auto fill = [&fill_calls](ulid::random_field_view bytes) noexcept{
			++fill_calls;
			std::ranges::fill(bytes, 0xFF);
			bytes.back() = 0xFE;
		};

		ulid::monotonic_generator generator;
		const auto first = generator.generate(timestamp, fill);
		EXPECT_EQ(first.timestamp_ms(), timestamp);
		EXPECT_EQ(first.as_bytes().back(), 0xFE);
		const auto maximum = generator.generate(timestamp, fill);
		EXPECT_EQ(maximum.timestamp_ms(), timestamp);
		EXPECT_TRUE(std::ranges::all_of(maximum.as_bytes().last<10>(), [](auto byte){ return byte == 0xFF; }));

		EXPECT_THROW(static_cast<void>(generator.generate(timestamp, fill)), std::overflow_error);
		EXPECT_FALSE(generator.try_generate(timestamp - 1, fill).has_value());
		EXPECT_FALSE(generator.try_generate(timestamp, fill).has_value());
		EXPECT_EQ(fill_calls, 1);

		const auto resumed = generator.try_generate(timestamp + 1, fill);
		ASSERT_TRUE(resumed.has_value());
		EXPECT_GT(*resumed, maximum);
		EXPECT_EQ(resumed->timestamp_ms(), timestamp + 1);
		EXPECT_EQ(resumed->as_bytes().back(), 0xFE);
		EXPECT_EQ(fill_calls, 2);
	}

	TEST(Ulid, MonotonicIncrementCarriesWhileClockRollsBack){
		ulid::monotonic_generator generator;
		const auto fill = [](ulid::random_field_view bytes) noexcept{
			fill_zero(bytes);
			bytes.back() = 0xFF;
		};
		const auto first = generator.generate(42, fill);
		const auto second = generator.generate(41, fill);
		EXPECT_LT(first, second);
		EXPECT_EQ(second.timestamp_ms(), 42u);
		// The rightmost byte rolled over and carried 1 into its neighbor.
		constexpr std::array<ulid_t::byte, 2> expected{1, 0};
		EXPECT_TRUE(std::ranges::equal(second.as_bytes().last<2>(), expected));
	}

	TEST(Ulid, MonotonicInvalidTimestampAndFillerFailurePreserveState){
		ulid::monotonic_generator generator;
		const auto first = generator.generate(42, fill_zero);
		int failed_fills = 0;
		const auto fail = [&failed_fills](ulid::random_field_view bytes){
			++failed_fills;
			bytes.front() = 0xFF;
			throw std::runtime_error{"Filler failed"};
		};
		static_assert(noexcept(generator.try_generate(42, fill_zero)));
		static_assert(noexcept(generator.try_generate(fill_zero)));
		static_assert(!noexcept(generator.try_generate(43, fail)));
		static_assert(!noexcept(generator.try_generate(fail)));

		constexpr std::uint64_t invalid_timestamp = 0x1'0000'0000'0000;
		EXPECT_FALSE(generator.try_generate(invalid_timestamp, fail).has_value());
		EXPECT_THROW(static_cast<void>(generator.generate(invalid_timestamp, fail)), std::out_of_range);
		EXPECT_EQ(failed_fills, 0);
		EXPECT_THROW(static_cast<void>(generator.try_generate(43, fail)), std::runtime_error);
		EXPECT_THROW(static_cast<void>(generator.generate(43, fail)), std::runtime_error);
		EXPECT_EQ(failed_fills, 2);

		const auto next = generator.generate(42, fill_zero);
		EXPECT_LT(first, next);
		// Only the counter's last byte changed. The failed filler left no trace.
		EXPECT_EQ(next.to_string(), "000000001A0000000000000001");
		EXPECT_EQ(generator.generate(43, fill_zero), ulid_t::generate(43, fill_zero));
	}

	TEST(Ulid, MonotonicGeneratorsKeepSeparateSequences){
		ulid::monotonic_generator a;
		ulid::monotonic_generator b;
		const auto first = a.generate(42, fill_zero);
		const auto second = a.generate(42, fill_zero);
		EXPECT_EQ(b.generate(42, fill_zero), first);
		EXPECT_EQ(b.generate(42, fill_zero), second);
	}

	TEST(Ulid, MonotonicSystemClockOverloadsUseTheSameSequence){
		ulid::monotonic_generator generator;
		const auto first = generator.generate(fill_zero);
		const auto next = generator.try_generate(fill_zero);
		ASSERT_TRUE(next.has_value());
		EXPECT_LT(first, *next);
	}

	TEST(Ulid, GenerateProducesMostlyUniqueIds){
		constexpr int N = 2000;
		std::set<std::string> s;

		for(int i = 0; i < N; ++i){
			s.insert(ulid_t::generate().to_string());
		}

		// Extremely unlikely to collide at this scale
		EXPECT_EQ(s.size(), N);
	}

	TEST(Ulid, FromStringRejectsInvalidLength){
		auto too_short = ulid_t::from_string("123");
		auto too_long = ulid_t::from_string(std::string(30, 'A'));
		EXPECT_FALSE(too_short.has_value());
		EXPECT_FALSE(too_long.has_value());
	}

	TEST(Ulid, FromStringRejectsInvalidCharacters){
		// Contains '!' which is not in Crockford Base32
		auto invalid = ulid_t::from_string("01ARZ3NDEKTSV4RRFFQ69G5FA!");
		EXPECT_FALSE(invalid.has_value());
	}

	TEST(Ulid, FromStringRejectsNonCanonicalHighBits){
		// First digit '8' => value 8 (0b01000), which sets the top bits non-zero
		std::string non_canonical = "8" + std::string(25, '0');

		auto parsed = ulid_t::from_string(non_canonical);
		EXPECT_FALSE(parsed.has_value());
	}

	TEST(Ulid, FromStringAcceptsLowercaseAndAmbiguousCharacters){
		const std::string canonical = "01ARZ3NDEKTSV4RRFFQ69G5FAV";

		auto base_opt = ulid_t::from_string(canonical);
		ASSERT_TRUE(base_opt.has_value());
		auto base = *base_opt;

		// lower case version
		std::string lower = canonical;
		std::ranges::transform(lower, lower.begin(),
			[](unsigned char c){ return static_cast<char>(std::tolower(c)); });

		auto lower_opt = ulid_t::from_string(lower);
		ASSERT_TRUE(lower_opt.has_value());

		// replace some digits with ambiguous forms: 0 -> O, 1 -> l
		std::string ambiguous = canonical;
		ambiguous[0] = 'O';  // 0 -> 'O'
		ambiguous[1] = 'l';  // 1 -> 'l'

		auto ambiguous_opt = ulid_t::from_string(ambiguous);
		ASSERT_TRUE(ambiguous_opt.has_value());

		EXPECT_EQ(*lower_opt, base);
		EXPECT_EQ(*ambiguous_opt, base);
	}

	TEST(Ulid, ToStringProducesCanonicalUppercase){
	// Mixed case and ambiguous letters
		std::string messy = "o1arz3ndeKtSv4rrffq69g5fav"; // note 'o', 'k', lower case

		auto parsed_opt = ulid_t::from_string(messy);
		ASSERT_TRUE(parsed_opt.has_value());

		auto canonical = parsed_opt->to_string();

		// All uppercase and still valid Crockford
		for(char c : canonical){
			EXPECT_FALSE(std::islower(static_cast<unsigned char>(c)));
		}

		// Roundtrip again from canonical should be stable
		auto parsed2_opt = ulid_t::from_string(canonical);
		ASSERT_TRUE(parsed2_opt.has_value());
		EXPECT_EQ(*parsed_opt, *parsed2_opt);
	}

	TEST(Ulid, KnownSpecExampleRoundtrip){
		// Canonical example from the official ULID spec:        
		const std::string spec_example = "01ARZ3NDEKTSV4RRFFQ69G5FAV";

		auto parsed_opt = ulid_t::from_string(spec_example);
		ASSERT_TRUE(parsed_opt.has_value());

		auto parsed = *parsed_opt;
		auto encoded = parsed.to_string();

		EXPECT_EQ(encoded, spec_example);
	}

	TEST(Ulid, MonotonicSpecOrderingMatchesComparison){
		// Monotonic example from the spec: two values in the same millisecond
		// where the random part is incremented.
		const std::string s1 = "01BX5ZZKBKACTAV9WEVGEMMVRZ";
		const std::string s2 = "01BX5ZZKBKACTAV9WEVGEMMVS0";

		auto u1_opt = ulid_t::from_string(s1);
		auto u2_opt = ulid_t::from_string(s2);

		ASSERT_TRUE(u1_opt.has_value());
		ASSERT_TRUE(u2_opt.has_value());

		auto u1 = *u1_opt;
		auto u2 = *u2_opt;

		// Lexicographic order of strings should match operator< ordering
		EXPECT_LT(s1, s2);
		EXPECT_LT(u1, u2);

		// Encoding should roundtrip to the same canonical strings
		EXPECT_EQ(u1.to_string(), s1);
		EXPECT_EQ(u2.to_string(), s2);
	}

	TEST(Ulid, EqualityAndThreeWayComparison){
		// Same string should parse to equal ulid_t
		const std::string s = "01ARZ3NDEKTSV4RRFFQ69G5FAV";

		auto a_opt = ulid_t::from_string(s);
		auto b_opt = ulid_t::from_string(s);
		ASSERT_TRUE(a_opt.has_value());
		ASSERT_TRUE(b_opt.has_value());

		auto a = *a_opt;
		auto b = *b_opt;

		EXPECT_EQ(a, b);
		EXPECT_FALSE(a < b);
		EXPECT_FALSE(b < a);
		EXPECT_EQ(a <=> b, std::strong_ordering::equal);
	}

	TEST(Ulid, SortingByValueMatchesSortingByString){
		constexpr int N = 128;
		std::array<ulid_t, N> ids{};

		for(int i = 0; i < N; ++i){
			ids[i] = ulid_t::generate_monotonic();
		}

		// Shuffle to avoid relying on generation order
		std::mt19937 rng{12345};
		std::shuffle(ids.begin(), ids.end(), rng);

		// Sort by ULID value
		auto ids_sorted = ids;
		std::sort(ids_sorted.begin(), ids_sorted.end());

		// Sort by string
		std::vector<std::string> strings;
		strings.reserve(N);
		for(const auto& id : ids){
			strings.push_back(id.to_string());
		}
		std::sort(strings.begin(), strings.end());

		// Compare
		for(int i = 0; i < N; ++i){
			EXPECT_EQ(ids_sorted[i].to_string(), strings[i]);
		}
	}

	TEST(Ulid, StreamsCanonicalString){
		const auto id = ulid_t::generate();

		const auto expected = id.to_string();
		std::ostringstream oss;
		oss << id;

		EXPECT_EQ(oss.str(), expected);
	}

	TEST(Ulid, StreamsEmptyIsConsistent){
		// Construct a zero-initialized ULID and ensure streaming matches to_string.
		const ulid_t zero{};
		const auto expected = zero.to_string();

		std::ostringstream oss;
		oss << zero;

		EXPECT_EQ(oss.str(), expected);
	}

	TEST(Ulid, ExtractsTimestampFromBytes){
		// 48-bit timestamp with a simple, recognisable byte pattern:
		// ts = 0x00 01 02 03 04 05
		const std::uint64_t ts = 0x000102030405ULL;
		const auto bytes = make_bytes_from_timestamp(ts);

		const auto id = ulid_t::from_bytes(std::span<const ulid_t::byte, 16>{bytes});
		EXPECT_EQ(id.timestamp_ms(), ts);
	}

	TEST(Ulid, ExtractsMax48BitTimestamp){
		// Max 48-bit value: 0xFFFF FFFF FFFF
		const std::uint64_t ts = (1ULL << 48) - 1ULL; // 0xFFFFFFFFFFFF
		const auto bytes = make_bytes_from_timestamp(ts);

		const auto id = ulid_t::from_bytes(std::span<const ulid_t::byte, 16>{bytes});
		EXPECT_EQ(id.timestamp_ms(), ts);
	}

	TEST(Ulid, ToBytesFromBytesRoundTrip){
		// Fill with a recognisable pattern so we catch byte-order mistakes.
		std::array<ulid_t::byte, 16> original{};
		for(std::size_t i = 0; i < original.size(); ++i){
			original[i] = static_cast<ulid_t::byte>(i * 7); // arbitrary pattern
		}
		const auto id = ulid_t::from_bytes(std::span<const ulid_t::byte, 16>{original});
		const auto roundtrip = id.to_bytes();
		EXPECT_EQ(roundtrip, original);
	}

	TEST(Ulid, FromBytesEquality){
		std::array<ulid_t::byte, 16> bytes1{};
		std::array<ulid_t::byte, 16> bytes2{};

		for(std::size_t i = 0; i < bytes1.size(); ++i){
			bytes1[i] = static_cast<ulid_t::byte>(i);
			bytes2[i] = static_cast<ulid_t::byte>(i);
		}
		const auto id1 = ulid_t::from_bytes(std::span<const ulid_t::byte, 16>{bytes1});
		const auto id2 = ulid_t::from_bytes(std::span<const ulid_t::byte, 16>{bytes2});
		EXPECT_EQ(id1, id2);
	}

	TEST(Ulid, ReadableStringHasCorrectShape){
		auto id = ulid_t::generate();
		auto s = id.to_readable_string();
		//YYYYMMDDThhmmssmmmZrrrrrrrrrrrrrrrr
		ASSERT_EQ(s.size(), 35u);
		EXPECT_EQ(s[8], 'T');
		EXPECT_EQ(s[18], 'Z');
	}

	TEST(Ulid, ReadableStringHasValidContent){
		auto id = ulid_t::generate();
		auto s = id.to_readable_string();
		ASSERT_EQ(s.size(), 35u);
		// YYYYMMDDThhmmssmmmZrrrrrrrrrrrrrrrr
		for(int i = 0; i < 8; ++i){
			EXPECT_TRUE(std::isdigit(static_cast<unsigned char>(s[i])))
				<< "Expected digit in date at pos " << i << ", got: " << s[i];
		}

		EXPECT_EQ(s[8], 'T');

		for(int i = 9; i <= 17; ++i){
			EXPECT_TRUE(std::isdigit(static_cast<unsigned char>(s[i])))
				<< "Expected digit in time at pos " << i << ", got: " << s[i];
		}

		EXPECT_EQ(s[18], 'Z');

		for(int i = 19; i < 35; ++i){
			ASSERT_TRUE(is_crockford_char(s[i]))
				<< "Unexpected character in readable ULID random tail: " << s[i];
		}
	}

	TEST(Ulid, ReadableStringKeepsMillisecondsAndRandomSuffix){
		const auto fill = [](ulid::random_field_view bytes) noexcept{
			std::ranges::fill(bytes, 0xFF);
		};
		EXPECT_EQ(ulid_t::generate(0, fill).to_readable_string(), "19700101T000000000Z" "ZZZZZZZZZZZZZZZZ");
		EXPECT_EQ(ulid_t::generate(1, fill).to_readable_string(), "19700101T000000001Z" "ZZZZZZZZZZZZZZZZ");
		EXPECT_EQ(ulid_t::generate(999, fill).to_readable_string(), "19700101T000000999Z" "ZZZZZZZZZZZZZZZZ");
	}

	TEST(Ulid, ReadableStringSortingMatchesValueSorting){
		constexpr int N = 64;
		std::array<ulid_t, N> ids{};

		for(int i = 0; i < N; ++i){
			ids[i] = ulid_t::generate_monotonic();
		}

		// Shuffle to avoid relying on generation order
		std::mt19937 rng{1234};
		std::shuffle(ids.begin(), ids.end(), rng);

		auto ids_sorted = ids;
		std::sort(ids_sorted.begin(), ids_sorted.end());

		std::vector<std::string> readable;
		readable.reserve(N);
		for(const auto& id : ids){
			readable.push_back(id.to_readable_string());
		}
		std::sort(readable.begin(), readable.end());

		for(int i = 0; i < N; ++i){
			EXPECT_EQ(ids_sorted[i].to_readable_string(), readable[i]);
		}
	}

	TEST(Ulid, FromReadableStringRejectsInvalidShape){
		// Too short
		auto t1 = ulid_t::from_readable_string("20250101T000000000Z");
		EXPECT_FALSE(t1.has_value());

		// Missing 'T'
		auto t2 = ulid_t::from_readable_string("20250101X000000000ZABCDEFGHIJKLMNOP");
		EXPECT_FALSE(t2.has_value());

		// Missing 'Z'
		auto t3 = ulid_t::from_readable_string("20250101T000000000XABCDEFGHIJKLMNOP");
		EXPECT_FALSE(t3.has_value());
	}

	TEST(Ulid, ReadableParserRejectsPartiallyNumericField){
		// The seconds field starts with a valid digit, followed by 'x'.
		constexpr std::string_view readable = "20250101T00001x000Z0123456789ABCDEF";
		static_assert(!ulid_t::from_readable_string(readable));
		EXPECT_FALSE(ulid_t::from_readable_string(readable).has_value());
	}

	TEST(Ulid, ReadableRoundtripGenerate){
	// generate -> to_readable_string -> from_readable_string is identity.
		for(int i = 0; i < 500; ++i){
			auto id = ulid_t::generate();
			auto s = id.to_readable_string();

			auto parsed_opt = ulid_t::from_readable_string(s);
			ASSERT_TRUE(parsed_opt.has_value()) << "Failed to parse readable ULID: " << s;

			EXPECT_EQ(*parsed_opt, id);
		}
	}

	TEST(Ulid, ReadableRoundtripKnownSpecExample){
	// Canonical example from the ULID spec
		const std::string spec_example = "01ARZ3NDEKTSV4RRFFQ69G5FAV";

		auto base_opt = ulid_t::from_string(spec_example);
		ASSERT_TRUE(base_opt.has_value());
		auto base = *base_opt;

		auto readable = base.to_readable_string();

		auto parsed_opt = ulid_t::from_readable_string(readable);
		ASSERT_TRUE(parsed_opt.has_value());

		auto parsed = *parsed_opt;
		EXPECT_EQ(parsed.to_string(), spec_example);
		EXPECT_EQ(parsed, base);
	}

	TEST(Ulid, ReadableRoundtripLastFourDigitYear){
		constexpr auto last_readable_ms = 253'402'300'799'999ULL;
		const auto id = ulid_t::from_bytes(make_bytes_from_timestamp(last_readable_ms));
		const auto readable = id.to_readable_string();
		EXPECT_EQ(readable, "99991231T235959999Z0000000000000000");
		EXPECT_EQ(ulid_t::from_readable_string(readable), id);
	}

	TEST(Ulid, ReadableStringRejectsFiveDigitYears){
		constexpr auto first_five_digit_year_ms = 253'402'300'800'000ULL;
		const auto first = ulid_t::from_bytes(make_bytes_from_timestamp(first_five_digit_year_ms));
		const auto maximum = ulid_t::from_uint64s(0xFFFFFFFFFFFF0000ULL, 0);
		EXPECT_THROW(static_cast<void>(first.to_readable_string()), std::out_of_range);
		EXPECT_THROW(static_cast<void>(maximum.to_readable_string()), std::out_of_range);
		EXPECT_FALSE(ulid_t::from_readable_string("100000101T000000000Z0000000000000000").has_value());
		EXPECT_EQ(ulid_t::from_string(maximum.to_string()), maximum);
	}

	TEST(Ulid, ReadableParserAcceptsCrockfordAliasesAtCompileTime){
		constexpr std::string_view readable = "19700101T000000042ZlOoIabcdefghjkmn";
		constexpr auto parsed = ulid_t::from_readable_string(readable);
		static_assert(noexcept(ulid_t::from_readable_string(readable)));
		static_assert(parsed.has_value());
		static_assert(parsed->timestamp_ms() == 42);
		EXPECT_EQ(parsed->to_string(), "000000001A1001ABCDEFGHJKMN");
	}

	TEST(Ulid, FromReadableStringRejectsOutOfRangeFields){
		// Helper to make a readable string with a specific "YYYYMMDDThhmmssmmmZ" and a fixed random tail.
		auto make_readable = [](std::string prefix){
			// prefix must be 19 chars: YYYYMMDDThhmmssmmmZ
			EXPECT_EQ(prefix.size(), 19u);
			return prefix + "0123456789ABCDEF"; // 16 Crockford chars
		};

		// Month 13
		{
			std::string s = make_readable("20251301T000000000Z");
			auto r = ulid_t::from_readable_string(s);
			EXPECT_FALSE(r.has_value());
		}

		// Day 00
		{
			std::string s = make_readable("20250100T000000000Z");
			auto r = ulid_t::from_readable_string(s);
			EXPECT_FALSE(r.has_value());
		}

		// Day 32
		{
			std::string s = make_readable("20250132T000000000Z");
			auto r = ulid_t::from_readable_string(s);
			EXPECT_FALSE(r.has_value());
		}

		// February 29 is valid in a leap year.
		EXPECT_TRUE(ulid_t::from_readable_string(make_readable("20240229T000000000Z")).has_value());
		EXPECT_FALSE(ulid_t::from_readable_string(make_readable("20250229T000000000Z")).has_value());

		// Last millisecond before the Unix epoch.
		EXPECT_FALSE(ulid_t::from_readable_string(make_readable("19691231T235959999Z")).has_value());

		// Hour 24
		{
			std::string s = make_readable("20250101T240000000Z");
			auto r = ulid_t::from_readable_string(s);
			EXPECT_FALSE(r.has_value());
		}

		// Minute 60
		{
			std::string s = make_readable("20250101T006000000Z");
			auto r = ulid_t::from_readable_string(s);
			EXPECT_FALSE(r.has_value());
		}

		// Second 60
		{
			std::string s = make_readable("20250101T000060000Z");
			auto r = ulid_t::from_readable_string(s);
			EXPECT_FALSE(r.has_value());
		}

		// Milliseconds 1000
		{
			std::string s = "20250101T0000001000Z0123456789ABCDEF";
			auto r = ulid_t::from_readable_string(s);
			EXPECT_FALSE(r.has_value());
		}
	}

	TEST(Ulid, FromReadableStringRejectsInvalidRandomTail){
		// Valid prefix: 2025-01-01T00:00:00.000Z
		std::string prefix = "20250101T000000000Z";

		// Tail with '!' which is not a Crockford Base32 char
		std::string invalid_tail = "0123456789ABF!";
		invalid_tail.resize(16, '0'); // ensure length 16; '!' somewhere in there

		std::string s = prefix + invalid_tail;

		auto r = ulid_t::from_readable_string(s);
		EXPECT_FALSE(r.has_value());
	}

	TEST(Ulid, FromReadableStringSortingMatchesStringSorting){
		constexpr int N = 32;
		std::vector<std::string> readable;
		readable.reserve(N);

		for(int i = 0; i < N; ++i){
			auto id = ulid_t::generate_monotonic();
			readable.push_back(id.to_readable_string());
		}

		// Shuffle to break generation order
		std::mt19937 rng{123};
		std::shuffle(readable.begin(), readable.end(), rng);

		// Sort strings lexicographically		
		std::sort(readable.begin(), readable.end());

		// Parse back and ensure ulids are strictly increasing
		std::vector<ulid_t> parsed;
		parsed.reserve(N);
		for(const auto& s : readable){
			auto r = ulid_t::from_readable_string(s);
			ASSERT_TRUE(r.has_value()) << "Failed to parse: " << s;
			parsed.push_back(*r);
		}

		for(int i = 1; i < N; ++i){
			EXPECT_LT(parsed[i - 1], parsed[i])
				<< "Non-increasing at index " << i;
		}
	}

	TEST(Ulid, Uint64RoundtripKnownPattern){
		using ulid::ulid_t;

		const std::uint64_t hi = 0x0123456789ABCDEFull;
		const std::uint64_t lo = 0xFEDCBA9876543210ull;

		auto id = ulid_t::from_uint64s(hi, lo);
		auto [hi2, lo2] = id.to_uint64s();

		EXPECT_EQ(hi, hi2);
		EXPECT_EQ(lo, lo2);

		// Also verify the byte layout is big-endian.
		auto bytes = id.to_bytes();
		const std::array<std::uint8_t, 16> expected{
			0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF,
			0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10
		};
		EXPECT_TRUE(std::equal(bytes.begin(), bytes.end(), expected.begin()));
	}

	TEST(Ulid, Uint64RoundtripGenerated){
		using ulid::ulid_t;

		auto id = ulid_t::generate();
		auto [hi, lo] = id.to_uint64s();
		auto id2 = ulid_t::from_uint64s(hi, lo);

		EXPECT_EQ(id, id2);
		EXPECT_EQ(id.to_string(), id2.to_string());
	}

	TEST(Ulid, Uint64InteroperatesWithBytes){
		using ulid::ulid_t;

		// Start from raw bytes (simple increasing pattern)
		std::array<ulid_t::byte, 16> raw{
			0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
			0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF
		};
		auto id = ulid_t::from_bytes(raw);

		auto [hi, lo] = id.to_uint64s();
		auto id2 = ulid_t::from_uint64s(hi, lo);
		auto bytes2 = id2.to_bytes();

		EXPECT_EQ(id, id2);
		EXPECT_TRUE(std::equal(raw.begin(), raw.end(), bytes2.begin()));
	}
} // namespace

