# The translator on this Mac, against the same sweep.bin as tests/arm32/sweep.c: no device, and many more pieces.
#   cmake -S tests/sweep_mac -B DIR -G Ninja -DCMAKE_BUILD_TYPE=Release && ninja -C DIR && DIR/sweep_mac sweep.bin sweep.out
cmake_minimum_required(VERSION 3.20)
project(sweep_mac CXX)
set(CMAKE_CXX_STANDARD 20)
add_subdirectory(../../third_party/dynarmic dynarmic)
target_compile_definitions(dynarmic PRIVATE BOOST_NO_PLATFORM_CONFIG)  # the copy of Boost has only what Android needs
add_executable(sweep_mac sweep_mac.cpp)
target_link_libraries(sweep_mac PRIVATE dynarmic)
