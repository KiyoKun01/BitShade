#include "terminal/terminal_info.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace bitshade::terminal {

namespace {

void parseXTWinOpsResponse(
    const std::string& resp,
    uint32_t& out_px_w,
    uint32_t& out_px_h,
    uint32_t& out_cell_w,
    uint32_t& out_cell_h
) {
    size_t pos = 0;
    while ((pos = resp.find("\033[", pos)) != std::string::npos) {
        size_t end = resp.find('t', pos + 2);
        if (end == std::string::npos) break;

        uint32_t code = 0, v1 = 0, v2 = 0;
        if (std::sscanf(resp.c_str() + pos + 2, "%u;%u;%ut", &code, &v1, &v2) == 3) {
            if (code == 4 && v1 > 0 && v2 > 0) {
                out_px_h = v1;
                out_px_w = v2;
            } else if (code == 6 && v1 > 0 && v2 > 0) {
                out_cell_h = v1;
                out_cell_w = v2;
            }
        }
        pos = end + 1;
    }
}

bool queryVTWindowMetrics(
    uint32_t& out_px_w,
    uint32_t& out_px_h,
    uint32_t& out_cell_w,
    uint32_t& out_cell_h
) {
    out_px_w = 0;
    out_px_h = 0;
    out_cell_w = 0;
    out_cell_h = 0;

    std::string resp;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);

#ifdef _WIN32
    HANDLE h_in = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h_in == INVALID_HANDLE_VALUE || h_out == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD orig_in = 0;
    DWORD orig_out = 0;
    if (!GetConsoleMode(h_in, &orig_in) || !GetConsoleMode(h_out, &orig_out)) {
        return false;
    }

    SetConsoleMode(h_out, orig_out | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    SetConsoleMode(h_in, ENABLE_VIRTUAL_TERMINAL_INPUT);

    const char query[] = "\033[14t\033[16t";
    DWORD written = 0;
    WriteFile(h_out, query, static_cast<DWORD>(sizeof(query) - 1), &written, nullptr);

    while (std::chrono::steady_clock::now() < deadline) {
        auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now()
        ).count();
        if (remaining <= 0) break;

        if (WaitForSingleObject(h_in, static_cast<DWORD>(remaining)) != WAIT_OBJECT_0) {
            break;
        }

        INPUT_RECORD rec[32];
        DWORD count = 0;
        if (!ReadConsoleInputA(h_in, rec, 32, &count)) break;
        for (DWORD i = 0; i < count; ++i) {
            if (rec[i].EventType == KEY_EVENT && rec[i].Event.KeyEvent.bKeyDown) {
                char ch = rec[i].Event.KeyEvent.uChar.AsciiChar;
                if (ch != '\0') resp.push_back(ch);
            }
        }
        parseXTWinOpsResponse(resp, out_px_w, out_px_h, out_cell_w, out_cell_h);
        if (out_px_w > 0 && out_cell_w > 0) break;
    }

    SetConsoleMode(h_in, orig_in);
    SetConsoleMode(h_out, orig_out);
#else
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        return false;
    }

    struct termios orig_t{};
    if (tcgetattr(STDIN_FILENO, &orig_t) != 0) {
        return false;
    }

    struct termios raw = orig_t;
    raw.c_lflag &= ~(ICANON | ECHO);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);

    const char query[] = "\033[14t\033[16t";
    ssize_t wr = write(STDOUT_FILENO, query, sizeof(query) - 1);
    (void)wr;

    while (std::chrono::steady_clock::now() < deadline) {
        auto remaining_us = std::chrono::duration_cast<std::chrono::microseconds>(
            deadline - std::chrono::steady_clock::now()
        ).count();
        if (remaining_us <= 0) break;

        struct timeval tv{};
        tv.tv_sec = static_cast<long>(remaining_us / 1000000);
        tv.tv_usec = static_cast<long>(remaining_us % 1000000);

        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(STDIN_FILENO, &fds);
        if (select(STDIN_FILENO + 1, &fds, nullptr, nullptr, &tv) <= 0) break;

        char buf[64];
        ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
        if (n <= 0) break;
        resp.append(buf, static_cast<size_t>(n));
        parseXTWinOpsResponse(resp, out_px_w, out_px_h, out_cell_w, out_cell_h);
        if (out_px_w > 0 && out_cell_w > 0) break;
    }

    tcsetattr(STDIN_FILENO, TCSANOW, &orig_t);
#endif

    return (out_px_w > 0 || out_cell_w > 0);
}

} // namespace

TerminalDimensions TerminalInfo::getDimensions() {
    TerminalDimensions dims;

    uint32_t vt_px_w = 0, vt_px_h = 0, vt_cell_w = 0, vt_cell_h = 0;
    queryVTWindowMetrics(vt_px_w, vt_px_h, vt_cell_w, vt_cell_h);

#ifdef _WIN32
    HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h_out != INVALID_HANDLE_VALUE) {
        CONSOLE_SCREEN_BUFFER_INFO csbi;
        if (GetConsoleScreenBufferInfo(h_out, &csbi)) {
            dims.cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
            dims.rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
        }

        // ConPTY (used by Windows Terminal) reports misleading 0x16 / 8x16 raster font
        // sizes via GetCurrentConsoleFontEx, whereas WT renders Sixel on a 10x20 virtual grid
        // (or the exact CSI 16t cell metrics queried above).
        const bool in_wt = (std::getenv("WT_SESSION") != nullptr);
        if (!in_wt) {
            CONSOLE_FONT_INFOEX cfi;
            cfi.cbSize = sizeof(CONSOLE_FONT_INFOEX);
            if (GetCurrentConsoleFontEx(h_out, FALSE, &cfi) &&
                cfi.dwFontSize.X > 0 && cfi.dwFontSize.Y > 0) {
                dims.cell_width = cfi.dwFontSize.X;
                dims.cell_height = cfi.dwFontSize.Y;
            }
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
            dims.cell_width = std::max(4u, dims.pixel_width / std::max(1u, dims.cols));
            dims.cell_height = std::max(8u, dims.pixel_height / std::max(1u, dims.rows));
            return dims;
        }
    }
#endif

    if (vt_cell_w >= 4 && vt_cell_h >= 8) {
        dims.cell_width = vt_cell_w;
        dims.cell_height = vt_cell_h;
    } else if (vt_px_w >= 64 && vt_px_h >= 60 && dims.cols > 0 && dims.rows > 0) {
        dims.cell_width = std::max(4u, vt_px_w / dims.cols);
        dims.cell_height = std::max(8u, vt_px_h / dims.rows);
    }

    uint32_t grid_w = dims.cols * dims.cell_width;
    uint32_t grid_h = dims.rows * dims.cell_height;

    if (vt_px_w >= 64 && vt_px_h >= 60) {
        dims.pixel_width = std::max(640u, std::min(vt_px_w, grid_w));
        dims.pixel_height = std::max(360u, std::min(vt_px_h, grid_h));
    } else {
        dims.pixel_width = std::max(640u, grid_w);
        dims.pixel_height = std::max(360u, grid_h);
    }

    return dims;
}

} // namespace bitshade::terminal
