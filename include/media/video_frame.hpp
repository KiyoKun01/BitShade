#pragma once

#include <cstdint>
#include <vector>

namespace sixelcinema::media {

struct VideoFrame {
    uint32_t width{0};
    uint32_t height{0};
    int64_t pts_ms{0};
    std::vector<uint8_t> rgb_data;
};

struct MediaMetadata {
    uint32_t width{1280};
    uint32_t height{720};
    double fps{30.0};
    double duration_seconds{0.0};
    bool has_audio{false};
};

} // namespace sixelcinema::media
