cmake_minimum_required(VERSION 3.20)
project(pocketnt CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Messages name source files: not with the folder of whoever builds.
add_compile_options("-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=/pocketnt")

file(GLOB POCKETNT_SOURCES CONFIGURE_DEPENDS src/*.cpp src/*.S src/nt/*.cpp src/win32k/*.cpp src/dcomp/*.cpp src/wow/*.cpp src/wow/*.S)
add_executable(pocketnt ${POCKETNT_SOURCES})

# x18 holds the Windows TEB while Windows code runs; the kernel must never use it.
target_compile_options(pocketnt PRIVATE -ffixed-x18 -fno-sanitize=shadow-call-stack
  -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fno-rtti)
# Static, so the only host code the seccomp filter lets through is this binary and the vDSO.
target_link_options(pocketnt PRIVATE -static -Wl,-z,noexecstack)
# Translates the code of ARM32 programs, and does nothing in the others (src/wow/).
add_subdirectory(third_party/dynarmic)
target_link_libraries(pocketnt PRIVATE dynarmic)

# Makes the root filesystem from an image, in the app and on a computer.
file(GLOB PNTSETUP_SOURCES CONFIGURE_DEPENDS setup/*.cpp)
add_executable(pntsetup ${PNTSETUP_SOURCES})
target_compile_options(pntsetup PRIVATE -O2 -Wall -Wextra)
if(ANDROID)
  target_link_options(pntsetup PRIVATE -static)
endif()

# The process with the phone's Vulkan driver (Vulkan 1.3+).
# If unavailable at runtime or rejected by self-test, pocketnt falls back to WARP.
file(GLOB PNTGPU_SOURCES CONFIGURE_DEPENDS driver/gpu/*.cpp)
add_executable(pntgpu ${PNTGPU_SOURCES})
if(ANDROID)
  target_compile_options(pntgpu PRIVATE --target=aarch64-linux-android33
    -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
  target_link_options(pntgpu PRIVATE --target=aarch64-linux-android33 -static-libstdc++)
else()
  target_compile_options(pntgpu PRIVATE
    -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
endif()
target_link_libraries(pntgpu PRIVATE vulkan)
