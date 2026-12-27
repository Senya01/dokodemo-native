// Include at file scope. The test never opens or enumerates a WinMM device.
#include "audio_native.h"
#include <stdexcept>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>

static void CheckNullQueue() {
    using namespace dokodemo::audio;
    const auto require = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    require(Win32Player::UsesNullOutput() && !Win32Player::DeviceCount(), "Null audio required");
    Win32Player player;
    std::string error;
    const auto inspect = [&] {
        const auto state = player.InspectNullQueue();
        require(state.has_value(), "Cannot inspect the null queue");
        return *state;
    };
    auto clip = std::make_shared<PcmClip>();
    clip->channels = 2;
    clip->sample_rate = 44100;
    for (int i = 0; i < 441; ++i) {
        clip->samples.push_back(static_cast<std::int16_t>(i));
        clip->samples.push_back(static_cast<std::int16_t>(-i));
    }

    {
        ScopedNullClock clock;
        require(!inspect().clip && !inspect().generation && !player.IsPlaying(), "Queue started busy");
        require(player.SetNullOpenResult(MMSYSERR_NODRIVER) &&
                !player.Play({}, {}, error) && !error.empty() &&
                !player.Play(clip, SampleLoop{0,442}, error) && !error.empty() &&
                !inspect().generation, "Invalid input reached device selection");
        require(player.Play(clip, {}, error) && error.empty() && player.SetVolume(0.25f, error) &&
                !player.SetVolume(1.1f, error), "Device fallback or volume validation failed");
        const auto first = inspect();
        require(first.device_unavailable && first.playing && !first.paused && first.generation == 1 &&
                first.clip == clip && !first.loop && first.volume == 0.25f && !first.elapsed_frames,
                "Missing one-shot after a driver failure");
        require(clock.SetMicroseconds(1250) && !clock.SetMicroseconds(1249) &&
                clock.Microseconds() == 1250 && player.SetSuspended(true, error) &&
                player.SetSuspended(true, error) && clock.SetMicroseconds(1001250),
                "Nonmonotonic clock or pause failed");
        std::uint32_t elapsed = 0;
        require(player.IsPlaying() && player.IsPaused() && inspect().cursor_frame == 55 &&
                player.ElapsedPcmFrames(elapsed, error) && elapsed == 55 &&
                player.SetSuspended(false, error) && player.SetSuspended(false, error),
                "Suspension changed the PCM cursor");
        require(clock.SetMicroseconds(1009999) && player.IsPlaying() && inspect().cursor_frame == 440 &&
                clock.SetMicroseconds(1010000) && !player.IsPlaying() && inspect().cursor_frame == 441 &&
                player.ElapsedPcmFrames(elapsed, error) && elapsed == 441,
                "One-shot missed the exact end after resume");

        require(player.SetNullOpenResult(MMSYSERR_BADDEVICEID) &&
                player.Play(clip, SampleLoop{100,300}, error), "Missing device rejected the loop");
        const auto loop = inspect();
        require(loop.generation == 2 && loop.device_unavailable && loop.volume == 1.0f &&
                loop.loop && loop.loop->begin_frame == 100 && loop.loop->end_frame == 300 &&
                clock.SetMicroseconds(1016802) && inspect().cursor_frame == 299 &&
                clock.SetMicroseconds(1016803) && inspect().cursor_frame == 100 &&
                clock.SetMicroseconds(1030000) && inspect().cursor_frame == 282 &&
                inspect().elapsed_frames == 882, "Loop repeated its intro or included the tail");

        require(player.SetNullOpenResult(MMSYSERR_ALLOCATED) &&
                player.Play(clip, SampleLoop{0,441}, error) && inspect().device_unavailable,
                "Busy device rejected the loop");
        constexpr std::uint64_t repeats = 0xffffffffu;
        const auto end = clock.Microseconds() + repeats * 10000;
        require(clock.SetMicroseconds(end - 1) && player.IsPlaying() && inspect().cursor_frame == 440 &&
                clock.SetMicroseconds(end) && !player.IsPlaying() && inspect().elapsed_frames == repeats * 441 &&
                inspect().cursor_frame == 441, "The full WinMM repeat count did not retire");

        constexpr MMRESULT failures[]{WAVERR_BADFORMAT, WAVERR_SYNC, MMSYSERR_NOMEM,
                                      MMSYSERR_INVALPARAM, MMSYSERR_ERROR};
        for (auto code : failures) {
            require(player.SetNullOpenResult(code) && !player.Play(clip, {}, error) &&
                    error.find("waveOutOpen") != std::string::npos && !inspect().clip &&
                    inspect().generation == 3, "A device fallback masked a real error");
        }
        require(player.Play(clip, {}, error) && error.empty() && !inspect().device_unavailable &&
                inspect().generation == 4 && clock.SetMicroseconds(end + 5000) &&
                inspect().cursor_frame == 220, "The next submission inherited a device failure");
    }

    // A surviving voice keeps its clock even if a new timeline starts at zero.
    ScopedNullClock next;
    require(player.Pause(error) && player.Resume(error) && next.SetMicroseconds(100) &&
            player.IsPlaying() && inspect().cursor_frame == 220, "Expired clock changed an active queue");
    require(player.Play(clip, {}, error) && inspect().generation == 5 && !inspect().cursor_frame &&
            next.SetMicroseconds(10100) && !player.IsPlaying(), "Player ignored the new clock");
    player.Stop();
    require(!inspect().clip && !inspect().loop && !inspect().playing && !inspect().paused &&
            !inspect().cursor_frame && inspect().generation == 5, "Stopped player retained a voice");
}
