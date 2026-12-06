#pragma once

#include <atomic>
#include <cstddef>
#include <string_view>

namespace bitshade::terminal {

/**
 * @brief Write an entire buffer to a POSIX file descriptor, retrying partial writes,
 *        EINTR, and EAGAIN/EWOULDBLOCK until complete or aborted.
 */
bool writeAllFd(int fd, const char* data, size_t len, const std::atomic<bool>* running_flag = nullptr) noexcept;

#ifdef _WIN32
/**
 * @brief Write an entire buffer to a Win32 HANDLE (console or pipe), retrying partial writes.
 */
bool writeAllHandle(void* handle, const char* data, size_t len, const std::atomic<bool>* running_flag = nullptr) noexcept;
#endif

/**
 * @brief Write an entire buffer reliably to standard output (STDOUT_FILENO / STD_OUTPUT_HANDLE).
 */
bool writeStdoutAll(const char* data, size_t len, const std::atomic<bool>* running_flag = nullptr) noexcept;

/**
 * @brief Map a captured ANSI/VT terminal escape sequence (beginning with ESC) to a control key.
 * @return 'h'/'l'/'k'/'j' for arrow keys, 27 for standalone ESC, or 0 for ignored sequences.
 */
char mapAnsiEscapeSequence(std::string_view seq) noexcept;

} // namespace bitshade::terminal
