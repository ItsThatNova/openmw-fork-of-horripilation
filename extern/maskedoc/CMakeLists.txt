# Build file written for OpenMW by kartoffels123 and later contributors; it is not part of
# Intel's Masked Occlusion Culling release. The other files in this folder are Intel's,
# unmodified, under the Apache License 2.0 (license.txt).
# Added by kartoffels123, 2026-02-11. Modified by ItsThatNova, 2026-12-17. See FORK-NOTES.md.

set(MOC_SOURCES
    MaskedOcclusionCulling.cpp
    MaskedOcclusionCullingAVX2.cpp
    MaskedOcclusionCullingAVX512.cpp
)

add_library(maskedoc STATIC ${MOC_SOURCES})
target_include_directories(maskedoc PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

if(MSVC)
    # Main file must be compiled at SSE2 baseline (no AVX)
    set_source_files_properties(MaskedOcclusionCulling.cpp PROPERTIES COMPILE_FLAGS "/arch:SSE2")
    set_source_files_properties(MaskedOcclusionCullingAVX2.cpp PROPERTIES COMPILE_FLAGS "/arch:AVX2")
    set_source_files_properties(MaskedOcclusionCullingAVX512.cpp PROPERTIES COMPILE_FLAGS "/arch:AVX512")
else()
    # The main file also holds the SSE4.1 version, and the AVX-512 version uses DQ instructions. GCC and Clang compile
    # neither without these flags.
    set_source_files_properties(MaskedOcclusionCulling.cpp PROPERTIES COMPILE_FLAGS "-msse4.1")
    set_source_files_properties(MaskedOcclusionCullingAVX2.cpp PROPERTIES COMPILE_FLAGS "-mavx2 -mfma")
    set_source_files_properties(MaskedOcclusionCullingAVX512.cpp PROPERTIES COMPILE_FLAGS "-mavx512f -mavx512bw -mavx512dq")
endif()
