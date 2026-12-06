#include "terminal/io_utils.hpp"
#include "terminal/terminal_scope.hpp"
#include "sixel/palette.hpp"
#include "sixel/sixel_encoder.hpp"
#include "sixel/bitpacker_avx2.hpp"
#include "sixel/bitpacker_scalar.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

using namespace bitshade;

namespace {

size_t countOccurrences(const std::string& hay, const std::string& needle) {
    size_t count = 0;
    size_t pos = 0;
    while ((pos = hay.find(needle, pos)) != std::string::npos) {
        count++;
        pos += needle.size();
    }
    return count;
}

bool validateSixelStream(
    const std::string& s,
    size_t expected_dcs_count,
    size_t& out_palette_defs,
    bool expect_sync_wrap
) {
    out_palette_defs = 0;
    const size_t dcs_count = countOccurrences(s, "\033P0;1;8q");
    const size_t st_count = countOccurrences(s, "\033\\");
    if (dcs_count != st_count) {
        std::cerr << "[!] DCS/ST mismatch: dcs=" << dcs_count << ", st=" << st_count << "\n";
        return false;
    }
    if (expected_dcs_count > 0 && dcs_count != expected_dcs_count) {
        std::cerr << "[!] Unexpected strip count: got " << dcs_count << ", expected " << expected_dcs_count << "\n";
        return false;
    }

    const size_t sync_begin = countOccurrences(s, "\033[?2026h");
    const size_t sync_end = countOccurrences(s, "\033[?2026l");
    if (sync_begin != sync_end) {
        std::cerr << "[!] Unbalanced DEC 2026 synchronized update markers\n";
        return false;
    }
    if (expect_sync_wrap && !s.empty() && sync_begin != 1) {
        std::cerr << "[!] Expected synchronized update wrapper once per frame, got " << sync_begin << "\n";
        return false;
    }

    // Parse every DCS block and validate raster attributes and RGB 0..100 palette entries
    size_t pos = 0;
    while ((pos = s.find("\033P0;1;8q", pos)) != std::string::npos) {
        size_t st = s.find("\033\\", pos);
        if (st == std::string::npos) return false;

        size_t raster = s.find("\"1;1;", pos);
        if (raster == std::string::npos || raster > st) {
            std::cerr << "[!] Missing raster attributes in DCS block\n";
            return false;
        }
        const char* rp = s.c_str() + raster + 5;
        char* endp = nullptr;
        unsigned long rw = std::strtoul(rp, &endp, 10);
        if (!endp || *endp != ';' || rw == 0) return false;
        unsigned long rh = std::strtoul(endp + 1, &endp, 10);
        if (rh == 0) return false;

        for (size_t p = raster; p < st; ++p) {
            if (s[p] != '#') continue;
            size_t scan = p + 1;
            unsigned long cid = 0;
            if (scan >= st || !std::isdigit(static_cast<unsigned char>(s[scan]))) continue;
            while (scan < st && std::isdigit(static_cast<unsigned char>(s[scan]))) {
                cid = cid * 10 + static_cast<unsigned long>(s[scan] - '0');
                scan++;
            }
            if (cid >= sixel::Palette::kNumColors) {
                std::cerr << "[!] Color index out of range: " << cid << "\n";
                return false;
            }
            if (scan + 2 < st && s[scan] == ';' && s[scan + 1] == '2' && s[scan + 2] == ';') {
                const char* cur = s.c_str() + scan + 3;
                char* np = nullptr;
                unsigned long r = std::strtoul(cur, &np, 10);
                if (!np || *np != ';') return false;
                unsigned long g = std::strtoul(np + 1, &np, 10);
                if (!np || *np != ';') return false;
                unsigned long b = std::strtoul(np + 1, &np, 10);
                if (r > 100 || g > 100 || b > 100) {
                    std::cerr << "[!] Sixel RGB component > 100%: " << r << ";" << g << ";" << b << "\n";
                    return false;
                }
                out_palette_defs++;
            }
        }
        pos = st + 2;
    }

    return true;
}

bool testTerminalScopeSequences() {
    std::string enter = terminal::TerminalScope::kEnterSequences;
    std::string exit_seq = terminal::TerminalScope::kExitSequences;

    const char* req_enter[] = {
        "\033[?1049h", "\033[?25l", "\033[?7l", "\033[?80l", "\033[?1070h", "\033[?8452h"
    };
    for (const char* token : req_enter) {
        if (enter.find(token) == std::string::npos) {
            std::cerr << "[!] Missing enter escape sequence token\n";
            return false;
        }
    }

    if (exit_seq.rfind("\033\\\033[?2026l", 0) != 0) {
        std::cerr << "[!] Exit sequence must begin by terminating open DCS & DEC 2026\n";
        return false;
    }
    const char* req_exit[] = {
        "\033[?8452l", "\033[?1070l", "\033[?7h", "\033[?25h", "\033[?1049l", "\033[0m"
    };
    for (const char* token : req_exit) {
        if (exit_seq.find(token) == std::string::npos) {
            std::cerr << "[!] Missing exit escape sequence token\n";
            return false;
        }
    }
    return true;
}

bool testAnsiEscapeMapping() {
    if (terminal::mapAnsiEscapeSequence("\033") != 27) return false;
    if (terminal::mapAnsiEscapeSequence("\033[A") != 'k') return false;
    if (terminal::mapAnsiEscapeSequence("\033[B") != 'j') return false;
    if (terminal::mapAnsiEscapeSequence("\033[C") != 'l') return false;
    if (terminal::mapAnsiEscapeSequence("\033[D") != 'h') return false;
    if (terminal::mapAnsiEscapeSequence("\033OD") != 'h') return false;
    if (terminal::mapAnsiEscapeSequence("\033[15~") != 0) return false;
    return true;
}

bool testLoopingPipeWrite() {
    std::string payload(512 * 1024, 'A');
    for (size_t i = 0; i < payload.size(); ++i) {
        payload[i] = static_cast<char>('?' + (i % 64));
    }
    payload.append("\033\\\033[?2026l");
    std::string received;

#ifdef _WIN32
    HANDLE rd = nullptr;
    HANDLE wr = nullptr;
    if (!CreatePipe(&rd, &wr, nullptr, 4096)) {
        std::cerr << "[!] CreatePipe failed\n";
        return false;
    }
    std::jthread reader([&]() {
        char buf[1024];
        DWORD n = 0;
        while (ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n > 0) {
            received.append(buf, n);
        }
    });
    bool ok = terminal::writeAllHandle(wr, payload.data(), payload.size(), nullptr);
    CloseHandle(wr);
    reader.join();
    CloseHandle(rd);
    if (!ok) {
        std::cerr << "[!] writeAllHandle failed\n";
        return false;
    }
#else
    int fds[2]{-1, -1};
    if (pipe(fds) != 0) {
        std::cerr << "[!] pipe() failed\n";
        return false;
    }
    int flags = fcntl(fds[1], F_GETFL, 0);
    if (flags >= 0) fcntl(fds[1], F_SETFL, flags | O_NONBLOCK);
    std::jthread reader([&]() {
        char buf[1024];
        while (true) {
            ssize_t n = read(fds[0], buf, sizeof(buf));
            if (n > 0) {
                received.append(buf, static_cast<size_t>(n));
            } else {
                break;
            }
        }
    });
    bool ok = terminal::writeAllFd(fds[1], payload.data(), payload.size(), nullptr);
    close(fds[1]);
    reader.join();
    close(fds[0]);
    if (!ok) {
        std::cerr << "[!] writeAllFd failed\n";
        return false;
    }
#endif

    if (received != payload) {
        std::cerr << "[!] Pipe transfer mismatch: sent=" << payload.size()
                  << " received=" << received.size() << "\n";
        return false;
    }
    return true;
}

bool testBitpackerParity() {
    const uint32_t widths[] = {1, 17, 32, 65, 319, 640};
    for (uint32_t w : widths) {
        std::vector<uint8_t> row_bufs[6];
        const uint8_t* rows[6];
        for (int r = 0; r < 6; ++r) {
            row_bufs[r].resize(w);
            for (uint32_t x = 0; x < w; ++x) {
                row_bufs[r][x] = static_cast<uint8_t>((x * 7 + r * 3) % 5);
            }
            rows[r] = row_bufs[r].data();
        }
        std::vector<char> out_avx(w + 64, 0);
        std::vector<char> out_scalar(w + 64, 0);
        for (uint8_t c = 0; c < 5; ++c) {
            uint32_t len_avx = sixel::BitpackerAVX2::packBandColor(rows, c, w, out_avx.data());
            uint32_t len_sc = sixel::BitpackerScalar::packBandColor(rows, c, w, out_scalar.data());
            if (len_avx != len_sc ||
                std::memcmp(out_avx.data(), out_scalar.data(), len_avx) != 0) {
                std::cerr << "[!] AVX2 vs Scalar bitpacker mismatch at width=" << w << "\n";
                return false;
            }
        }
    }
    return true;
}

bool testEncoderInvariants() {
    sixel::Palette pal;
    sixel::SixelEncoder enc(pal);

    // 1. Default encodeIndexed must NOT skip identical frames when use_delta defaults to false
    constexpr uint32_t w = 320;
    constexpr uint32_t h = 120;
    std::vector<uint8_t> indexed(static_cast<size_t>(w) * h, 42);
    std::string idx_f1, idx_f2;
    enc.encodeIndexed(indexed.data(), w, h, idx_f1);
    enc.encodeIndexed(indexed.data(), w, h, idx_f2);
    size_t pals_f1 = 0, pals_f2 = 0;
    if (!validateSixelStream(idx_f1, 1, pals_f1, true) ||
        !validateSixelStream(idx_f2, 1, pals_f2, true) ||
        idx_f1.size() != idx_f2.size()) {
        std::cerr << "[!] Default encodeIndexed skipped frame unexpectedly\n";
        return false;
    }

    // 2. Sparse color frame in sliced mode must prune unused palette definitions
    std::vector<uint8_t> two_color_rgb(static_cast<size_t>(w) * h * 3, 0);
    for (size_t i = 0; i < static_cast<size_t>(w) * (h / 2); ++i) {
        two_color_rgb[i * 3 + 0] = 255;
        two_color_rgb[i * 3 + 1] = 64;
        two_color_rgb[i * 3 + 2] = 0;
    }
    std::string sparse_out;
    enc.encodeRGB24Sixel(two_color_rgb.data(), w, h, sparse_out, true, sixel::DitherMode::None, 20, false);
    size_t sparse_pal_defs = 0;
    if (!validateSixelStream(sparse_out, 2, sparse_pal_defs, true) || sparse_pal_defs > 4) {
        std::cerr << "[!] Sparse frame emitted excessive palette definitions: " << sparse_pal_defs << "\n";
        return false;
    }

    // 3. Strip cache behavior: identical frame emits 0 bytes; bottom strip change emits 1 strip; reset forces all
    std::vector<uint8_t> grad(static_cast<size_t>(w) * h * 3, 0);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            size_t i = (static_cast<size_t>(y) * w + x) * 3;
            grad[i + 0] = static_cast<uint8_t>((x * 255) / w);
            grad[i + 1] = static_cast<uint8_t>((y * 255) / h);
            grad[i + 2] = static_cast<uint8_t>((x ^ y) & 0xFF);
        }
    }
    std::string out_first, out_same, out_bottom, out_reset;
    enc.resetDelta();
    enc.encodeRGB24Sixel(grad.data(), w, h, out_first, true, sixel::DitherMode::None, 20, true);
    size_t n_pals = 0;
    if (!validateSixelStream(out_first, 2, n_pals, true)) return false;

    enc.encodeRGB24Sixel(grad.data(), w, h, out_same, true, sixel::DitherMode::None, 20, true);
    if (!out_same.empty()) {
        std::cerr << "[!] Identical frame with strip cache should emit 0 bytes, got " << out_same.size() << "\n";
        return false;
    }

    // Modify only bottom half (second 60px strip)
    for (uint32_t y = 60; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            grad[(static_cast<size_t>(y) * w + x) * 3 + 2] ^= 0x55;
        }
    }
    enc.encodeRGB24Sixel(grad.data(), w, h, out_bottom, true, sixel::DitherMode::None, 20, true);
    if (!validateSixelStream(out_bottom, 1, n_pals, true)) {
        std::cerr << "[!] Single changed strip should emit exactly 1 DCS block\n";
        return false;
    }

    enc.resetDelta();
    enc.encodeRGB24Sixel(grad.data(), w, h, out_reset, true, sixel::DitherMode::None, 20, true);
    if (!validateSixelStream(out_reset, 2, n_pals, true)) {
        std::cerr << "[!] resetDelta() must force full 2-strip repaint\n";
        return false;
    }

    return true;
}

} // namespace

int main() {
    if (!testTerminalScopeSequences()) return 1;
    if (!testAnsiEscapeMapping()) return 1;
    if (!testLoopingPipeWrite()) return 1;
    if (!testBitpackerParity()) return 1;
    if (!testEncoderInvariants()) return 1;

    std::cout << "[+] All protocol, I/O, and encoder invariant checks passed\n";
    return 0;
}
