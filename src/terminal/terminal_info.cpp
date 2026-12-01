#include "terminal/terminal_info.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#include <algorithm>

namespace sixelcinema::terminal {

TerminalDimensions TerminalInfo::getDimensions() {
    TerminalDimensions dims;

#ifdef _WIN32
    HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h_out != INVALID_HANDLE_VALUE) {
        CONSOLE_SCREEN_BUFFER_INFO csbi;
        if (GetConsoleScreenBufferInfo(h_out, &csbi)) {
            dims.cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
            dims.rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
        }

        CONSOLE_FONT_INFOEX cfi;
        cfi.cbSize = sizeof(CONSOLE_FONT_INFOEX);
        if (GetCurrentConsoleFontEx(h_out, FALSE, &cfi)) {
            if (cfi.dwFontSize.X > 0) dims.cell_width = cfi.dwFontSize.X;
            if (cfi.dwFontSize.Y > 0) dims.cell_height = cfi.dwFontSize.Y;
        }
    }
#else
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0) {
        if (ws.ws_col > 0) dims.cols = ws.ws_col;
        if (ws.ws_row > 0) dims.rows = ws.ws_row;
        if (ws.ws_xpixel > 0 && ws.ws_ypixel > 0) {
            dims.pixel_width = ws.ws_xpixel;
            dims.pixel_height = ws.ws_ypixel;
            dims.cell_width = dims.pixel_width / dims.cols;
            dims.cell_height = dims.pixel_height / dims.rows;
            return dims;
        }
    }
#endif

    // Compute pixel resolution from cell size.
    // On Windows Terminal, Sixel virtual cell size is 10x20; clamp pixel_height to rows * 20
    // so multi-strip Sixel never overflows the bottom row and triggers scroll.
    dims.pixel_width = std::max(640u, dims.cols * dims.cell_width);
    dims.pixel_height = std::max(360u, dims.rows * std::min(dims.cell_height, 20u));

    return dims;
}

} // namespace sixelcinema::terminal
