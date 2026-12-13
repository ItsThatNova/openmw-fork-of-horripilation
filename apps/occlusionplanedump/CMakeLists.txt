# Development-only offline dump of the static occlusion plane cache. Not installed or packaged.
openmw_add_executable(openmw-occlusionplanedump main.cpp)

target_link_libraries(openmw-occlusionplanedump
    Boost::program_options
    components
)

if (WIN32)
    target_sources(openmw-occlusionplanedump PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
endif()

if (MSVC AND PRECOMPILE_HEADERS_WITH_MSVC)
    target_precompile_headers(openmw-occlusionplanedump REUSE_FROM components)
endif()
