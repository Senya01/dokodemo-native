#include "title_bgm.h"

#include <audio_catalog.h>
#include "startup_runtime_win32.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace dokodemo::gameplay {

namespace {
// BOOT EA388. The packaging step verifies every name against its slot.
constexpr const char* bank_names[] = {
    "BGM_TITLE", "BGM_GUIDE", "BGM_DAYORI", "BGM_BYE", "BGM_ENDING", "BGM_TSUSHIN",
    "asa1", "asa2", "asa3",
    "hiru1", "hiru2", "hiru3", "hiru4", "hiru5", "hiru6",
    "yuu1", "yuu2", "yuu3",
    "yoru1", "yoru2", "yoru3", "yoru4", "yoru5", "yoru6", "yoru7",
};
// Cold BGM setting 3 (BOOT 24A78). 14834 selects entry 3+5 = 105,
// with gain units of 1/128 at 56E74. The voice's step is 4 at 4B0B0.
constexpr std::array<int,5> bgm_gains{0,35,70,105,128};
constexpr int fade_step = 4;

std::uint64_t SourceFrame(std::uint64_t frame, std::uint64_t begin, std::uint64_t end) {
    if (frame < end) return frame;
    return begin == end ? end : begin + (frame - begin) % (end - begin);
}
}

TitleBgm::TitleBgm(StartupCoordinator& startup, std::filesystem::path audio_directory)
    : startup_(startup), directory_(std::move(audio_directory)) {}

const audio::PcmClip* TitleBgm::PreparedClip(int index) const noexcept {
    return index >= 0 && static_cast<size_t>(index) < clips_.size() ? clips_[index].get() : nullptr;
}

bool TitleBgm::Prepare(int index) {
    error_.clear();
    static_assert(std::size(bank_names) == std::tuple_size_v<decltype(clips_)>);
    if (index < 0 || static_cast<size_t>(index) >= clips_.size()) {
        error_ = "Unsupported music bank";
        return false;
    }
    if (clips_[index]) return true;
    int32_t id = -1;
    try {
        const auto* entry = audio::FindOriginalClip(bank_names[index]);
        if (!entry || !entry->frames ||
            (index == 4 ? entry->loop_begin != -1 || entry->loop_end != -1 :
             entry->loop_begin < 0 || entry->loop_end <= entry->loop_begin ||
             static_cast<std::uint64_t>(entry->loop_end) > entry->frames))
            throw std::runtime_error("Invalid music loop");
        const auto& bank = *entry;
        const auto riff_path = directory_ / (std::string(bank.id) + ".at3");
        std::ifstream in(riff_path, std::ios::binary | std::ios::ate);
        const auto bytes = in.tellg();
        if (bytes <= 0 || bytes > UINT32_MAX) throw std::runtime_error("Invalid or absent ATRAC3 input");
        std::vector<uint8_t> riff(static_cast<size_t>(bytes));
        in.seekg(0);
        if (!in.read(reinterpret_cast<char*>(riff.data()), bytes))
            throw std::runtime_error("Cannot read ATRAC3 input");
        auto decoded = std::make_shared<audio::PcmClip>();
        decoded->sample_rate = bank.rate;
        decoded->channels = bank.channels;
        decoded->samples.reserve(static_cast<size_t>(bank.frames * bank.channels));
        id = startup_.OpenAtrac(static_cast<uint32_t>(audio::AtracCodec::Atrac3), std::move(riff));
        if (id < 0) throw std::runtime_error("Cannot open ATRAC3 stream");
        audio::AtracPcmFrame packet;
        do {
            if (!startup_.DecodeAtrac(id, packet) || packet.sample_rate != bank.rate ||
                packet.channels != bank.channels || packet.samples.empty() ||
                packet.samples.size() % bank.channels ||
                packet.samples.size() / bank.channels > bank.frames - decoded->FrameCount())
                throw std::runtime_error("Invalid ATRAC3 packet");
            decoded->samples.insert(decoded->samples.end(), packet.samples.begin(), packet.samples.end());
        } while (!packet.end);
        if (decoded->FrameCount() != bank.frames)
            throw std::runtime_error("Incomplete ATRAC3 stream");
        const bool released = startup_.ReleaseAtrac(id);
        id = -1;
        if (!released) throw std::runtime_error("Cannot release ATRAC3 stream");
        clips_[index] = std::move(decoded);
        return true;
    } catch (const std::exception& e) {
        if (id >= 0) startup_.ReleaseAtrac(id);
        error_ = std::string(bank_names[index]) + ": " + e.what();
        return false;
    }
}

