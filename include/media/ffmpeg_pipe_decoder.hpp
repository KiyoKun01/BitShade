#pragma once

#include "media/video_frame.hpp"
#include <cstdio>
#include <string>
#include <memory>
#include <atomic>

namespace bitshade::media {

class FFmpegPipeDecoder {
public:
    FFmpegPipeDecoder();
    ~FFmpegPipeDecoder();

    /**
     * @brief Find the absolute path to ffmpeg executable.
     */
    static std::string findFFmpegBinary();

    /**
     * @brief Find the absolute path to ffprobe executable.
     */
    static std::string findFFprobeBinary();

    /**
     * @brief Probe media metadata (resolution, fps, duration).
     */
    static bool probeMedia(const std::string& filepath, MediaMetadata& out_meta);

    /**
     * @brief Open a media file or URL and start hardware-accelerated video decoding pipe.
     * @param filepath Path to video file or network URL.
     * @param max_width Maximum width to fit within.
     * @param max_height Maximum height to fit within.
     * @param letterbox If true, pad frame with black letterbox/pillarbox to center video.
     * @return true if process started successfully, false otherwise.
     */
    bool open(const std::string& filepath, uint32_t max_width, uint32_t max_height, bool letterbox = true);

    /**
     * @brief Read the next decoded RGB24 frame from the pipe.
     * @param frame Destination VideoFrame to populate.
     * @return true if frame read successfully, false on EOF or error.
     */
    bool readFrame(VideoFrame& frame);

    /**
     * @brief Seek to a specific timestamp in seconds.
     */
    bool seek(double timestamp_seconds);

    /**
     * @brief Close the decoder and terminate child process.
     */
    void close();

    [[nodiscard]] bool isOpen() const noexcept { return m_is_open; }
    [[nodiscard]] const MediaMetadata& getMetadata() const noexcept { return m_metadata; }
    [[nodiscard]] uint32_t getScaledWidth() const noexcept { return m_width; }
    [[nodiscard]] uint32_t getScaledHeight() const noexcept { return m_height; }
    [[nodiscard]] uint32_t getVideoWidth() const noexcept { return m_video_width; }
    [[nodiscard]] uint32_t getVideoHeight() const noexcept { return m_video_height; }
    [[nodiscard]] bool isLetterboxed() const noexcept { return m_letterbox; }
    [[nodiscard]] const std::string& getLastError() const noexcept { return m_last_error; }

private:
    std::string m_filepath;
    std::string m_ffmpeg_binary;
    std::string m_last_error;
    uint32_t m_width{0};        // Output frame width (canvas width if letterboxed)
    uint32_t m_height{0};       // Output frame height (canvas height if letterboxed)
    uint32_t m_video_width{0};  // Native scaled video width from FFmpeg
    uint32_t m_video_height{0}; // Native scaled video height from FFmpeg
    uint32_t m_pad_x{0};        // Left letterbox offset
    uint32_t m_pad_y{0};        // Top letterbox offset
    bool m_letterbox{true};
    std::vector<uint8_t> m_raw_video_buffer;
    std::atomic<bool> m_is_open{false};
    MediaMetadata m_metadata;
    int64_t m_frame_counter{0};

#ifdef _WIN32
    void* m_pipe_read{nullptr};
    void* m_pipe_err_read{nullptr};
    void* m_proc_handle{nullptr};
#else
    FILE* m_pipe{nullptr};
#endif

    void startProcess(double start_time = 0.0);
    void stopProcess();
};

} // namespace bitshade::media
