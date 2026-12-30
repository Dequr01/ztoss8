# The engine for ARM32 code: dynarmic (Vita3K's fork) with its A32 front end and ARM64 back end only, and the parts of
# Boost, fmt, mcl, oaknut and robin-map that it includes. What PocketNT changed in it is marked with "PocketNT".
file(GLOB_RECURSE DYNARMIC_SOURCES CONFIGURE_DEPENDS src/*.cpp externals/fmt/src/*.cc externals/mcl/src/*.cpp)
add_library(dynarmic STATIC EXCLUDE_FROM_ALL ${DYNARMIC_SOURCES})
set(HERE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(dynarmic SYSTEM PUBLIC ${HERE}/src ${HERE}/externals/mcl/include ${HERE}/externals/fmt/include
  PRIVATE ${HERE}/externals/oaknut/include ${HERE}/externals/robin-map/include ${HERE}/externals/boost)
target_compile_definitions(dynarmic PRIVATE FMT_USE_USER_DEFINED_LITERALS=1)
target_compile_options(dynarmic PRIVATE -ffixed-x18 -fno-sanitize=shadow-call-stack -fbracket-depth=1024 -O2 -w)
