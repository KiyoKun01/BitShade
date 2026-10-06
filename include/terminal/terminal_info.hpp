#pragma once

#include <cstdint>

namespace sixelcinema::terminal {

struct TerminalDimensions {
    uint32_t cols{80};
    uint32_t rows{24};
    uint32_t pixel_width{1280};
    uint32_t pixel_height{720};
    uint32_t cell_width{10};
    uint32_t cell_height{20};
};

class TerminalInfo {
public:
    /**
     * @brief Query the active terminal dimensions in both character cells and pixels.
     * @return TerminalDimensions populated with detected or calculated values.
     */
    static TerminalDimensions getDimensions();
};

} // namespace sixelcinema::terminal
