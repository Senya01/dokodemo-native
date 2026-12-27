#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>

#include "audio_native.h"

#include <array>
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <utility>

#pragma comment(lib, "winmm.lib")

namespace dokodemo::audio {
namespace {

std::uint16_t U16(const unsigned char* p) {
    return static_cast<std::uint16_t>(p[0] | (static_cast<unsigned>(p[1]) << 8));
}

std::uint32_t U32(const unsigned char* p) {
    return p[0] | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

bool MmResult(MMRESULT result, const char* operation, std::string& error) {
    if (result == MMSYSERR_NOERROR) return true;
    if (Win32Player::UsesNullOutput()) {
        // Even a simulated error must not query the driver for a description.
        error = std::string(operation) + " (" + std::to_string(result) + ")";
        return false;
    }
    std::array<char, MAXERRORLENGTH> detail{};
    waveOutGetErrorTextA(result, detail.data(), static_cast<UINT>(detail.size()));
    error = std::string(operation) + ": " + detail.data() + " (" + std::to_string(result) + ")";
    return false;
}

bool DeviceUnavailable(MMRESULT result) noexcept {
    // The only device ID we ever ask to open is WAVE_MAPPER.
    return result == MMSYSERR_NODRIVER || result == MMSYSERR_BADDEVICEID ||
           result == MMSYSERR_ALLOCATED;
}

// Accessed only by the explicit null backend on the submitting thread.
std::shared_ptr<const std::uint64_t>& ActiveNullClock() noexcept {
    static thread_local std::shared_ptr<const std::uint64_t> current;
    return current;
}

} // namespace

ScopedNullClock::ScopedNullClock() {
    if (!Win32Player::UsesNullOutput()) throw std::logic_error("Null audio required for a controlled clock");
    auto& current = ActiveNullClock();
    if (current) throw std::logic_error("A null audio clock is already active");
    time_ = std::make_shared<std::uint64_t>(0);
    current = time_;
}

ScopedNullClock::~ScopedNullClock() {
    ActiveNullClock().reset();
}

bool ScopedNullClock::SetMicroseconds(std::uint64_t absolute) noexcept {
    if (!Win32Player::UsesNullOutput() || ActiveNullClock() != time_ || absolute < *time_) return false;
    *time_ = absolute;
    return true;
}

std::uint64_t PcmClip::FrameCount() const noexcept {
    return channels ? samples.size() / channels : 0;
}

double PcmClip::DurationSeconds() const noexcept {
    return sample_rate ? static_cast<double>(FrameCount()) / sample_rate : 0.0;
}

bool LoadPcm16Wave(const std::filesystem::path& path,
                  std::shared_ptr<const PcmClip>& clip, std::string& error) {
    clip.reset();
    error.clear();
    try {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        if (!input) { error = "Cannot open PCM WAV"; return false; }
        const auto length = input.tellg();
        if (length < 44 || length > static_cast<std::streamoff>(std::numeric_limits<std::uint32_t>::max())) {
            error = "Invalid PCM WAV length"; return false;
        }
        std::vector<unsigned char> bytes(static_cast<std::size_t>(length));
        input.seekg(0);
        if (!input.read(reinterpret_cast<char*>(bytes.data()), length)) {
            error = "Cannot read complete PCM WAV"; return false;
        }
        if (std::memcmp(bytes.data(), "RIFF", 4) || std::memcmp(bytes.data() + 8, "WAVE", 4) ||
            static_cast<std::uint64_t>(U32(bytes.data() + 4)) + 8 != bytes.size()) {
            error = "Invalid RIFF WAVE header or declared length"; return false;
        }
        const unsigned char* format = nullptr;
        const unsigned char* samples = nullptr;
        std::size_t data_size = 0;
        std::size_t pos = 12;
        while (pos < bytes.size()) {
            if (bytes.size() - pos < 8) { error = "Truncated WAV chunk header"; return false; }
            const auto count = U32(bytes.data() + pos + 4);
            if (count > bytes.size() - pos - 8) { error = "WAV chunk outside file"; return false; }
            if (!std::memcmp(bytes.data() + pos, "fmt ", 4)) {
                if (format || count < 16) { error = "Invalid or duplicate WAV format"; return false; }
                format = bytes.data() + pos + 8;
            } else if (!std::memcmp(bytes.data() + pos, "data", 4)) {
                if (samples) { error = "Duplicate WAV data"; return false; }
                samples = bytes.data() + pos + 8;
                data_size = count;
            }
            pos += 8 + static_cast<std::size_t>(count) + (count & 1U);
            if (pos > bytes.size()) { error = "Missing WAV chunk padding"; return false; }
        }
        if (!format || !samples || !data_size) { error = "Missing WAV format or samples"; return false; }
        const auto channels = U16(format + 2);
        const auto rate = U32(format + 4);
        const auto align = U16(format + 12);
        if (U16(format) != WAVE_FORMAT_PCM || U16(format + 14) != 16 ||
            (channels != 1 && channels != 2) || !rate || rate > 192000 ||
            align != channels * 2 || U32(format + 8) != rate * align || data_size % align) {
            error = "Unsupported or inconsistent PCM WAV format"; return false;
        }
        auto loaded = std::make_shared<PcmClip>();
        loaded->channels = channels;
        loaded->sample_rate = rate;
        loaded->samples.resize(data_size / sizeof(std::int16_t));
        std::memcpy(loaded->samples.data(), samples, data_size);
        clip = std::move(loaded);
        return true;
    } catch (const std::exception& exception) {
        error = std::string("WAV load failed: ") + exception.what();
        return false;
    }
}

struct Win32Player::Impl {
    HWAVEOUT output = nullptr;
    std::shared_ptr<const PcmClip> clip;
    std::array<WAVEHDR, 2> headers{};
    std::size_t count = 0;
    bool paused = false;
    bool device_unavailable = false;
    std::uint64_t resumed_at = 0;
    std::uint64_t played_us = 0;
    std::uint64_t total_frames = 0;
    std::shared_ptr<const std::uint64_t> clock;
    std::uint64_t generation = 0;
    float volume = 1.0f;
    MMRESULT next_open_result = MMSYSERR_NOERROR;

