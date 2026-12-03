#define MINIAUDIO_IMPLEMENTATION
#include "audio/miniaudio.h"

#include "audio/audio_engine.hpp"
#include "media/ffmpeg_pipe_decoder.hpp"

#include <iostream>
#include <sstream>
#include <thread>
#include <mutex>
#include <vector>
#include <cstdio>
#include <cstring>
#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#endif

namespace bitshade::audio {

// Lock-free single-producer single-consumer circular PCM ring buffer
class PCMRingBuffer {
public:
    explicit PCMRingBuffer(size_t capacity_bytes)
        : m_buffer(capacity_bytes), m_capacity(capacity_bytes) {}

    size_t write(const uint8_t* data, size_t bytes) {
        size_t head = m_head.load(std::memory_order_relaxed);
        size_t tail = m_tail.load(std::memory_order_acquire);

        size_t available = (tail > head) ? (tail - head - 1) : (m_capacity - head + tail - 1);
        size_t to_write = std::min(bytes, available);

        if (to_write == 0) return 0;

        size_t first_part = std::min(to_write, m_capacity - head);
        std::memcpy(&m_buffer[head], data, first_part);

        size_t second_part = to_write - first_part;
        if (second_part > 0) {
            std::memcpy(&m_buffer[0], data + first_part, second_part);
        }

        m_head.store((head + to_write) % m_capacity, std::memory_order_release);
        return to_write;
    }

    size_t read(uint8_t* dest, size_t bytes) {
        size_t head = m_head.load(std::memory_order_acquire);
        size_t tail = m_tail.load(std::memory_order_relaxed);

        size_t available = (head >= tail) ? (head - tail) : (m_capacity - tail + head);
        size_t to_read = std::min(bytes, available);

        if (to_read == 0) return 0;

        size_t first_part = std::min(to_read, m_capacity - tail);
        std::memcpy(dest, &m_buffer[tail], first_part);

        size_t second_part = to_read - first_part;
        if (second_part > 0) {
            std::memcpy(dest + first_part, &m_buffer[0], second_part);
        }

        m_tail.store((tail + to_read) % m_capacity, std::memory_order_release);
        return to_read;
    }

    void clear() {
        m_head.store(0, std::memory_order_relaxed);
        m_tail.store(0, std::memory_order_release);
    }

private:
    std::vector<uint8_t> m_buffer;
    size_t m_capacity;
    std::atomic<size_t> m_head{0};
    std::atomic<size_t> m_tail{0};
};

struct AudioEngine::Impl {
    ma_device device;
    bool device_initialized{false};
    PCMRingBuffer ring_buffer{1024 * 1024 * 2}; // 2MB PCM buffer (~5.5 seconds)

    std::jthread reader_thread;
    std::atomic<bool> stop_reader{false};

#ifdef _WIN32
    HANDLE h_pipe_read{nullptr};
    HANDLE h_proc{nullptr};
#else
    FILE* pipe{nullptr};
#endif

    AudioEngine* parent{nullptr};

