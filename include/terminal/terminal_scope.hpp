#pragma once

#include <cstdint>
#include <functional>

namespace bitshade::terminal {

/**
 * @brief RAII Scope Guard for Terminal Configuration.
 *
 * Ensures the terminal is placed into raw mode, enables virtual terminal processing,
 * configures isolated Sixel color registers (?1070h) and inline cursor mode (?8452h),
 * hides the cursor, switches to the alternate screen buffer, and unconditionally
 * restores the original terminal state upon exit, signal, or exception.
 */
class TerminalScope {
public:
    static constexpr const char* kEnterSequences =
        "\033[?1049h\033[?25l\033[?7l\033[?80l\033[?1070h\033[?8452h\033[2J\033[H";

    // Begins with ST (\033\\) and DECRST 2026 to cleanly close any interrupted Sixel/sync frame.
    static constexpr const char* kExitSequences =
        "\033\\\033[?2026l\033[?8452l\033[?1070l\033[?7h\033[?25h\033[?1049l\033[0m";

    TerminalScope();
    ~TerminalScope();

    TerminalScope(const TerminalScope&) = delete;
    TerminalScope& operator=(const TerminalScope&) = delete;
    TerminalScope(TerminalScope&&) = delete;
    TerminalScope& operator=(TerminalScope&&) = delete;

    /**
     * @brief Manually restore the terminal state before process termination.
     */
    void restore();

    /**
     * @brief Checks if virtual terminal processing and raw mode are active.
     */
    [[nodiscard]] bool isActive() const noexcept { return m_active; }

    /**
     * @brief Register a shutdown callback to notify when an OS interrupt is received.
     */
    static void setInterruptCallback(std::function<void()> cb);

private:
    bool m_active{false};
    void setupConsole();

#ifdef _WIN32
    uint32_t m_orig_in_mode{0};
    uint32_t m_orig_out_mode{0};
#else
    void* m_orig_termios{nullptr};
#endif
};

} // namespace bitshade::terminal
