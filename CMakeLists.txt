cmake_minimum_required(VERSION 3.24)

project(cpp_ulid LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(cpp_ulid INTERFACE)
add_library(cpp_ulid::cpp_ulid ALIAS cpp_ulid)
target_compile_features(cpp_ulid INTERFACE cxx_std_23)
target_sources(cpp_ulid INTERFACE
    FILE_SET HEADERS
    BASE_DIRS include
    FILES include/ulid.hpp
)

set(cpp_ulid_config_dir "${CMAKE_INSTALL_LIBDIR}/cmake/cpp_ulid")
configure_package_config_file(
    cmake/cpp_ulidConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/cpp_ulidConfig.cmake"
    INSTALL_DESTINATION "${cpp_ulid_config_dir}"
)
install(TARGETS cpp_ulid EXPORT cpp_ulidTargets
    FILE_SET HEADERS DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)
install(EXPORT cpp_ulidTargets NAMESPACE cpp_ulid:: DESTINATION "${cpp_ulid_config_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/cpp_ulidConfig.cmake"
    DESTINATION "${cpp_ulid_config_dir}"
)
install(FILES LICENSE.txt DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/cpp_ulid")

option(CPP_ULID_BUILD_TESTS "Build the cpp_ulid test suite" OFF)
option(CPP_ULID_BUILD_EXAMPLES "Build the cpp_ulid examples" OFF)

if(CPP_ULID_BUILD_TESTS OR CPP_ULID_BUILD_EXAMPLES)
    enable_testing()
endif()

if(CPP_ULID_BUILD_TESTS)
    add_subdirectory(tests)
endif()

if(CPP_ULID_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
