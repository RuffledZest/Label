# WORLD vocoder (M. Morise, modified BSD), the analysis/synthesis core of Label's UTAU resampler.
# Built here, in its own directory, so it can be optimised even in Debug builds: singing
# synthesis is heavy maths, and an unoptimised build renders many times slower than real time.
set(world_src "${CMAKE_SOURCE_DIR}/external/World/src")

if(MSVC)
    # /RTC1 (Debug runtime checks) can't be combined with optimisation.
    string(REPLACE "/RTC1" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
endif()

add_library(label_world STATIC
    ${world_src}/cheaptrick.cpp
    ${world_src}/codec.cpp
    ${world_src}/common.cpp
    ${world_src}/d4c.cpp
    ${world_src}/dio.cpp
    ${world_src}/fft.cpp
    ${world_src}/harvest.cpp
    ${world_src}/matlabfunctions.cpp
    ${world_src}/stonemask.cpp
    ${world_src}/synthesis.cpp)

target_include_directories(label_world PUBLIC "${world_src}")
set_target_properties(label_world PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    target_compile_options(label_world PRIVATE $<$<CONFIG:Debug>:/O2 /Ob2> /W0)
else()
    target_compile_options(label_world PRIVATE $<$<CONFIG:Debug>:-O2> -w)
endif()
