if(NOT TARGET GTest::gtest_main)
    include(FetchContent)
    set(BUILD_GMOCK OFF)
    set(INSTALL_GTEST OFF)
    set(gtest_force_shared_crt ON)
    FetchContent_Declare(googletest
        URL https://codeload.github.com/google/googletest/tar.gz/refs/tags/v1.17.0
        URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(googletest)
endif()

add_executable(cpp_ulid_tests test.cpp)
target_link_libraries(cpp_ulid_tests PRIVATE cpp_ulid::cpp_ulid GTest::gtest_main)

option(CPP_ULID_ENABLE_SANITIZERS "Enable ASan and UBSan for the tests" OFF)
if(CPP_ULID_ENABLE_SANITIZERS)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
        message(FATAL_ERROR "CPP_ULID_ENABLE_SANITIZERS requires GCC or Clang on Linux")
    endif()
    target_compile_options(cpp_ulid_tests PRIVATE
        -fsanitize=address,undefined
        -fno-sanitize-recover=all
        -fno-omit-frame-pointer
    )
    target_link_options(cpp_ulid_tests PRIVATE -fsanitize=address,undefined)
endif()

include(GoogleTest)
gtest_discover_tests(cpp_ulid_tests)