// The same PCM program feeds WinMM and the headless queue. A loop has
// a once-only lead-in and a complete repeated cycle. For a finite track
// the only legal tail is the unplayed remainder of the source.
TitleBgm::Stream TitleBgm::Render(int index, std::uint64_t position,
                                  bool duck, Envelope envelope) const {
    const auto& source = *clips_[index];
    const auto& bank = *audio::FindOriginalClip(bank_names[index]);
    const bool looping = bank.loop_begin >= 0;
    const auto end = looping ? static_cast<std::uint64_t>(bank.loop_end) : source.FrameCount();
    const auto begin = looping ? static_cast<std::uint64_t>(bank.loop_begin) : end;
    const auto first = SourceFrame(position, begin, end);
    if (first == end) return {};

    // 4B350 halves the music during character SE. 4B374 restores it
    // four units per 1001/30000 second update. 4B714 fades to silence.
    const std::uint64_t tick = std::uint64_t(source.sample_rate) * 1001;
    const int level = duck ? gain_ / 2 : gain_;
    // At 4A7D4 the outgoing voice uses -2 until its actual end.
    // 4C3A0 restores the usual step for the new voice. 4AE90 submits
    // the configured level before the first +4 control update at 4B690.
    const bool incoming = envelope == Envelope::rotation_in;
    const bool fading = envelope == Envelope::fade || envelope == Envelope::rotation_out;
    const int step = envelope == Envelope::rotation_out ? 2 : fade_step;
    const int initial = incoming ? 0 : envelope == Envelope::recover ? gain_ / 2 : level;
    const int target = fading ? 0 : level;
    const auto steps = (std::abs(target - initial) + step - 1) / step;
    const auto ramp = (tick * steps + 29999) / 30000;
    std::uint64_t frames = end - first;
    Stream stream;
    stream.first = first;
    if (fading) {
        frames = looping ? ramp : std::min(frames, ramp);
    } else if (looping) {
        const auto intro = std::max(ramp, first < begin ? begin - first : std::uint64_t(0));
        frames = intro + end - begin;
        stream.loop = audio::SampleLoop{intro, frames};
    }
    if (!frames) return {};

    auto clip = std::make_shared<audio::PcmClip>();
    clip->sample_rate = source.sample_rate;
    clip->channels = source.channels;
    clip->samples.resize(static_cast<size_t>(frames * clip->channels));
    for (std::uint64_t i = 0; i < frames; ++i) {
        auto src = SourceFrame(first + i, begin, end);
        int gain = target;
        if (i < ramp) {
            const int delta = step * static_cast<int>(i * 30000 / tick);
            if (!incoming || delta)
                gain = initial < target ? std::min(target, initial + delta) : std::max(target, initial - delta);
        }
        for (unsigned ch = 0; ch < clip->channels; ++ch)
            clip->samples[i * clip->channels + ch] =
                static_cast<std::int16_t>(source.samples[src * clip->channels + ch] * gain / 128);
    }
    stream.clip = std::move(clip);
    return stream;
}

bool TitleBgm::Submit(Stream stream) {
    if (!stream.clip) { Stop(); return true; }
    if (!player_.Play(std::move(stream.clip), stream.loop, error_) ||
        (suspended_ && !player_.SetSuspended(true, error_))) {
        Stop();
        return false;
    }
    start_frame_ = stream.first;
    return true;
}

bool TitleBgm::SetSuspended(bool suspended) {
    if (!player_.SetSuspended(suspended, error_)) return false;
    suspended_ = suspended;
    return true;
}

bool TitleBgm::Start(int index, Change change) try {
    if (!Prepare(index)) return false;
    if (playing_bank_ == index && Playing()) return true;
    const auto mode = change == Change::rotation ? Envelope::rotation_in : Envelope::steady;
    if (!Submit(Render(index, 0, false, mode))) return false;
    playing_bank_ = index;
    ducked_ = false;
    return true;
} catch (const std::exception& e) {
    error_ = e.what();
    return false;
}

bool TitleBgm::FadeOut(Change change) try {
    if (playing_bank_ < 0 || !Playing()) return true;
    if (!player_.Pause(error_)) return false;
    std::uint32_t position = 0;
    if (!player_.ElapsedPcmFrames(position, error_)) { Stop(); return false; }
    const auto mode = change == Change::rotation ? Envelope::rotation_out : Envelope::fade;
    auto tail = Render(playing_bank_, start_frame_ + position, ducked_, mode);
    playing_bank_ = -1;
    return Submit(std::move(tail));
} catch (const std::exception& e) {
    Stop();
    error_ = e.what();
    return false;
}

bool TitleBgm::SetVolumeSetting(unsigned setting) {
    if (setting >= bgm_gains.size()) { error_ = "Invalid BGM setting"; return false; }
    if (gain_ == bgm_gains[setting]) return true;
    gain_ = bgm_gains[setting];
    return RefreshGain(ducked_, false);
}

bool TitleBgm::DuckForCharacter(bool active) {
    if (active == ducked_) return true;
    return RefreshGain(active, !active);
}

bool TitleBgm::RefreshGain(bool active, bool ramp) try {
    if (playing_bank_ < 0 || !Playing()) return true;
    if (!player_.Pause(error_)) return false;
    std::uint32_t elapsed = 0;
    if (!player_.ElapsedPcmFrames(elapsed, error_)) { Stop(); return false; }
    if (!Submit(Render(playing_bank_, start_frame_ + elapsed, active,
                       ramp ? Envelope::recover : Envelope::steady))) return false;
    ducked_ = active;
    return true;
} catch (const std::exception& e) {
    Stop();
    error_ = e.what();
    return false;
}

void TitleBgm::Stop() noexcept {
    player_.Stop();
    playing_bank_ = -1;
    ducked_ = false;
    start_frame_ = 0;
}

} // namespace dokodemo::gameplay
