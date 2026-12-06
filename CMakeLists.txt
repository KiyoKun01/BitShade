cmake_minimum_required(VERSION 3.20)
cmake_policy(SET CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(BitShade VERSION 2.1.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Optimization and warning flags
if (MSVC)
    add_compile_options(
        /W4
        /O2
        /arch:AVX2
        /permissive-
        /Zc:__cplusplus
        /EHsc
    )
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX)
else()
    add_compile_options(
        -Wall
        -Wextra
        -O3
        -mavx2
    )
endif()

add_compile_definitions(BITSHADE_VERSION="${PROJECT_VERSION}")

include_directories(include)

# Core library
add_library(bitshade_core
    src/terminal/io_utils.cpp
    src/terminal/terminal_scope.cpp
    src/terminal/terminal_info.cpp
    src/sixel/palette.cpp
    src/sixel/bayer_dither.cpp
    src/sixel/bitpacker_avx2.cpp
    src/sixel/bitpacker_scalar.cpp
    src/sixel/sixel_encoder.cpp
    src/media/ffmpeg_pipe_decoder.cpp
    src/audio/audio_engine.cpp
    src/ui/osd_renderer.cpp
    src/ipc/ipc_server.cpp
)

if (UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(bitshade_core PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

# Benchmark executable
add_executable(benchmark_sixel
    tests/benchmark_sixel.cpp
)
target_link_libraries(benchmark_sixel PRIVATE bitshade_core)

# Main player executable
add_executable(bitshade
    src/main.cpp
)
target_link_libraries(bitshade PRIVATE bitshade_core)

# Frame render test executable
add_executable(test_render_frame
    tests/test_render_frame.cpp
)
target_link_libraries(test_render_frame PRIVATE bitshade_core)

# Play sequence test executable
add_executable(test_play_sequence
    tests/test_play_sequence.cpp
)
target_link_libraries(test_play_sequence PRIVATE bitshade_core)

# IPC backend communication test executable
add_executable(test_ipc
    tests/test_ipc.cpp
)
target_link_libraries(test_ipc PRIVATE bitshade_core)

# Protocol, I/O, and Sixel encoder invariant test executable
add_executable(test_protocol_invariants
    tests/test_protocol_invariants.cpp
)
target_link_libraries(test_protocol_invariants PRIVATE bitshade_core)

# Install rules (used by CMake install, DEB/CPack, Arch PKGBUILD, and pip)
include(GNUInstallDirs)
install(TARGETS bitshade
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(FILES LICENSE README.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/bitshade
)

# CPack configuration for Debian/Ubuntu .deb packages
set(CPACK_PACKAGE_NAME "bitshade")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "BITSHADE - Terminal Video Player (Every frame. Every shade. In your terminal.)")
set(CPACK_PACKAGE_DESCRIPTION "High-performance terminal audio/video player in C++20 for Sixel-capable terminals, featuring Sliced Multi-Palette Sixel output, AVX2 SIMD acceleration, FFmpeg decoding, and miniaudio playback.")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/KiyoKun01/BitShade")
set(CPACK_PACKAGE_CONTACT "KiyoKun01 <https://github.com/KiyoKun01/BitShade>")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_RESOURCE_FILE_README "${CMAKE_CURRENT_SOURCE_DIR}/README.md")
set(CPACK_GENERATOR "DEB")
set(CPACK_DEBIAN_PACKAGE_NAME "bitshade")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION "video")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "ffmpeg")
include(CPack)


