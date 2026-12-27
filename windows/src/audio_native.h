#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace dokodemo::audio {

struct PcmClip {
    std::uint32_t sample_rate = 0;
    std::uint16_t channels = 0;
    std::vector<std::int16_t> samples;
    std::uint64_t FrameCount() const noexcept;
    double DurationSeconds() const noexcept;
};

// Accepts RIFF PCM16 little-endian mono/stereo only; fails explicitly on other
// codecs, truncated chunks, duplicate data/fmt chunks, or inconsistent sizes.
bool LoadPcm16Wave(const std::filesystem::path& path,
                  std::shared_ptr<const PcmClip>& clip, std::string& error);

struct SampleLoop {
    std::uint64_t begin_frame = 0;
    std::uint64_t end_frame = 0; // Exclusive. Frames use the decoded PCM clock.
};

// Only available under DOKODEMO_TEST_AUDIO=null. New submissions on this
// thread use the same timeline, including voices allocated during playback.
// Existing queues retain the last timestamp when the scope ends.
class ScopedNullClock {
public:
    ScopedNullClock();
    ~ScopedNullClock();
    ScopedNullClock(const ScopedNullClock&) = delete;
    ScopedNullClock& operator=(const ScopedNullClock&) = delete;
    bool SetMicroseconds(std::uint64_t absolute) noexcept;
    std::uint64_t Microseconds() const noexcept { return *time_; }

private:
    std::shared_ptr<std::uint64_t> time_;
};

struct NullQueueSnapshot {
    std::shared_ptr<const PcmClip> clip;
    std::optional<SampleLoop> loop;
    std::uint64_t generation = 0;     // Successful submissions on this player.
    std::uint64_t elapsed_frames = 0; // Includes completed loop iterations.
    std::uint64_t cursor_frame = 0;   // Next frame in clip, or the exclusive end.
    float volume = 1.0f;              // SetVolume only. Game gain is in the PCM.
    bool playing = false, paused = false, device_unavailable = false;
};

// A native WinMM output voice. Use independent objects for simultaneous music
// and effects. All methods belong to one caller thread. The shared clip stays
// alive until Stop/destruction. No FFmpeg, ISO, PSP library, or emulator is used
// at runtime. An optional loop plays its intro once, then repeats the exact PCM
// interval; it deliberately does not interpret SGXD sequences or envelopes.
class Win32Player {
public:
    Win32Player();
    ~Win32Player();
    Win32Player(const Win32Player&) = delete;
    Win32Player& operator=(const Win32Player&) = delete;
    Win32Player(Win32Player&&) = delete;
    Win32Player& operator=(Win32Player&&) = delete;

    bool Play(std::shared_ptr<const PcmClip> clip,
              std::optional<SampleLoop> loop, std::string& error);
    bool Pause(std::string& error);
    bool Resume(std::string& error);
    bool SetSuspended(bool suspended, std::string& error);
    bool SetVolume(float gain, std::string& error); // 0..1, both channels.
    bool IsPlaying() const noexcept;
    bool IsPaused() const noexcept;
    bool ElapsedPcmFrames(std::uint32_t& frames, std::string& error) const;
    void Stop() noexcept;
    static bool UsesNullOutput() noexcept;
    static std::uint32_t DeviceCount() noexcept;

    // Neither operation can enable silent output. The simulated MMRESULT
    // applies once, after the next clip and loop pass validation.
    bool SetNullOpenResult(std::uint32_t result) noexcept;
    std::optional<NullQueueSnapshot> InspectNullQueue() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dokodemo::audio
