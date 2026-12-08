if(NOT TARGET cpp_prngs::cpp_prngs)
    include(FetchContent)
    set(CPP_PRNGS_BUILD_TESTS OFF)
    FetchContent_Declare(cpp_prngs
        URL https://codeload.github.com/ulfben/cpp_prngs/tar.gz/f9b02c24309c804f04f6e76b6fe1f12885e57e87
        URL_HASH SHA256=36f752f7d0ceba858a1ecd11d0d6069ca16da388c97f166d27ef866f0c3132d1
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(cpp_prngs)
endif()

add_executable(cpp_ulid_cpp_prngs_demo romuduojr_ulids.cpp)
target_link_libraries(cpp_ulid_cpp_prngs_demo PRIVATE cpp_ulid::cpp_ulid cpp_prngs::cpp_prngs)
add_test(NAME cpp_ulid_cpp_prngs_demo COMMAND cpp_ulid_cpp_prngs_demo)
