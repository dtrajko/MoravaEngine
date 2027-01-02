# The engine's own build of the library (not the repo's, which builds its command-line tool)
#
# SSE4.1 on x64, as the rest of the engine needs (the top CMakeLists.txt: SSE4.2), NEON on ARM. One choice for every PC, so the
# same image gives the same blocks on each. An Android player only reads textures: without the encoder
add_library(astcenc STATIC
    astcenc_averages_and_directions.cpp
    astcenc_block_sizes.cpp
    astcenc_color_quantize.cpp
    astcenc_color_unquantize.cpp
    astcenc_compress_symbolic.cpp
    astcenc_compute_variance.cpp
    astcenc_decompress_symbolic.cpp
    astcenc_diagnostic_trace.cpp
    astcenc_entry.cpp
    astcenc_find_best_partitioning.cpp
    astcenc_ideal_endpoints_and_weights.cpp
    astcenc_image.cpp
    astcenc_integer_sequence.cpp
    astcenc_mathlib.cpp
    astcenc_mathlib_softfloat.cpp
    astcenc_partition_tables.cpp
    astcenc_percentile_tables.cpp
    astcenc_pick_best_endpoint_format.cpp
    astcenc_quantization.cpp
    astcenc_symbolic_physical.cpp
    astcenc_weight_align.cpp
    astcenc_weight_quant_xfer_tables.cpp)
target_include_directories(astcenc SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
    target_compile_definitions(astcenc PRIVATE ASTCENC_NEON=1 ASTCENC_SVE=0 ASTCENC_SSE=0 ASTCENC_AVX=0 ASTCENC_POPCNT=0 ASTCENC_F16C=0)
else()
    target_compile_definitions(astcenc PRIVATE ASTCENC_NEON=0 ASTCENC_SVE=0 ASTCENC_SSE=41 ASTCENC_AVX=0 ASTCENC_POPCNT=1 ASTCENC_F16C=0)
endif()
if(ANDROID)
    target_compile_definitions(astcenc PRIVATE ASTCENC_DECOMPRESS_ONLY)
endif()

# Optimized in every configuration, as bc7enc. Exact floating point: the encoder asks for it
if(MSVC)
    foreach(flag /RTC1 /Od /Ob0)
        string(REPLACE "${flag}" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
    endforeach()
    string(APPEND CMAKE_CXX_FLAGS_DEBUG " /O2 /Ob2")
    target_compile_definitions(astcenc PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(astcenc PRIVATE /w /fp:precise)
else()
    string(REPLACE "-O0" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
    string(APPEND CMAKE_CXX_FLAGS_DEBUG " -O2")
    target_compile_options(astcenc PRIVATE -w -ffp-contract=off -fno-math-errno)
    if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
        target_compile_options(astcenc PRIVATE -msse4.1 -mpopcnt)
    endif()
endif()
