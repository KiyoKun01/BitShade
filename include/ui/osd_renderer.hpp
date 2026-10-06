#pragma once

#include <cstdint>
#include <string>

namespace sixelcinema::ui {

struct OsdState {
    bool visible{true};
    bool paused{false};
    double current_seconds{0.0};
    double duration_seconds{0.0};
    float volume{1.0f};
    bool muted{false};
    double speed{1.0};
    std::string custom_message;
};

class OsdRenderer {
public:
    /**
     * @brief Render the OSD overlay directly onto an RGB24 frame.
     * @param rgb_data Pointer to contiguous RGB24 image pixels.
     * @param width Image width.
     * @param height Image height.
     * @param state Current playback status.
     */
    static void render(
        uint8_t* rgb_data,
        uint32_t width,
        uint32_t height,
        const OsdState& state
    );
};

} // namespace sixelcinema::ui
