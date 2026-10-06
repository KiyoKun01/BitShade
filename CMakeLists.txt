cmake_minimum_required(VERSION 3.20)
project(SixelCinema LANGUAGES CXX)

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
        -mfma
    )
endif()

include_directories(include)

# Core library
add_library(sixelcinema_core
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
)

# Benchmark executable
add_executable(benchmark_sixel
    tests/benchmark_sixel.cpp
)
target_link_libraries(benchmark_sixel PRIVATE sixelcinema_core)

# Main player executable
add_executable(sixelcinema
    src/main.cpp
)
target_link_libraries(sixelcinema PRIVATE sixelcinema_core)

# Frame render test executable
add_executable(test_render_frame
    tests/test_render_frame.cpp
)
target_link_libraries(test_render_frame PRIVATE sixelcinema_core)

# Play sequence test executable
add_executable(test_play_sequence
    tests/test_play_sequence.cpp
)
target_link_libraries(test_play_sequence PRIVATE sixelcinema_core)


