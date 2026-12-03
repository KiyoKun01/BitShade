#pragma once

#include <cstdint>
#include <string>

namespace bitshade::ui {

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
    static constexpr uint32_t kBarHeight = 30; // Must be a multiple of 6 for Sixel alignment

    /**
     * @brief Render the OSD control bar into the bottom kBarHeight strip below the video.
     * @param rgb_data Pointer to contiguous RGB24 frame + bottom bar canvas.
     * @param width Total canvas width.
     * @param height Total canvas height (video_height + kBarHeight).
     * @param state Current playback status.
     */
    static void render(
        uint8_t* rgb_data,
        uint32_t width,
        uint32_t height,
        const OsdState& state
    );
};

} // namespace bitshade::ui
