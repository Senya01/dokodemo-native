#pragma once

#include "audio_native.h"
#include <array>
#include <filesystem>

namespace dokodemo {
class StartupCoordinator;
}

namespace dokodemo::gameplay {

// Each BOOT music bank has one wave. The ending plays only once.
// Preparation is silent; the current scene's music event starts playback.
class TitleBgm {
public:
    TitleBgm(StartupCoordinator& startup, std::filesystem::path audio_directory);
    bool Prepare(int bank_index = 0);
    enum class Change { scene, rotation };
    bool Start(int bank_index, Change change = Change::scene);
    bool SetVolumeSetting(unsigned setting);
    bool FadeOut(Change change = Change::scene);
    bool DuckForCharacter(bool active);
    bool SetSuspended(bool suspended);
    void Stop() noexcept;
    const std::string& Error() const noexcept { return error_; }
    const audio::PcmClip* PreparedClip(int bank_index = 0) const noexcept;
    bool Playing() const noexcept { return player_.IsPlaying(); }

private:
    friend struct TitleMusicTests;
    friend struct RoomAudioFrameTests;
    enum class Envelope { steady, recover, fade, rotation_in, rotation_out };
    struct Stream {
        std::shared_ptr<const audio::PcmClip> clip;
        std::optional<audio::SampleLoop> loop;
        std::uint64_t first = 0;
    };
    Stream Render(int index, std::uint64_t position, bool duck, Envelope envelope) const;
    bool Submit(Stream stream);
    StartupCoordinator& startup_;
    std::filesystem::path directory_;
    std::array<std::shared_ptr<const audio::PcmClip>, 25> clips_;
    bool RefreshGain(bool duck, bool ramp);
    int gain_ = 105; // 14834, BGM setting 3
    int playing_bank_ = -1;
    std::uint64_t start_frame_ = 0;
    bool ducked_ = false;
    bool suspended_ = false;
    audio::Win32Player player_;
    std::string error_;
};

} // namespace dokodemo::gameplay
