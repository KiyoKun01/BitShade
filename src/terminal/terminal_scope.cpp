#include "terminal/terminal_scope.hpp"

#include <iostream>
#include <cstdio>
#include <atomic>
#include <csignal>

#ifdef _WIN32
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#include <sys/ioctl.h>
#endif

namespace bitshade::terminal {

static std::function<void()> g_interrupt_callback;
static std::atomic<bool> g_is_restored{false};

#ifdef _WIN32
static DWORD g_orig_in = 0;
static DWORD g_orig_out = 0;
static HANDLE g_h_in = INVALID_HANDLE_VALUE;
static HANDLE g_h_out = INVALID_HANDLE_VALUE;

static BOOL WINAPI consoleCtrlHandler(DWORD signal) {
    if (signal == CTRL_C_EVENT || signal == CTRL_BREAK_EVENT || signal == CTRL_CLOSE_EVENT) {
        if (!g_is_restored.exchange(true)) {
            const char reset_seq[] = "\033[?7h\033[?25h\033[?1049l\033[0m";
            DWORD written = 0;
            WriteFile(g_h_out, reset_seq, static_cast<DWORD>(sizeof(reset_seq) - 1), &written, nullptr);
            if (g_orig_in != 0) SetConsoleMode(g_h_in, g_orig_in);
            if (g_orig_out != 0) SetConsoleMode(g_h_out, g_orig_out);
        }
        if (g_interrupt_callback) {
            g_interrupt_callback();
        }
        return TRUE;
    }
    return FALSE;
}
#else
static struct termios g_orig_termios_data;
static bool g_termios_saved = false;

static void posixSignalHandler(int sig) {
    (void)sig;
    if (!g_is_restored.exchange(true)) {
        const char reset_seq[] = "\033[?7h\033[?25h\033[?1049l\033[0m";
        ssize_t written = write(STDOUT_FILENO, reset_seq, sizeof(reset_seq) - 1);
        (void)written;
        if (g_termios_saved) {
            tcsetattr(STDIN_FILENO, TCSANOW, &g_orig_termios_data);
        }
    }
    if (g_interrupt_callback) {
        g_interrupt_callback();
    }
    _exit(0);
}
#endif

void TerminalScope::setInterruptCallback(std::function<void()> cb) {
    g_interrupt_callback = std::move(cb);
}

TerminalScope::TerminalScope() {
    setupConsole();
}

TerminalScope::~TerminalScope() {
    restore();
}

void TerminalScope::setupConsole() {
    g_is_restored.store(false);

#ifdef _WIN32
    g_h_in = GetStdHandle(STD_INPUT_HANDLE);
    g_h_out = GetStdHandle(STD_OUTPUT_HANDLE);

    if (g_h_in != INVALID_HANDLE_VALUE && g_h_out != INVALID_HANDLE_VALUE) {
        GetConsoleMode(g_h_in, &g_orig_in);
        GetConsoleMode(g_h_out, &g_orig_out);
        m_orig_in_mode = g_orig_in;
        m_orig_out_mode = g_orig_out;

        DWORD out_mode = g_orig_out | ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_RETURN;
        SetConsoleMode(g_h_out, out_mode);

        DWORD in_mode = ENABLE_VIRTUAL_TERMINAL_INPUT;
        SetConsoleMode(g_h_in, in_mode);

        SetConsoleCtrlHandler(consoleCtrlHandler, TRUE);
    }
#else
    if (isatty(STDIN_FILENO)) {
        tcgetattr(STDIN_FILENO, &g_orig_termios_data);
        g_termios_saved = true;

        struct termios raw = g_orig_termios_data;
        cfmakeraw(&raw);
        tcsetattr(STDIN_FILENO, TCSANOW, &raw);

        signal(SIGINT, posixSignalHandler);
        signal(SIGTERM, posixSignalHandler);
        signal(SIGQUIT, posixSignalHandler);
    }
#endif

    // Switch to alternate screen, hide cursor, disable line wrap, reset DECSDM (allow cursor positioning), clear screen
    std::cout << "\033[?1049h\033[?25l\033[?7l\033[?80l\033[2J\033[H" << std::flush;
    m_active = true;
}

void TerminalScope::restore() {
    if (!m_active) return;
    if (g_is_restored.exchange(true)) return;

    // Restore wrap, show cursor, exit alternate screen, reset colors
    std::cout << "\033[?7h\033[?25h\033[?1049l\033[0m" << std::flush;

#ifdef _WIN32
    if (g_h_in != INVALID_HANDLE_VALUE && m_orig_in_mode != 0) {
        SetConsoleMode(g_h_in, m_orig_in_mode);
    }
    if (g_h_out != INVALID_HANDLE_VALUE && m_orig_out_mode != 0) {
        SetConsoleMode(g_h_out, m_orig_out_mode);
    }
#else
    if (g_termios_saved) {
        tcsetattr(STDIN_FILENO, TCSANOW, &g_orig_termios_data);
    }
#endif

    m_active = false;
}

} // namespace bitshade::terminal
