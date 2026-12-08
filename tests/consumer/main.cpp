#include <ulid.hpp>

int main(){
    const auto id = ulid::ulid_t::generate();
    return ulid::ulid_t::from_string(id.to_string()) == id ? 0 : 1;
}
