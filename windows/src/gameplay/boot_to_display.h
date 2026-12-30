#pragma once

#include "display.h"
#include "first_frame.h"
#include "gui_title_state.h"
#include "title_renderer.h"
#include "pokepi_models.h"
#include "nickname_owner.h"
#include "profile_adoption.h"
#include "profile_date.h"
#include "profile_fields.h"
#include "post_profile.h"
#include "room_activity_phase.h"
#include "room_conversation_flow.h"
#include "room_sound.h"
#include "room_music.h"
#include "retail_save_slot.h"
#include "recovered/package_storage_native.h"
#include "recovered/rng_native.h"
#include <array>
#include <filesystem>
#include <fstream>
#include <functional>
#include <utility>

namespace dokodemo::gameplay {

// Single worker owner. An initialized scanout can exist before the game has
// drawn anything. Only the caller that actually renders a scene may publish it.
class BootToDisplay {
public:
    using SpaceQuery = std::function<std::uintmax_t(const std::filesystem::path&)>;
    BootToDisplay() = default;
    explicit BootToDisplay(SpaceQuery query) : space_query_(std::move(query)) {}
    BootToDisplay(const BootToDisplay&) = delete;
    BootToDisplay& operator=(const BootToDisplay&) = delete;
    bool Initialize();
    bool InitializeClock(const std::array<std::uint8_t,16>& date, std::uint32_t seconds);
    bool MountDataArchive(const std::filesystem::path& path);
    bool ReadMember(const std::string& name, std::vector<std::uint8_t>& bytes);
    bool ReadScriptMember(const std::string& name, std::vector<std::uint8_t>& bytes);
    bool PrepareTitle();
    struct MusicState { bool playing, prepared; };
    bool AdvanceTitle(std::uint32_t buttons = 0, bool character_voice_playing = false,
                      MusicState music = {});
    int PendingMusic() const { return music_timer_.NextBank(); }
    void MusicStarted(int bank);
    void CancelRotation() { music_timer_.Clear(); rotation_ = MusicCue::none; }
    bool RotatingMusic() const { return rotation_ != MusicCue::none; }
    void BindMeetingOpener(OpenRoomMeeting open) { open_meeting_=std::move(open); }
    int RequestedMusic() const {
        if (rotation_ == MusicCue::start) return PendingMusic();
        return room_request_ ? view_bank_ : title_.bgm_bank();
    }
    int PreloadMusic() const {
        if (rotation_ == MusicCue::preload) return PendingMusic();
        return room_preload_ ? view_bank_ : -1;
    }
    unsigned RequestedEffects() const { return title_.se_mask() | editor_sounds_; }
    const std::vector<RoomSound>& RoomEffects() const { return next_scene_.requested_effects(); }
    RoomActivitySnapshot RoomActivity() const { return next_scene_.activity_snapshot(); }
    std::shared_ptr<const RoomScriptVisits> TraceCurrentScript(unsigned actor) {
        return next_scene_.TraceCurrentScript(actor);
    }
    RoomConversationSnapshot RoomConversation() const { return next_scene_.conversation_snapshot(); }
    const std::vector<RoomDepartureEvent>& DepartureEvents() const { return next_scene_.departure_events(); }
    bool SceneMusicFade() const { return room_fade_ || rotation_ == MusicCue::fade; }
    RoomTeachingSnapshot RoomTeaching() const { return next_scene_.teaching_snapshot(); }
    RoomOptionsSnapshot Options() const {
        return next_scene_ready_ ? next_scene_.options_snapshot() : title_options_;
    }
    RoomInventorySnapshot RoomBag() const { return next_scene_.inventory_snapshot(); }
    RoomNotebookSnapshot Notebook() const { return next_scene_.notebook_snapshot(); }
    void SetUpdateCalendar(const std::array<std::uint32_t,7>& calendar, std::uint32_t fraction_us = 0) {
        calendar_ = calendar;
        fraction_us_ = fraction_us;
    }
    const GuiTitleState& Title() const { return title_; }
    // The title and local visitor display the same phone keypad. Only
    // the visible editor receives Windows text and starts a repeat session.
    bool EditingProfileText() const {
        return next_scene_ready_ ? next_scene_.EditingVisitorPhone() : nickname_.editing();
    }
    bool CommitNickname(std::string_view cp932) {
        return next_scene_ready_ ? next_scene_.CommitVisitorPhone(cp932) : nickname_.AppendCommitted(cp932);
    }
    bool BackspaceNickname() {
        return next_scene_ready_ ? next_scene_.BackspaceVisitorPhone() : nickname_.EraseLast();
    }
    unsigned TitleFrame() const { return title_frame_; }
    bool Ready() const { return bool(vram_); }
    std::uint32_t FrontierPc() const { return frontier_; }
    const char* SaveReadBoundary() const { return slot_error_.empty() ? nullptr : slot_error_.c_str(); }
    const Display& Screen() const { return display_; }
    std::size_t DrawOffset() const { return draw_offset_; }
    bool ClearQueued() const { return clear_queued_; }
    const std::array<std::uint32_t,7>& Calendar() const { return calendar_; }
    const recovered::RngNativeOwner& Rng() const { return rng_; }

private:
    bool ReadArchiveMember(const std::string& name,std::vector<std::uint8_t>& bytes,std::uint64_t limit);
    bool UpdateProfile(std::uint32_t buttons);
    bool DrawTitleScene();
    bool DrawPrompt();
    bool DrawPanel(bool foreground);
    void DrawField(unsigned field, int x, int y);
    struct ReleaseAligned { void operator()(std::uint8_t* p) const noexcept; };
    struct Arena {
        std::uint8_t* data;
        std::size_t size, used;
        std::uint8_t* Allocate(std::size_t bytes);
    };
    std::array<std::unique_ptr<std::uint8_t,ReleaseAligned>,3> storage_;
    Arena global_{};
    std::array<Arena*,2> children_{};
    Arena* default_child_ = nullptr;
    int sampling_mode_ = -1, sampling_cycle_ = -1;
    std::uint32_t frontier_ = 0x1004;
    void ClearTitleText();
    void RestoreTitleFields(const AcceptedProfile& profile);
    bool LoadSavedRoomRequest(bool title_query);
    std::uintmax_t AvailableSaveBytes() const;
    SpaceQuery space_query_;
    std::optional<RetailUtilityContents> saved_room_;
    RoomOptionsSnapshot title_options_;
    std::string slot_error_;
    Display display_;
    std::shared_ptr<std::vector<std::uint8_t>> vram_;
    std::size_t draw_offset_ = 0;
    bool clear_queued_ = false;
    std::array<std::uint32_t,7> calendar_{};
    recovered::RngNativeOwner rng_;
    std::array<std::uint8_t,192> package_requests_{};
    std::array<std::uint8_t,160> package_status_{};
    std::ifstream archive_;
    recovered::BpDirectory directory_;
    std::filesystem::path assets_;
    recovered::PackageView common_font_;
    StartupLogos logos_;
    GuiTitleState title_;
    TitleRenderer title_renderer_;
    PokepiModels actors_;
    NicknameEditor nickname_;
    enum class Editor { none, nickname, player, date, phone, confirmation, slot_prompt };
    Editor editor_ = Editor::none;
    unsigned editor_sounds_ = 0;
    ProfileText chosen_nickname_, player_name_, phone_;
    std::optional<unsigned> nickname_actor_;
    ProfileDateEditor date_editor_;
    ProfileConfirmation confirmation_;
    std::vector<std::string> replacement_prompt_, clock_prompt_, space_prompt_;
    std::optional<AcceptedProfile> profile_;
    PostProfile next_scene_;
    OpenRoomMeeting open_meeting_;
    bool next_scene_ready_ = false;
    using MusicCue = RoomMusicTimer::Cue;
    RoomMusicTimer music_timer_;
    MusicCue rotation_ = MusicCue::none;
    std::uint64_t MusicTime() const;
    std::uint32_t fraction_us_ = 0;
    int room_bank_ = -1;
    int view_bank_ = -1;
    bool room_request_ = false, room_preload_ = false, room_fade_ = false;
    bool title_ready_ = false;
    unsigned title_frame_ = 0;
};

} // namespace dokodemo::gameplay