    void startAudioProcess(const std::string& filepath, double start_time) {
        stopAudioProcess();
        stop_reader = false;

        std::string ffmpeg_bin = media::FFmpegPipeDecoder::findFFmpegBinary();

        std::ostringstream cmd;
        cmd << "\"" << ffmpeg_bin << "\" -v error ";
        if (start_time > 0.0) {
            cmd << "-ss " << start_time << " ";
        }
        cmd << "-i \"" << filepath << "\" -vn -f s16le -ac 2 -ar 48000 pipe:1";

        std::string cmd_str = cmd.str();

#ifdef _WIN32
        SECURITY_ATTRIBUTES sa;
        sa.nLength = sizeof(SECURITY_ATTRIBUTES);
        sa.bInheritHandle = TRUE;
        sa.lpSecurityDescriptor = nullptr;

        HANDLE h_read = nullptr;
        HANDLE h_write = nullptr;
        if (!CreatePipe(&h_read, &h_write, &sa, 1024 * 512)) return;

        SetHandleInformation(h_read, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOA si;
        ZeroMemory(&si, sizeof(si));
        si.cb = sizeof(si);
        si.hStdOutput = h_write;
        si.hStdError = INVALID_HANDLE_VALUE;
        si.hStdInput = INVALID_HANDLE_VALUE;
        si.dwFlags |= STARTF_USESTDHANDLES;

        PROCESS_INFORMATION pi;
        ZeroMemory(&pi, sizeof(pi));

        std::vector<char> buf(cmd_str.begin(), cmd_str.end());
        buf.push_back('\0');

        BOOL ok = CreateProcessA(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        CloseHandle(h_write);

        if (!ok) {
            CloseHandle(h_read);
            return;
        }

        CloseHandle(pi.hThread);
        h_pipe_read = h_read;
        h_proc = pi.hProcess;
#else
        pipe = popen(cmd_str.c_str(), "r");
        if (!pipe) return;
#endif

        parent->m_has_audio = true;

        // Background thread fills PCM ring buffer
        reader_thread = std::jthread([this](std::stop_token st) {
            std::vector<uint8_t> temp(4096 * 4); // 16KB read chunk
            while (!st.stop_requested() && !stop_reader) {
                size_t bytes_read = 0;
#ifdef _WIN32
                DWORD dw_read = 0;
                BOOL read_ok = ReadFile(h_pipe_read, temp.data(), static_cast<DWORD>(temp.size()), &dw_read, nullptr);
                if (!read_ok || dw_read == 0) break;
                bytes_read = dw_read;
#else
                size_t count = fread(temp.data(), 1, temp.size(), pipe);
                if (count == 0) break;
                bytes_read = count;
#endif
                size_t written = 0;
                while (written < bytes_read && !st.stop_requested() && !stop_reader) {
                    size_t w = ring_buffer.write(temp.data() + written, bytes_read - written);
                    written += w;
                    if (w == 0) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    }
                }
            }
        });
    }

    void stopAudioProcess() {
        stop_reader = true;
        if (reader_thread.joinable()) {
            reader_thread.request_stop();
            reader_thread.join();
        }

#ifdef _WIN32
        if (h_pipe_read) {
            CloseHandle(h_pipe_read);
            h_pipe_read = nullptr;
        }
        if (h_proc) {
            TerminateProcess(h_proc, 0);
            WaitForSingleObject(h_proc, 200);
            CloseHandle(h_proc);
            h_proc = nullptr;
        }
#else
        if (pipe) {
            pclose(pipe);
            pipe = nullptr;
        }
#endif
        ring_buffer.clear();
    }
};

static void dataCallback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
    (void)pInput;
    auto* self = static_cast<AudioEngine*>(pDevice->pUserData);
    if (self) {
        self->processAudio(pOutput, frameCount);
    }
}

void AudioEngine::processAudio(void* pOutput, uint32_t frameCount) {
    if (!m_impl) return;

    size_t bytes_needed = frameCount * sizeof(int16_t) * kChannels;
    size_t bytes_read = m_impl->ring_buffer.read(static_cast<uint8_t*>(pOutput), bytes_needed);

    // Fill remaining with silence if ring buffer underruns
    if (bytes_read < bytes_needed) {
        std::memset(static_cast<uint8_t*>(pOutput) + bytes_read, 0, bytes_needed - bytes_read);
    }

    // Apply volume attenuation / mute
    if (isMuted()) {
        std::memset(pOutput, 0, bytes_needed);
    } else {
        float vol = getVolume();
        if (vol != 1.0f) {
            auto* samples = static_cast<int16_t*>(pOutput);
            size_t sample_count = bytes_needed / sizeof(int16_t);
            for (size_t i = 0; i < sample_count; ++i) {
                samples[i] = static_cast<int16_t>(std::clamp(samples[i] * vol, -32768.0f, 32767.0f));
            }
        }
    }

    // Advance audio clock
    if (!isPaused()) {
        m_samples_played.fetch_add(frameCount, std::memory_order_relaxed);
    }
}

AudioEngine::AudioEngine()
    : m_impl(std::make_unique<Impl>()) {
    m_impl->parent = this;
}

AudioEngine::~AudioEngine() {
    close();
}

bool AudioEngine::open(const std::string& filepath, double start_time) {
    close();
    m_filepath = filepath;
    m_samples_played.store(0, std::memory_order_relaxed);
    m_base_pts_samples.store(static_cast<int64_t>(start_time * kSampleRate), std::memory_order_release);

    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_s16;
    config.playback.channels = kChannels;
    config.sampleRate = kSampleRate;
    config.dataCallback = dataCallback;
    config.pUserData = this;

    if (ma_device_init(nullptr, &config, &m_impl->device) != MA_SUCCESS) {
        return false;
    }
    m_impl->device_initialized = true;

    m_impl->startAudioProcess(filepath, start_time);

    if (ma_device_start(&m_impl->device) != MA_SUCCESS) {
        close();
        return false;
    }

    m_running = true;
    m_paused = false;
    return true;
}

void AudioEngine::setPaused(bool paused) {
    m_paused = paused;
    if (m_impl && m_impl->device_initialized) {
        if (paused) {
            ma_device_stop(&m_impl->device);
        } else {
            ma_device_start(&m_impl->device);
        }
    }
}

void AudioEngine::seek(double timestamp_seconds) {
    if (!m_running) return;

    if (m_impl && m_impl->device_initialized) {
        ma_device_stop(&m_impl->device);
    }

    m_samples_played.store(0, std::memory_order_relaxed);
    m_base_pts_samples.store(static_cast<int64_t>(timestamp_seconds * kSampleRate), std::memory_order_release);

    m_impl->startAudioProcess(m_filepath, timestamp_seconds);

    if (m_impl && m_impl->device_initialized && !m_paused) {
        ma_device_start(&m_impl->device);
    }
}

void AudioEngine::setVolume(float volume) {
    m_volume.store(std::clamp(volume, 0.0f, 1.5f), std::memory_order_relaxed);
}

void AudioEngine::toggleMute() {
    m_muted.store(!m_muted.load(std::memory_order_relaxed), std::memory_order_relaxed);
}

double AudioEngine::getMasterClock() const {
    int64_t base = m_base_pts_samples.load(std::memory_order_relaxed);
    int64_t played = m_samples_played.load(std::memory_order_relaxed);
    return static_cast<double>(base + played) / kSampleRate;
}

void AudioEngine::close() {
    m_running = false;
    if (m_impl) {
        if (m_impl->device_initialized) {
            ma_device_stop(&m_impl->device);
            ma_device_uninit(&m_impl->device);
            m_impl->device_initialized = false;
        }
        m_impl->stopAudioProcess();
    }
    m_has_audio = false;
}

} // namespace bitshade::audio
