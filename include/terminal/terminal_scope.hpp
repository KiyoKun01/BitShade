#pragma once

#include <cstdint>
#include <functional>

namespace sixelcinema::terminal {

/**
 * @brief RAII Scope Guard for Terminal Configuration.
 *
 * Ensures the terminal is placed into raw mode, enables virtual terminal processing,
 * hides the cursor, switches to the alternate screen buffer, and unconditionally
 * restores the original terminal state upon exit, signal, or exception.
 */
class TerminalScope {
public:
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
    void teardownConsole();

#ifdef _WIN32
    uint32_t m_orig_in_mode{0};
    uint32_t m_orig_out_mode{0};
#else
    void* m_orig_termios{nullptr};
#endif
};

} // namespace sixelcinema::terminal
