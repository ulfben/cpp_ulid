cmake_minimum_required(VERSION 3.24)
project(cpp_ulid_consumer LANGUAGES CXX)

# Prove that either consumption path works without fetching dependencies.
set(FETCHCONTENT_FULLY_DISCONNECTED ON)
if(DEFINED CPP_ULID_SOURCE_DIR)
    add_subdirectory("${CPP_ULID_SOURCE_DIR}" cpp_ulid)
else()
    find_package(cpp_ulid ${CPP_ULID_PACKAGE_VERSION} CONFIG REQUIRED)
endif()

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE cpp_ulid::cpp_ulid)
enable_testing()
add_test(NAME cpp_ulid_consumer COMMAND consumer)