    bool Timed() const noexcept { return Win32Player::UsesNullOutput() || device_unavailable; }

    std::uint64_t Now() const noexcept {
        return clock ? *clock : GetTickCount64() * 1000;
    }

    std::uint64_t TimedPosition() const noexcept {
        const auto us = played_us + (paused ? 0 : Now() - resumed_at);
        const auto frames = (us / 1000000) * clip->sample_rate +
                            (us % 1000000) * clip->sample_rate / 1000000;
        return std::min(total_frames, frames);
    }

    std::uint64_t BufferFrames(const WAVEHDR& header) const noexcept {
        return header.dwBufferLength / (sizeof(std::int16_t) * clip->channels);
    }
};

bool Win32Player::UsesNullOutput() noexcept {
    static const bool enabled = [] {
        wchar_t value[5]{};
        if (GetEnvironmentVariableW(L"DOKODEMO_TEST_AUDIO", value, 5) != 4 ||
            std::wcscmp(value, L"null") != 0) return false;
        std::fputs("DOKODEMO_NULL_PCM_V1\n", stderr);
        return true;
    }();
    return enabled;
}

Win32Player::Win32Player() : impl_(std::make_unique<Impl>()) {}
Win32Player::~Win32Player() { Stop(); }

bool Win32Player::SetNullOpenResult(std::uint32_t result) noexcept {
    if (!UsesNullOutput()) return false;
    impl_->next_open_result = result;
    return true;
}

std::optional<NullQueueSnapshot> Win32Player::InspectNullQueue() const noexcept {
    if (!UsesNullOutput()) return {};
    NullQueueSnapshot state;
    state.generation = impl_->generation;
    if (!impl_->clip) return state;
    state.clip = impl_->clip;
    state.volume = impl_->volume;
    state.paused = impl_->paused;
    state.device_unavailable = impl_->device_unavailable;
    state.elapsed_frames = impl_->TimedPosition();
    state.playing = state.elapsed_frames < impl_->total_frames;
    state.cursor_frame = state.elapsed_frames;
    // Inspect the submitted buffers, including any one-time intro.
    const auto& last = impl_->headers[impl_->count - 1];
    constexpr DWORD loop_flags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
    if ((last.dwFlags & loop_flags) == loop_flags) {
        const auto* samples = reinterpret_cast<const std::int16_t*>(last.lpData);
        const auto begin = static_cast<std::uint64_t>(samples - state.clip->samples.data()) / state.clip->channels;
        const auto length = impl_->BufferFrames(last);
        state.loop = SampleLoop{begin, begin + length};
        if (state.elapsed_frames >= begin + length)
            state.cursor_frame = state.playing ? begin + (state.elapsed_frames - begin) % length : begin + length;
    }
    return state;
}

void Win32Player::Stop() noexcept {
    if (impl_->output) {
        waveOutReset(impl_->output);
        for (std::size_t i = 0; i < impl_->count; ++i) {
            if (impl_->headers[i].dwFlags & WHDR_PREPARED)
                waveOutUnprepareHeader(impl_->output, &impl_->headers[i], sizeof(WAVEHDR));
        }
        waveOutClose(impl_->output);
        impl_->output = nullptr;
    }
    impl_->clip.reset();
    impl_->count = 0;
    impl_->paused = false;
    impl_->clock.reset();
    impl_->played_us = impl_->resumed_at = impl_->total_frames = 0;
    impl_->device_unavailable = false;
    impl_->volume = 1.0f;
    impl_->headers = {};
}

bool Win32Player::Play(std::shared_ptr<const PcmClip> clip,
                       std::optional<SampleLoop> loop, std::string& error) {
    error.clear();
    if (!clip || (clip->channels != 1 && clip->channels != 2) || !clip->sample_rate ||
        clip->sample_rate > 192000 || clip->samples.empty() || clip->samples.size() % clip->channels ||
        clip->samples.size() > std::numeric_limits<DWORD>::max() / sizeof(std::int16_t)) {
        error = "Invalid PCM clip"; return false;
    }
    if (loop && (loop->begin_frame >= loop->end_frame || loop->end_frame > clip->FrameCount())) {
        error = "Loop interval outside PCM clip"; return false;
    }
    Stop();
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = clip->channels;
    format.nSamplesPerSec = clip->sample_rate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = static_cast<WORD>(clip->channels * 2);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    const bool null_output = UsesNullOutput();
    const MMRESULT opened = null_output
        ? std::exchange(impl_->next_open_result, MMSYSERR_NOERROR)
        : waveOutOpen(&impl_->output, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    if (opened != MMSYSERR_NOERROR) {
        impl_->output = nullptr;
        if (!DeviceUnavailable(opened)) return MmResult(opened, "waveOutOpen", error);
        // Keep this voice's timing. The next Play retries the real device.
        impl_->device_unavailable = true;
    }
    impl_->clip = std::move(clip);
    const auto add = [&](std::uint64_t begin, std::uint64_t end, bool repeat) {
        auto& header = impl_->headers[impl_->count++];
        header.lpData = reinterpret_cast<LPSTR>(const_cast<std::int16_t*>(impl_->clip->samples.data() + begin * format.nChannels));
        header.dwBufferLength = static_cast<DWORD>((end - begin) * format.nBlockAlign);
        if (repeat) {
            header.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
            header.dwLoops = std::numeric_limits<DWORD>::max();
        }
    };
    if (loop) {
        if (loop->begin_frame) add(0, loop->begin_frame, false);
        add(loop->begin_frame, loop->end_frame, true);
    } else {
        add(0, impl_->clip->FrameCount(), false);
    }
    if (impl_->Timed()) {
        if (null_output) {
            impl_->clock = ActiveNullClock();
            ++impl_->generation;
        }
        for (std::size_t i = 0; i < impl_->count; ++i) {
            const auto& header = impl_->headers[i];
            const auto repeats = (header.dwFlags & WHDR_BEGINLOOP) ? header.dwLoops : 1u;
            impl_->total_frames += impl_->BufferFrames(header) * repeats;
        }
        impl_->resumed_at = impl_->Now();
        return true;
    }
    // Pause before queuing both buffers so a short intro cannot finish before
    // its loop buffer reaches the device. Resume after the queue is complete.
    if (!MmResult(waveOutPause(impl_->output), "waveOutPause", error)) { Stop(); return false; }
    for (std::size_t i = 0; i < impl_->count; ++i) {
        if (!MmResult(waveOutPrepareHeader(impl_->output, &impl_->headers[i], sizeof(WAVEHDR)), "waveOutPrepareHeader", error) ||
            !MmResult(waveOutWrite(impl_->output, &impl_->headers[i], sizeof(WAVEHDR)), "waveOutWrite", error)) {
            Stop(); return false;
        }
    }
    if (!MmResult(waveOutRestart(impl_->output), "waveOutRestart", error)) { Stop(); return false; }
    return true;
}

bool Win32Player::Pause(std::string& error) {
    error.clear();
    if (impl_->Timed() && impl_->clip) {
        if (!impl_->paused) impl_->played_us += impl_->Now() - impl_->resumed_at;
        impl_->paused = true;
        return true;
    }
    if (!impl_->output) { error = "No active PCM output"; return false; }
    if (!MmResult(waveOutPause(impl_->output), "waveOutPause", error)) return false;
    impl_->paused = true;
    return true;
}

bool Win32Player::Resume(std::string& error) {
    error.clear();
    if (impl_->Timed() && impl_->clip) {
        if (impl_->paused) impl_->resumed_at = impl_->Now();
        impl_->paused = false;
        return true;
    }
    if (!impl_->output) { error = "No active PCM output"; return false; }
    if (!MmResult(waveOutRestart(impl_->output), "waveOutRestart", error)) return false;
    impl_->paused = false;
    return true;
}

bool Win32Player::SetSuspended(bool suspended, std::string& error) {
    if (suspended == IsPaused() || (suspended && !IsPlaying())) return true;
    if (suspended ? Pause(error) : Resume(error)) return true;
    // A lost WinMM handle cannot be carried forward to another lifecycle.
    Stop();
    return false;
}

bool Win32Player::SetVolume(float gain, std::string& error) {
    error.clear();
    if (!impl_->clip) { error = "No active PCM output"; return false; }
    if (!std::isfinite(gain) || gain < 0.0f || gain > 1.0f) { error = "Volume outside 0..1"; return false; }
    if (impl_->Timed()) {
        impl_->volume = gain;
        return true;
    }
    const DWORD level = static_cast<DWORD>(gain * 65535.0f + 0.5f);
    return MmResult(waveOutSetVolume(impl_->output, level | (level << 16)), "waveOutSetVolume", error);
}

bool Win32Player::IsPlaying() const noexcept {
    if (impl_->Timed()) return impl_->clip && impl_->TimedPosition() < impl_->total_frames;
    return impl_->output && impl_->count && !(impl_->headers[impl_->count - 1].dwFlags & WHDR_DONE);
}

bool Win32Player::IsPaused() const noexcept { return impl_->paused; }

bool Win32Player::ElapsedPcmFrames(std::uint32_t& frames, std::string& error) const {
    if (impl_->Timed() && impl_->clip) {
        frames = static_cast<std::uint32_t>(impl_->TimedPosition());
        return true;
    }
    if (!impl_->output) { error = "No active PCM output"; return false; }
    MMTIME position{};
    position.wType = TIME_SAMPLES;
    if (!MmResult(waveOutGetPosition(impl_->output, &position, sizeof(position)), "waveOutGetPosition", error))
        return false;
    if (position.wType == TIME_SAMPLES) frames = position.u.sample;
    else if (position.wType == TIME_BYTES) frames = position.u.cb / (sizeof(std::int16_t) * impl_->clip->channels);
    else if (position.wType == TIME_MS)
        frames = static_cast<std::uint32_t>(std::uint64_t(position.u.ms) * impl_->clip->sample_rate / 1000);
    else { error = "No PCM position available"; return false; }
    return true;
}
std::uint32_t Win32Player::DeviceCount() noexcept { return UsesNullOutput() ? 0 : waveOutGetNumDevs(); }

} // namespace dokodemo::audio
