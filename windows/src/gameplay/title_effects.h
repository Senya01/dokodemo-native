#pragma once

#include "audio_native.h"
#include "room_sound.h"
#include <array>
#include <map>
#include <optional>

namespace dokodemo::gameplay {

class TitleEffects {
public:
    explicit TitleEffects(std::filesystem::path audio_directory);
    bool Play(int sequence);
    void SetVolumeSetting(unsigned setting);
    bool SetSuspended(bool suspended);
    // A verified missing DAK key and a standalone stop both succeed without audio.
    bool Play(const RoomSound& request);
    bool CharacterVoicePlaying() const noexcept { return character_.IsPlaying(); }
    const std::string& Error() const noexcept { return error_; }
private:
    struct Note {
        unsigned rate, level;
        std::vector<std::int16_t> samples;
    };
    struct Port {
        unsigned number, rate, level, first, last;
    };
    struct PortCue {
        unsigned frames, loop_begin;
        std::array<Port,2> ports;
        std::vector<std::int16_t> wave;
    };
    friend struct TitleEffectTests;
    friend struct RoomAudioFrameTests;
    struct Voice {
        std::shared_ptr<const audio::PcmClip> clip;
        bool character = false;
    };
    bool Prepare(const RoomSound& request, Voice& voice);
    bool MixNote(const RoomSound& request, unsigned gain, Voice& voice);
    static constexpr unsigned stop_count = 14;
    using StopRecords = std::array<std::uint8_t,8 * stop_count>;
    using PortStops = std::map<std::array<unsigned,3>, unsigned>;
    PortStops DecodePortStops(const StopRecords& records);
    void LoadPortCues();
    void MixPortCue(unsigned sequence, unsigned gain, Voice& voice);
    std::optional<std::array<PortCue,2>> port_cues_;
    PortStops port_stops_;
    unsigned volume_setting_ = 3;
    bool PlayOneShot(std::shared_ptr<const audio::PcmClip> clip);
    void LoadRoomNotes();
    // nullopt denotes a selected DAK key whose original bank lacks the sequence.
    std::map<std::array<unsigned,3>, std::optional<Note>> room_notes_;
    std::filesystem::path directory_;
    std::array<std::shared_ptr<const audio::PcmClip>, 15> clips_;
    audio::Win32Player character_;
    std::vector<std::unique_ptr<audio::Win32Player>> menu_;
    std::string error_;
};

} // namespace dokodemo::gameplay
