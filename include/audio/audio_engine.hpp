#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <atomic>
#include <memory>

namespace sixelcinema::audio {

class AudioEngine {
public:
    static constexpr uint32_t kSampleRate = 48000;
    static constexpr uint32_t kChannels = 2; // Stereo

    AudioEngine();
    ~AudioEngine();

    /**
     * @brief Open media file and start audio playback pipeline.
     */
    bool open(const std::string& filepath, double start_time = 0.0);

    /**
     * @brief Pause or resume audio playback.
     */
    void setPaused(bool paused);

    /**
     * @brief Seek audio to timestamp in seconds.
     */
    void seek(double timestamp_seconds);

    /**
     * @brief Adjust volume [0.0 to 1.5] (100% = 1.0).
     */
    void setVolume(float volume);

    /**
     * @brief Toggle mute state.
     */
    void toggleMute();

    /**
     * @brief Get the current playback master PTS in seconds.
     */
    [[nodiscard]] double getMasterClock() const;

    [[nodiscard]] bool isPaused() const noexcept { return m_paused; }
    [[nodiscard]] bool isMuted() const noexcept { return m_muted; }
    [[nodiscard]] float getVolume() const noexcept { return m_volume; }
    [[nodiscard]] bool hasAudio() const noexcept { return m_has_audio; }

    void close();

    /**
     * @brief Process audio callback frames (internal use by soundcard callback).
     */
    void processAudio(void* pOutput, uint32_t frameCount);

private:
    std::string m_filepath;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_paused{false};
    std::atomic<bool> m_muted{false};
    std::atomic<float> m_volume{1.0f};
    std::atomic<bool> m_has_audio{false};

    // Master clock tracking
    std::atomic<int64_t> m_samples_played{0};
    std::atomic<int64_t> m_base_pts_samples{0};

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace sixelcinema::audio
