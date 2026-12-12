# The password store alone, without the rest of Studio: builds in seconds and needs no submodule.
#   cmake -S tests/secretstore -B build-secret && cmake --build build-secret
# It uses the system's REAL store when ALMANAC_TEST_SECRETS=1 (the CI does), with made-up keys
# that it removes again. On Linux give it a keyring of its own: see .github/workflows/build.yml.
cmake_minimum_required(VERSION 3.21)
project(almanac_secretstore LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Core Test)
add_executable(test_secretstore test_secretstore.cpp ../../src/secretstore.cpp)
target_include_directories(test_secretstore PRIVATE ../../src)
target_link_libraries(test_secretstore PRIVATE Qt6::Core Qt6::Test)
if(WIN32)
    target_link_libraries(test_secretstore PRIVATE advapi32)
elseif(APPLE)
    target_link_libraries(test_secretstore PRIVATE "-framework Security" "-framework CoreFoundation")
endif()
enable_testing()
add_test(NAME secretstore COMMAND test_secretstore)
