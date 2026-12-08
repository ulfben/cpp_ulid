#include <ulid.hpp>

int main(){
    const auto id = ulid::ulid_t::generate(42, [](ulid::random_field_view bytes) noexcept{
        for(auto& byte : bytes){
            byte = 0;
        }
    });
    return ulid::ulid_t::from_string(id.to_string()) == id ? 0 : 1;
}
