#include <cstdint>
#include <iostream>
#include <rnd/engines/romuduojr.hpp>
#include <rnd/random.hpp>
#include <ulid.hpp>

int main(){
    // A fixed seed and timestamp make this demo repeatable.
    rnd::Random<rnd::RomuDuoJr> rng{42};
    constexpr std::uint64_t timestamp_ms = 42;
    const auto fill = [&rng](ulid::random_field_view bytes) noexcept{
        // RomuDuoJr gives us eight bytes on the first draw and the last two on the second.
        rng.fill_bits(bytes.data(), bytes.size());
    };
    const auto id = ulid::ulid_t::generate(timestamp_ms, fill);

    ulid::monotonic_generator sequence;
    const auto first = sequence.generate(timestamp_ms, fill);
    const auto second = sequence.generate(timestamp_ms, fill);

    std::cout << id << '\n' << first << '\n' << second << '\n';
    return first < second ? 0 : 1;
}
