#include "terminal/io_utils.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <poll.h>
#include <unistd.h>
#endif

namespace bitshade::terminal {

bool writeAllFd(int fd, const char* data, size_t len, const std::atomic<bool>* running_flag) noexcept {
    if (!data || len == 0) return true;
#ifdef _WIN32
    (void)fd;
    (void)running_flag;
    return false;
#else
    size_t total = 0;
    while (total < len) {
        if (running_flag && !running_flag->load(std::memory_order_relaxed)) {
            return false;
        }
        ssize_t n = write(fd, data + total, len - total);
        if (n > 0) {
            total += static_cast<size_t>(n);
            continue;
        }
        if (n == 0) {
            return false;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            struct pollfd pfd{fd, POLLOUT, 0};
            int pr = poll(&pfd, 1, 50);
            if (pr < 0 && errno != EINTR) {
                return false;
            }
            if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
                return false;
            }
            continue;
        }
        return false;
    }
    return true;
#endif
}

#ifdef _WIN32
bool writeAllHandle(void* handle, const char* data, size_t len, const std::atomic<bool>* running_flag) noexcept {
    if (!data || len == 0) return true;
    if (!handle || handle == INVALID_HANDLE_VALUE) return false;

    size_t total = 0;
    while (total < len) {
        if (running_flag && !running_flag->load(std::memory_order_relaxed)) {
            return false;
        }
        size_t remaining = len - total;
        DWORD chunk = (remaining > 0x7FFFFFFFUL) ? 0x7FFFFFFFUL : static_cast<DWORD>(remaining);
        DWORD written = 0;
        if (!WriteFile(static_cast<HANDLE>(handle), data + total, chunk, &written, nullptr)) {
            return false;
        }
        if (written == 0) {
            return false;
        }
        total += static_cast<size_t>(written);
    }
    return true;
}
#endif

bool writeStdoutAll(const char* data, size_t len, const std::atomic<bool>* running_flag) noexcept {
#ifdef _WIN32
    return writeAllHandle(GetStdHandle(STD_OUTPUT_HANDLE), data, len, running_flag);
#else
    return writeAllFd(STDOUT_FILENO, data, len, running_flag);
#endif
}

char mapAnsiEscapeSequence(std::string_view seq) noexcept {
    if (seq.empty() || seq[0] != '\033') {
        return 0;
    }
    if (seq.size() == 1) {
        return 27; // Standalone ESC key
    }
    if (seq.size() >= 3 && (seq[1] == '[' || seq[1] == 'O')) {
        char final_ch = seq.back();
        if (final_ch == 'A') return 'k'; // Up
        if (final_ch == 'B') return 'j'; // Down
        if (final_ch == 'C') return 'l'; // Right
        if (final_ch == 'D') return 'h'; // Left
    }
    return 0;
}

} // namespace bitshade::terminal
