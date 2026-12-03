#include "media/ffmpeg_pipe_decoder.hpp"

#include <iostream>
#include <sstream>
#include <vector>
#include <filesystem>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#endif

namespace bitshade::media {

std::string FFmpegPipeDecoder::findFFmpegBinary() {
    const char* env_path = std::getenv("FFMPEG_PATH");
    if (env_path && std::filesystem::exists(env_path)) {
        return env_path;
    }

#ifdef _WIN32
    char found_buf[MAX_PATH];
    if (SearchPathA(nullptr, "ffmpeg.exe", nullptr, MAX_PATH, found_buf, nullptr) > 0) {
        return found_buf;
    }

    const char* user_profile = std::getenv("USERPROFILE");
    if (user_profile) {
        std::string scoop_bin = std::string(user_profile) + "\\scoop\\apps\\ffmpeg\\current\\bin\\ffmpeg.exe";
        if (std::filesystem::exists(scoop_bin)) return scoop_bin;

        std::string scoop_shim = std::string(user_profile) + "\\scoop\\shims\\ffmpeg.exe";
        if (std::filesystem::exists(scoop_shim)) return scoop_shim;
    }

    const char* program_data = std::getenv("ProgramData");
    if (program_data) {
        std::string choco_path = std::string(program_data) + "\\chocolatey\\bin\\ffmpeg.exe";
        if (std::filesystem::exists(choco_path)) return choco_path;
    }

    const std::string common[] = {
        "C:\\ffmpeg\\bin\\ffmpeg.exe",
        "C:\\Program Files\\ffmpeg\\bin\\ffmpeg.exe"
    };
    for (const auto& p : common) {
        if (std::filesystem::exists(p)) return p;
    }
#else
    const std::string common[] = {
        "/usr/bin/ffmpeg",
        "/usr/local/bin/ffmpeg",
        "/opt/homebrew/bin/ffmpeg"
    };
    for (const auto& p : common) {
        if (std::filesystem::exists(p)) return p;
    }
#endif

#ifdef _WIN32
    return "ffmpeg.exe";
#else
    return "ffmpeg";
#endif
}

std::string FFmpegPipeDecoder::findFFprobeBinary() {
    const char* env_path = std::getenv("FFPROBE_PATH");
    if (env_path && std::filesystem::exists(env_path)) {
        return env_path;
    }

#ifdef _WIN32
    char found_buf[MAX_PATH];
    if (SearchPathA(nullptr, "ffprobe.exe", nullptr, MAX_PATH, found_buf, nullptr) > 0) {
        return found_buf;
    }

    const char* user_profile = std::getenv("USERPROFILE");
    if (user_profile) {
        std::string scoop_bin = std::string(user_profile) + "\\scoop\\apps\\ffmpeg\\current\\bin\\ffprobe.exe";
        if (std::filesystem::exists(scoop_bin)) return scoop_bin;

        std::string scoop_shim = std::string(user_profile) + "\\scoop\\shims\\ffprobe.exe";
        if (std::filesystem::exists(scoop_shim)) return scoop_shim;
    }
#endif

#ifdef _WIN32
    return "ffprobe.exe";
#else
    return "ffprobe";
#endif
}

bool FFmpegPipeDecoder::probeMedia(const std::string& filepath, MediaMetadata& out_meta) {
    std::string ffprobe = findFFprobeBinary();

    std::ostringstream cmd;
    cmd << "\"" << ffprobe << "\" -v error -select_streams v:0 "
        << "-show_entries stream=width,height,r_frame_rate,duration "
        << "-of default=noprint_wrappers=1 \"" << filepath << "\"";

    std::string cmd_str = cmd.str();

#ifdef _WIN32
    std::string win_cmd = "\"" + cmd_str + "\"";
    FILE* pipe = _popen(win_cmd.c_str(), "r");
#else
    FILE* pipe = popen(cmd_str.c_str(), "r");
#endif

    if (!pipe) return false;

    char line[256];
    bool got_info = false;
    while (fgets(line, sizeof(line), pipe)) {
        std::string s(line);
        if (s.rfind("width=", 0) == 0) {
            out_meta.width = static_cast<uint32_t>(std::atoi(s.substr(6).c_str()));
            got_info = true;
        } else if (s.rfind("height=", 0) == 0) {
            out_meta.height = static_cast<uint32_t>(std::atoi(s.substr(7).c_str()));
            got_info = true;
        } else if (s.rfind("r_frame_rate=", 0) == 0) {
            std::string rate = s.substr(13);
            auto slash = rate.find('/');
            if (slash != std::string::npos) {
                double num = std::atof(rate.substr(0, slash).c_str());
                double den = std::atof(rate.substr(slash + 1).c_str());
                if (den > 0.0) out_meta.fps = num / den;
            } else {
                out_meta.fps = std::atof(rate.c_str());
            }
        } else if (s.rfind("duration=", 0) == 0) {
            out_meta.duration_seconds = std::atof(s.substr(9).c_str());
        }
    }

#ifdef _WIN32
    _pclose(pipe);
#else
    pclose(pipe);
#endif

    if (out_meta.fps <= 0.0 || out_meta.fps > 240.0) {
        out_meta.fps = 30.0;
    }

    return got_info;
}

FFmpegPipeDecoder::FFmpegPipeDecoder() {
    m_ffmpeg_binary = findFFmpegBinary();
}

FFmpegPipeDecoder::~FFmpegPipeDecoder() {
    close();
}

bool FFmpegPipeDecoder::open(const std::string& filepath, uint32_t max_width, uint32_t max_height, bool letterbox) {
    close();
    m_filepath = filepath;
    m_frame_counter = 0;
    m_last_error.clear();
    m_letterbox = letterbox;

    bool is_url = (filepath.rfind("http://", 0) == 0 || filepath.rfind("https://", 0) == 0 || filepath.rfind("rtsp://", 0) == 0);
    if (!is_url && !std::filesystem::exists(filepath)) {
        m_last_error = "Video file does not exist: " + filepath;
        return false;
    }

    // Probe native metadata
    if (!probeMedia(filepath, m_metadata)) {
        m_metadata.width = 1280;
        m_metadata.height = 720;
        m_metadata.fps = 30.0;
    }

    uint32_t canvas_width = std::max(64u, (max_width / 2) * 2);
    // Sixel requires multiple of 6 vertically. Floor to guarantee it doesn't exceed terminal height!
    uint32_t canvas_height = std::max(60u, (max_height / 6) * 6);

    // Scale maintaining aspect ratio within [canvas_width, canvas_height]
    double video_aspect = (m_metadata.height > 0) ? (static_cast<double>(m_metadata.width) / m_metadata.height) : (16.0 / 9.0);
    double target_aspect = static_cast<double>(canvas_width) / canvas_height;

    if (target_aspect > video_aspect) {
        // Limited by height
        m_video_height = canvas_height;
        m_video_width = static_cast<uint32_t>(m_video_height * video_aspect);
    } else {
        // Limited by width
        m_video_width = canvas_width;
        m_video_height = static_cast<uint32_t>(m_video_width / video_aspect);
    }

    // Round video dimensions to even width and multiple of 6 height
    m_video_width = std::max(64u, (m_video_width / 2) * 2);
    m_video_height = std::max(60u, ((m_video_height + 5) / 6) * 6);

    if (m_video_width > canvas_width) m_video_width = canvas_width;
    if (m_video_height > canvas_height) m_video_height = canvas_height;

    if (m_letterbox) {
        m_width = canvas_width;
        m_height = canvas_height;
        m_pad_x = ((canvas_width - m_video_width) / 2 / 2) * 2;
        m_pad_y = ((canvas_height - m_video_height) / 2 / 6) * 6;
    } else {
        m_width = m_video_width;
        m_height = m_video_height;
        m_pad_x = 0;
        m_pad_y = 0;
    }

    startProcess(0.0);
    return m_is_open;
}

void FFmpegPipeDecoder::startProcess(double start_time) {
    stopProcess();

    std::ostringstream cmd;
    cmd << "\"" << m_ffmpeg_binary << "\" -v error -hwaccel auto ";
    if (start_time > 0.0) {
        cmd << "-ss " << start_time << " ";
    }
    cmd << "-i \"" << m_filepath << "\" "
        << "-f rawvideo -pix_fmt rgb24 -s "
        << m_video_width << "x" << m_video_height << " pipe:1";

    std::string cmd_str = cmd.str();

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = nullptr;

    HANDLE h_read = nullptr;
    HANDLE h_write = nullptr;

    if (!CreatePipe(&h_read, &h_write, &sa, 1024 * 1024 * 4)) {
        m_last_error = "CreatePipe failed with error: " + std::to_string(GetLastError());
        return;
    }

    SetHandleInformation(h_read, HANDLE_FLAG_INHERIT, 0);

    // Pipe for stderr
    HANDLE h_err_read = nullptr;
    HANDLE h_err_write = nullptr;
    CreatePipe(&h_err_read, &h_err_write, &sa, 64 * 1024);
    SetHandleInformation(h_err_read, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.hStdOutput = h_write;
    si.hStdError = h_err_write;
    si.hStdInput = INVALID_HANDLE_VALUE;
    si.dwFlags |= STARTF_USESTDHANDLES;

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    std::vector<char> cmd_buf(cmd_str.begin(), cmd_str.end());
    cmd_buf.push_back('\0');

    BOOL success = CreateProcessA(
        nullptr,
        cmd_buf.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi
    );

    CloseHandle(h_write);
    if (h_err_write) CloseHandle(h_err_write);

    if (!success) {
        m_last_error = "CreateProcess failed (error " + std::to_string(GetLastError()) + ") for command: " + cmd_str;
        CloseHandle(h_read);
        if (h_err_read) CloseHandle(h_err_read);
        return;
    }

    CloseHandle(pi.hThread);
    m_pipe_read = h_read;
    m_pipe_err_read = h_err_read;
    m_proc_handle = pi.hProcess;
    m_is_open = true;
#else
    m_pipe = popen(cmd_str.c_str(), "r");
    if (m_pipe) {
        m_is_open = true;
    } else {
        m_last_error = "popen failed for: " + cmd_str;
    }
#endif
}

void FFmpegPipeDecoder::stopProcess() {
    if (!m_is_open) return;

#ifdef _WIN32
    if (m_pipe_read) {
        CloseHandle(static_cast<HANDLE>(m_pipe_read));
        m_pipe_read = nullptr;
    }
    if (m_pipe_err_read) {
        CloseHandle(static_cast<HANDLE>(m_pipe_err_read));
        m_pipe_err_read = nullptr;
    }
    if (m_proc_handle) {
        TerminateProcess(static_cast<HANDLE>(m_proc_handle), 0);
        WaitForSingleObject(static_cast<HANDLE>(m_proc_handle), 300);
        CloseHandle(static_cast<HANDLE>(m_proc_handle));
        m_proc_handle = nullptr;
    }
#else
    if (m_pipe) {
        pclose(m_pipe);
        m_pipe = nullptr;
    }
#endif
    m_is_open = false;
}

bool FFmpegPipeDecoder::readFrame(VideoFrame& frame) {
    if (!m_is_open) return false;

    size_t video_bytes = static_cast<size_t>(m_video_width) * m_video_height * 3;
    bool needs_padding = m_letterbox && (m_pad_x > 0 || m_pad_y > 0 || m_width != m_video_width || m_height != m_video_height);

    uint8_t* dest = nullptr;
    if (needs_padding) {
        if (m_raw_video_buffer.size() < video_bytes) {
            m_raw_video_buffer.resize(video_bytes);
        }
        dest = m_raw_video_buffer.data();
    } else {
        size_t frame_bytes = static_cast<size_t>(m_width) * m_height * 3;
        if (frame.rgb_data.size() < frame_bytes) {
            frame.rgb_data.resize(frame_bytes);
        }
        dest = frame.rgb_data.data();
    }

    size_t total_read = 0;

#ifdef _WIN32
    while (total_read < video_bytes) {
        DWORD bytes_to_read = static_cast<DWORD>(video_bytes - total_read);
        DWORD bytes_read = 0;
        BOOL ok = ReadFile(
            static_cast<HANDLE>(m_pipe_read),
            dest + total_read,
            bytes_to_read,
            &bytes_read,
            nullptr
        );
        if (!ok || bytes_read == 0) {
            // Check if ffmpeg printed an error to stderr
            if (m_pipe_err_read) {
                char err_buf[1024];
                DWORD err_bytes = 0;
                if (ReadFile(static_cast<HANDLE>(m_pipe_err_read), err_buf, sizeof(err_buf) - 1, &err_bytes, nullptr) && err_bytes > 0) {
                    err_buf[err_bytes] = '\0';
                    m_last_error = err_buf;
                }
            }
            return false;
        }
        total_read += bytes_read;
    }
#else
    while (total_read < video_bytes) {
        size_t count = fread(dest + total_read, 1, video_bytes - total_read, m_pipe);
        if (count == 0) {
            return false;
        }
        total_read += count;
    }
#endif

    if (needs_padding) {
        size_t total_canvas_bytes = static_cast<size_t>(m_width) * m_height * 3;
        if (frame.rgb_data.size() != total_canvas_bytes) {
            frame.rgb_data.assign(total_canvas_bytes, 0); // Initialize with pure black
        }

        // Copy decoded video row-by-row into the center of the canvas
        for (uint32_t y = 0; y < m_video_height; ++y) {
            uint8_t* row_dst = frame.rgb_data.data() + ((static_cast<size_t>(y + m_pad_y) * m_width + m_pad_x) * 3);
            const uint8_t* row_src = m_raw_video_buffer.data() + (static_cast<size_t>(y) * m_video_width * 3);
            std::memcpy(row_dst, row_src, static_cast<size_t>(m_video_width) * 3);
        }
    }

    frame.width = m_width;
    frame.height = m_height;
    frame.pts_ms = static_cast<int64_t>((m_frame_counter++ * 1000.0) / m_metadata.fps);
    return true;
}

bool FFmpegPipeDecoder::seek(double timestamp_seconds) {
    if (!m_is_open) return false;
    startProcess(timestamp_seconds);
    m_frame_counter = static_cast<int64_t>(timestamp_seconds * m_metadata.fps);
    return m_is_open;
}

void FFmpegPipeDecoder::close() {
    stopProcess();
}

} // namespace bitshade::media
