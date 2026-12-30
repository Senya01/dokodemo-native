#pragma once

#include "boot_to_display.h"
#include "title_bgm.h"
#include "title_effects.h"
#include <initializer_list>

namespace dokodemo::gameplay {

inline BootToDisplay::MusicState RoomPlayback(const BootToDisplay& boot, const TitleBgm& music) {
    return {music.Playing(), music.PreparedClip(boot.PendingMusic()) != nullptr};
}

// Submit once after a successful AdvanceTitle. The caller samples
// CharacterVoicePlaying before advancing and handles diagnostics immediately.
// Only a failed title voice request (sequence 3) interrupts the frame.
template<class ReportError>
[[nodiscard]] bool SubmitRoomAudioFrame(BootToDisplay& boot, TitleBgm& music,
                                        TitleEffects& effects, ReportError&& report_error) {
    const int bank = boot.RequestedMusic();
    const int preload = boot.PreloadMusic();
    const auto change = boot.RotatingMusic() ? TitleBgm::Change::rotation : TitleBgm::Change::scene;
    if (preload >= 0 && !music.Prepare(preload)) {
        boot.CancelRotation();
        report_error("Room audio: %s\n", music.Error().c_str());
    }
    const auto settings = boot.Options().values;
    effects.SetVolumeSetting(settings[1]);
    if (!music.SetVolumeSetting(settings[2]))
        report_error("Room BGM gain: %s\n", music.Error().c_str());

    const auto requested = boot.RequestedEffects();
    // The confirm request precedes the panel-transition request.
    for (const int sequence : {4, 0, 1, 2, 3, 5, 6, 7, 8, 9, 10, 11}) {
        if ((requested & (1u << sequence)) && !effects.Play(sequence)) {
            report_error("Title effect %d: %s\n", sequence, effects.Error().c_str());
            if (sequence == 3) return false;
        }
    }
    const auto start_music = [&] {
        if (music.Start(bank, change)) boot.MusicStarted(bank);
        else {
            boot.CancelRotation();
            report_error("Title audio: %s\n", music.Error().c_str());
        }
    };
    // GuiTitle publishes the previous update's bank before polling input.
    // Back on the first carousel poll must fade the newly submitted guide.
    const bool start_before_fade = bank >= 0 && boot.Title().bgm_requested() && boot.Title().bgm_fade_requested();
    if (start_before_fade) start_music();
    if ((boot.Title().bgm_fade_requested() || boot.SceneMusicFade()) && !music.FadeOut(change)) {
        boot.CancelRotation();
        report_error("Title fade: %s\n", music.Error().c_str());
    }
    for (const auto& sound : boot.RoomEffects())
        if (!effects.Play(sound))
            report_error("Room effect %u/%u/%u: %s\n", sound.bank, sound.group,
                         sound.sequence, effects.Error().c_str());
    if (bank >= 0 && !start_before_fade) start_music();
    if (!music.DuckForCharacter(boot.Title().duck_bgm()))
        report_error("Character voice mix: %s\n", music.Error().c_str());
    return true;
}

} // namespace dokodemo::gameplay
