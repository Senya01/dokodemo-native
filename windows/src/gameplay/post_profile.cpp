#include "post_profile.h"
#include "room_motion_effects.h"
#include "cold_room_actor.h"
#include "post_profile_mesh.h"
#include "profile_adoption.h"
#include "retail_save_profile.h"
#include "retail_save_slot.h"
#include "retail_slot_files.h"
#include "room_save_owners.h"
#include "room_scene_models.h"
#include "room_shadows.h"
#include "pokepi_raster.h"
#include "room_credits.h"
#include "room_scene_rows.h"
#include "room_calendar_items.h"
#include "room_activity_event.h"
#include "room_input_gate.h"
#include "room_answer_renderer.h"
#include "room_word_entry.h"
#include "room_menu.h"
#include "room_friends.h"
#include "room_card_view.h"
#include "room_friends_banner.h"
#include "room_gift_roulette.h"
#include "room_record_exchange.h"
#include "room_shiritori.h"
#include "room_shiritori_board.h"
#include "roof_scene.h"
#include "roof_signs.h"
#include "room_music.h"
#include "room_solar_time.h"
#include "room_options.h"
#include "room_options_renderer.h"
#include "room_notebook.h"
#include "room_notebook_renderer.h"
#include "room_notebook_extra.h"
#include "room_notebook_diary.h"
#include "room_memories.h"
#include "room_memories_renderer.h"
#include "room_conversation_flow.h"
#include "room_activity_phase.h"
#include "room_activity_selector.h"
#include "room_inventory.h"
#include "room_inventory_renderer.h"
#include "room_talk_renderer.h"
#include "room_talk_state.h"
#include "nickname_owner.h"
#include "recovered/rng_native.h"
#include "recovered/game_primitives.h"
#include "recovered/calendar_native.h"
#include <optional>
#include "radial_wipe.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>
#include <fstream>
#include <stdexcept>
#include <type_traits>

namespace dokodemo::gameplay {
namespace {
using Matrix = std::array<float, 16>;
constexpr Matrix identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
constexpr std::size_t pixels = 512 * 272;

unsigned FriendsArgument(int menu_result) {
    // BOOT D9874 dispatches the same four arguments for each script.
    constexpr std::array<unsigned,4> arguments{2,7,8,9};
    return arguments.at(menu_result-8);
}

// The four catalog selectors have the same ordering and draw limits. Their
// procedure addresses and word predicates belong to their own scripts.
struct NamedSelector {
    unsigned entry, catalog, queue, month;
    unsigned first_filter, next_filter, reading_filter;
    unsigned reading_question, rumor;
};
constexpr std::array<NamedSelector,4> named_selectors{{
    {0x67d3a,0x665de,0x2574,0x67bce, 0x2bec,0x2bfb,0x29e5, 0x4cf9,0x5c190},
    {0x63c63,0x625a4,0x2589,0x63af7, 0x2886,0x2895,0x2645, 0x4d44,0x6248e},
    {0x67e73,0x65935,0x2589,0x67d07, 0x2815,0x2824,0x2522, 0x4c55,0x65823},
    {0x67c6c,0x664ab,0x2589,0x67b00, 0x29fb,0x2a0a,0x25c1, 0x4c17,0x66399},
}};

enum class NoticePosition { center, below_card, above_gift };

void DrawRoomNotice(const recovered::PackageView& font, std::vector<std::uint8_t>& vram,
                    std::size_t offset, const std::array<std::string_view,3>& lines,
                    NoticePosition position=NoticePosition::center) {
    // At 480x272 the card speaker faces the camera in the centre. The
    // gift speaker stands in the lower right, below the waiting panel.
    const bool card=position==NoticePosition::below_card;
    const int top=card ? 204 : position==NoticePosition::above_gift ? 16 : 100;
    int half_width = 0;
    for (auto line : lines)
        half_width = std::max(half_width, int(std::ceil(MeasureUiText(line,font) / 2.f)));
    half_width = std::min(240, half_width + 12);
    for (int y=top; y<top+(card?64:73); ++y) {
        for (int x=240-half_width; x<240+half_width; ++x) {
            const auto p=offset + 4*(512*y+x);
            vram[p]=28; vram[p+1]=34; vram[p+2]=44; vram[p+3]=255;
        }
    }
    int y=top+(card?3:6);
    for (auto line : lines) {
        const int left=240-int(MeasureUiText(line,font)/2.f);
        DrawUiText(line,left,y,font,vram,offset,{255,255,255});
        y+=card?19:21;
    }
}

// A visiting card normally carries only the chosen phone policy and
// addressed question. Story review is local and never opens a channel.
struct StoryReview {
    std::optional<RoomTalkState::CardStory> picked;
    bool attempted=false,open=false,displayed=false,choice=false,include=false;

    bool Update(std::uint32_t edges,const RoomTalkState& talk,recovered::RngNativeOwner* rng) {
        if(!open) {
            if((edges&0x4000) || !(edges&0x10) || !talk.HasCardStory()) return false;
            if(!attempted) {
                if(!rng) throw std::logic_error("Missing story selection random source");
                picked=talk.PreviewCardStory(*rng);
                attempted=true;
            }
            open=true;
            displayed=false;
            choice=include;
            return true;
        }
        if(edges&0x4000) {
            open=false;
            include=false;
        } else if(edges&0xa0) {
            if(displayed && (edges&0xa0)!=0xa0) {
                choice=!choice;
                displayed=false;
            }
        } else if(edges&0x2000) {
            if(!picked || displayed) {
                include=picked && choice && talk.MatchesCardStory(*picked);
                open=false;
            }
        }
        return true;
    }

    void Draw(const recovered::PackageView& font,std::vector<std::uint8_t>& vram,std::size_t offset) {
        if(!picked) {
            DrawRoomNotice(font,vram,offset,{"No story selected","Your card will not include a story.","Back [Enter]"});
            return;
        }
        std::array<std::string_view,4> lines{};
        std::string_view remaining=picked->text;
        for(auto& line:lines) {
            std::size_t bytes=0;
            for(int i=0;i<16 && bytes<remaining.size();++i) {
                recovered::Glyph glyph{};
                if(!recovered::read_glyph(reinterpret_cast<const std::uint8_t*>(remaining.data()+bytes),
                        remaining.size()-bytes,glyph) || !glyph.consumed) break;
                bytes+=glyph.consumed;
            }
            line=remaining.substr(0,bytes);
            if(MeasureUiText(line,font)>424) break;
            remaining.remove_prefix(bytes);
        }
        if(!remaining.empty()) {
            // Never enable consent for a partial preview.
            picked.reset();
            include=displayed=false;
            DrawRoomNotice(font,vram,offset,{"Story unavailable","Your card will not include a story.","Back [Enter]"});
            return;
        }
        for(int y=36;y<236;++y) for(int x=16;x<464;++x) {
            const auto p=offset+4*(512*y+x);
            vram[p]=28; vram[p+1]=34; vram[p+2]=44; vram[p+3]=255;
        }
        auto draw=[&](std::string_view line,int y) {
            DrawUiText(line,240-int(MeasureUiText(line,font)/2.f),y,font,vram,offset,{255,255,255});
        };
        draw("Include this story on your card?",48);
        for(unsigned i=0;i<lines.size();++i) if(!lines[i].empty()) draw(lines[i],79+22*i);
        draw(choice?"No     [Yes]":"[No]     Yes",178);
        draw("Left/Right   Set [Enter]   Skip [Esc]",205);
        displayed=true;
    }
};

unsigned Bcd(unsigned n) { return (n / 10) * 16 + n % 10; }

int SignedTimeOperand(std::uint32_t minute) {
    const int payload = int(minute & 0x0fffffffu);
    return payload & 0x08000000 ? payload - 0x10000000 : payload;
}

unsigned Half(const unsigned char *p) { return p[0] + 256u * p[1]; }

std::vector<unsigned> RoomDecorations(const std::filesystem::path &dir, unsigned month, unsigned day) {
    std::ifstream stream(dir / "season-dates.bin", std::ios::binary);
    if (!stream)
        throw std::runtime_error("Missing room decoration calendar");
    const unsigned date = Bcd(month) * 256 + Bcd(day);
    std::vector<unsigned> chosen;
    unsigned char row[6]{};
    while (stream.read(reinterpret_cast<char *>(row), sizeof(row))) {
        const unsigned resource = Half(row), start = Half(row + 2), end = Half(row + 4);
        if (resource < 170 || resource > 195 || start > end)
            throw std::runtime_error("Invalid room decoration record");
        if (date >= start && date <= end && std::find(chosen.begin(), chosen.end(), resource) == chosen.end())
            chosen.push_back(resource);
    }
    if (!stream.eof() || stream.gcount() != 0 || chosen.empty())
        throw std::runtime_error("Truncated or empty room decoration table");
    return chosen;
}

std::string DecorationName(unsigned id) {
    if (id == 170)
        return "wallpaper0";
    if (id == 171)
        return "carpet0";
    std::string season = std::to_string(id - 171);
    return "season" + (season.size() < 2 ? std::string("0") : std::string()) + season;
}

Matrix RoomCamera(float x, float z, float fov, float distance=4400.f) {
    // BOOT 7E28 / 80E4 / 8140. Source world uses Z up and the camera
    // looks toward positive Y. These are projection * view in column order.
    const float fy = 1.f / std::tan(fov * 3.14159265358979323846f / 360.f);
    const float fx = fy * 272.f / 480.f;
    const float near_z = 100.f, far_z = 10400.f;
    const float z_scale = (far_z + near_z) / (far_z - near_z);
    const float z_shift = -2.f * far_z * near_z / (far_z - near_z);
    return {fx, 0, 0, 0, 0, 0, z_scale, 1, 0, fy, 0, 0, -x * fx, -z * fy, distance * z_scale + z_shift, distance};
}
struct RoomCameraState {
    float x = 0, z = 980, fov = 30;
    float from_x = 0, from_z = 0, from_fov = 0, target_fov = 0, ratio = 0;
    enum class Mode { wide, approaching, close, retreating, following };
    Mode mode = Mode::wide;
    float wide_target_x = 0;
    bool paired = false;
    // CT2871/2925/2585/246B/2501 is independent of GAME44's dialogue view.
    bool follow = false, first_sample = false;
    unsigned room_motion = 0;

    void SetFollow(bool active) {
        if (active == follow) return; // NEKO 206D, ROBO 206E, others 2083.
        follow = active;
        // GAME80 at 1D328 calls 8794 or 87C0. Both restart tracking at
        // full weight (8110). The actor target is 600 high (94DC).
        first_sample = true;
        paired = false;
        mode = active ? Mode::following : Mode::wide;
        fov = active ? 18.f : 30.f;
        z = active ? 600.f : 980.f;
    }

    static float HorizontalTarget(float position, bool away, float padding) {
        // 82A8 and 8650 select DATA+D30, D38 or D40.
        if (away) return std::clamp(position,-2500.f-padding,2500.f+padding);
        if (position>3700.f) return std::clamp(position,3700.f-padding,4500.f+padding);
        return std::clamp(position,-950.f-padding,950.f+padding);
    }

    static float FovForY(float y) {
        // 79D8 chooses between the four entries of this actor's PH1 curve.
        // The five cold-room actor entries all point to the same table.
        constexpr float depths[]{-1000, 0, 2000, 3000}, fields[]{23, 18, 13, 11};
        if (y <= depths[0])
            return fields[0];
        if (y >= depths[3])
            return fields[3];
        float key = std::nearbyint(10.f * y) * .1f;
        for (unsigned i = 0; i < 3; ++i)
            if (key >= depths[i] && key < depths[i + 1]) {
                const auto t = std::clamp((y - depths[i]) / (depths[i + 1] - depths[i]), 0.f, 1.f);
                return (1.f - t) * fields[i] + t * fields[i + 1];
            }
        return 30.f;
    }

    void Move(const std::array<float, 2> &point, bool request, bool return_wide,
              bool pair_request, bool away) {
        const bool snap = first_sample;
        first_sample = false;
        if (return_wide && (mode == Mode::approaching || mode == Mode::close)) {
            // 2989 calls 206D(0,false). Clear only the script toggle so
            // GAME44(0) can finish its normal animated return.
            follow = false;
            // 234F8 -> 7844 records the current pose and samples the
            // wide horizontal clamp once before reversing the interpolation.
            from_fov = fov;
            from_x = x;
            from_z = z;
            // 78B8 uses the same scene limits as the moving wide view.
            wide_target_x = HorizontalTarget(x, away, 0.f);
            ratio = 1.f;
            mode = Mode::retreating;
        }
        if (pair_request || (request && (mode == Mode::wide || mode == Mode::following))) {
            // GAME44(1) -> 2352C -> 7844 captures the existing wide camera.
            from_x = x;
            from_z = z;
            from_fov = fov;
            paired=pair_request;
            // GAME44(2) -> 23544 sets +B3 and restarts the interpolation.
            // 7B1C reads two depth keys at DATA+D20 for a shared view.
            target_fov = paired ? 28.f-6.f*std::clamp(point[1]/1200.f,0.f,1.f) : FovForY(point[1]);
            ratio = 0;
            mode = Mode::approaching;
        }
        // The five companions have the same -400 entry at D30E4. Both
        // 8034 (zoom) and 809C (tracking) read it via 82F4 for GAME44(2).
        const float subject_x = paired ? point[0] - 400.f : point[0];
        if (mode == Mode::following) {
            // 86B4..8740 uses abs, sqrt and floor to expand the bounds
            // by the difference in half-angle roots, in tenths of a unit.
            constexpr float pi = 3.14159265358979323846f;
            const float padding = .1f*std::floor(10.f*(4400.f*std::sqrt(pi/12.f) -
                                                        4400.f*std::sqrt(fov*pi/180.f*.5f)));
            const float target = HorizontalTarget(point[0],away,padding);
            x = std::floor(snap ? target : .95f*x + .05f*target); // 8578..8624
        } else if (mode == Mode::wide) {
            // 80F0 -> 7CB8 -> 7C3C selects the scene limits on every
            // update, including the ones after the first full-weight sample.
            const float target = HorizontalTarget(point[0], away, 0.f);
            x = std::floor(snap ? target : .95f*x + .05f*target);
        } else if (mode == Mode::approaching) {
            // 7FCC samples 4308 with zero endpoint tangents, then advances
            // by 1/(D98D0 * (60 / source tick scalar 2)).
            const float s = ratio * ratio * (3.f - 2.f * ratio);
            fov = (1.f - s) * from_fov + s * target_fov;
            x = (1.f - s) * from_x + s * subject_x;
            z = (1.f - s) * from_z + s * 600.f;
            ratio += 1.f / ((2.f / 3.f) * 30.f);
            if (ratio > 1.f) {
                ratio = 1.f;
                if (fov <= target_fov)
                    mode = Mode::close;
            }
        } else if (mode == Mode::retreating) {
            const float s = ratio * ratio * (3.f - 2.f * ratio);
            fov = (1.f - s) * 30.f + s * from_fov;
            x = (1.f - s) * wide_target_x + s * from_x;
            z = (1.f - s) * 980.f + s * from_z;
            ratio -= 1.f / (.833333373f * 30.f);
            if (ratio < 0.f) {
                ratio = 0;
                if (fov >= 30.f)
                    mode = Mode::wide;
            }
        } else {
            // 808C -> 53E0C floors both held views. Rounding to nearest
            // can leave the pair ten units off centre indefinitely.
            x = std::floor(.95f * x + .05f * subject_x);
        }
    }
};

} // namespace

struct PostProfile::Data {
    RoomMesh background;
    std::shared_ptr<RoomMesh::BackgroundCache> background_cache;
    std::vector<RoomMesh> decorations;
    ColdRoomActor actor;
    std::optional<ColdRoomActor> secondary_actor;
    // The local presentation has its own placement and motion. Preserve
    // the room actor's running command, including a partially played loop.
    std::optional<ColdRoomActor> suspended_actor;
    void BeginMeetingStage();
    void EndMeetingStage();
    bool secondary_visible = false;
    bool scheduled_camera_held = false;
    RoomMotionEffects motion_effects;
    unsigned season = 0;
    RoomObjectMotions room_objects;
    std::uint32_t light_time = 0, lamp_time = 0;
    bool music = false;
    RoofScene roof;
    DestinationSigns signs;
    OutingScene destination;
    unsigned scene = 0;
    unsigned SceneResource() const { return scene==12 ? roof.resource() : scene ? destination.resource() : 0; }
    const RoomMesh& SceneBackground() const {
        if (scene==12) return roof.Background();
        return scene ? destination.Background() : background;
    }
    std::optional<unsigned> pending_scene;
    std::optional<int> scene_music;
    bool fade_music = false;
    enum class TravelCover { inactive, closing, closed, opening };
    TravelCover travel_cover = TravelCover::inactive;
    bool departure_wide = false, report_view = false, report_control = false;
    unsigned descriptor_serial = 0;
    bool caller_parked = false;
    std::optional<unsigned> last_travel_command;
    std::vector<RoomDepartureEvent> departure_events;
    using EventValues = std::initializer_list<std::pair<const char*,int>>;
    void DepartureEvent(const char* name, EventValues values) {
        departure_events.push_back({conversation.snapshot().serial,name,values});
    }
    static unsigned CalendarMinute(const RetailSaveProfile::Calendar& calendar) {
        const auto record=recovered::CalendarRecord689B8(
            {int(calendar[6]),int(calendar[5]),int(calendar[4]),int(calendar[3]),int(calendar[2])});
        return recovered::CalendarScalar7C660(record);
    }
    unsigned CurrentMinute() const { return CalendarMinute(clock); }
    void RecordMenuDestination(const char* event, bool record_deadline = false) {
        if (!scene) return;
        const auto place = talk.contact_location();
        DepartureEvent(event, {{"scene",int(scene)},{"index",int(place.descriptor_id)},
                               {"kind",int(place.kind)},{"resource",int(SceneResource())}});
        if (const auto deadline = talk.outing_return_deadline(); record_deadline && deadline) {
            departure_events.back().values.emplace_back("minute",int(CurrentMinute()));
            departure_events.back().values.emplace_back("deadline",int(*deadline));
        }
        departure_events.back().text = talk.current_outing_names();
    }
    void HandleTravel(unsigned period, recovered::RngNativeOwner& rng);
    void AdvanceRoomActivity(uint32_t minute, unsigned period, recovered::RngNativeOwner& rng);
    void DrawMotionEffects(const std::array<float,16>& view, std::vector<std::uint8_t>& vram,
                           std::size_t offset);
    void AdvanceTravelCover(std::vector<std::uint8_t>& vram, std::size_t offset);
    void AdvanceFarewell();
    void LoadScheduledCompanion();
    void StartRoomEvent();
    bool StageDiary(const std::vector<RoomTalkState::ScheduledDiary>& requests, recovered::RngNativeOwner& rng,
                    const char* event);
    RoomMessages::DiaryContext DiaryInputs(recovered::RngNativeOwner& rng);
    void StageCalendarDiary(std::uint32_t minute, recovered::RngNativeOwner& rng);
    void CommitDiary(unsigned descriptor, const char* event);
    void EnterDepartedRoom(int previous_day, recovered::RngNativeOwner& rng);
    enum class View { room, inventory, notebook, friends, diary, memories, options };
    View current_view = View::room, next_view = View::room;
    bool switching = false, view_changed = false;
    unsigned prompt_frame = 0;
    int gift_slot = -1;
    std::vector<RoomSound> effects;
    std::filesystem::path media;
    std::string error;
    std::array<std::uint32_t, 7> clock{};
    std::optional<AcceptedProfile> profile;
    RetailSaveProfile save_profile;
    RoomTalkState talk;
    RoomInputGate input_gate;
    RoomInputEvent pending_input = RoomInputEvent::none;
    RoomConversationFlow conversation;
    RoomActorRegion conversation_region{};
    RoomActivityEvent topics;
    RoomAnswerRenderer answer_gui;
    RoomMenu menu;
    RoomFriendsBanner friends_banner;
    OpenRoomMeeting open_meeting;
    std::optional<RoomRecordExchange> record_exchange;
    std::optional<ShiritoriIntroduction> shiritori_intro;
    std::optional<RoomShiritori> shiritori;
    std::optional<ShiritoriBoard> shiritori_board;
    bool shiritori_incompatible=false;
    ShiritoriState shiritori_result=ShiritoriState::waiting;
    std::optional<RoomInventory> prepared_gift;
    std::optional<GiftSender> gift_sender;
    std::optional<std::uint32_t> gift_local_id;
    std::optional<RoomCardView> card_view;
    RoomTalkState::CardPhase last_card_phase=RoomTalkState::CardPhase::inactive;
    bool UpdateCardView();
    std::optional<RoomVocabulary> prepared_card;
    std::optional<RoomCardSeats> card_seats;
    std::optional<unsigned> prepared_row;
    recovered::RngNativeOwner meeting_draw;
    std::optional<MeetingPlace> active_meeting;
    std::uint32_t meeting_buttons=0;
    unsigned meeting_result_ticks=0;
    bool share_phone=false;
    StoryReview story_review;
    std::string received_story;
    bool meeting_received=false;
    MeetingMode meeting_mode=MeetingMode::cards;
    void UpdateMeeting(MeetingPlace request,std::uint32_t buttons,std::uint32_t minute,
                       recovered::RngNativeOwner* rng);
    void UpdateShiritori(MeetingPlace request,std::uint32_t minute);
    void FinishMeeting(bool cancelled);
    RoomOptions options;
    RoomOptionsRenderer options_gui;
    int last_menu_result = -1;
    bool friends_destination_pending = false;
    RoomWordEntry word_entry;
    DirectionRepeats directions;
    NicknameEditor phone_editor;
    bool word_open = false;
    bool introduction_done = false;
    bool actor_script_started = false;
    std::uint32_t named_cleanup_minute = 0;
    int named_next_hour_topic = 0;
    RoomPendingTopics named_pending_topics;
    enum class NamedTopicStage { penultimate, partner, first_word, calendar, invitation, day_class, alternative, fallback, exhausted };
    NamedTopicStage named_topic_stage = NamedTopicStage::calendar;
    std::optional<unsigned> named_hour_topic;
    bool loaded_save = false, awaiting_entrance = false, return_to_title = false;
    std::optional<RoomCredits> credits;
    std::optional<RoomEndCard> end_card;
    std::vector<std::uint8_t> extension;
    RoomTalkState::ScriptModuleReader module_reader;
    bool actor_departed = false;
    std::optional<unsigned> scheduled_room_event;
    std::filesystem::path game_directory;
    RoomActivitySelector activities;
    RoomActivityPhase activity;
    bool activity_flag = false; // 249D0 initializes the word read by GAME28.
    RoomTalkRenderer talk_gui;
    RoomInventory inventory;
    RoomInventoryRenderer inventory_gui;
    std::optional<RoomGiftRouletteRenderer> roulette_gui;
    RoomNotebook notebook;
    RoomNotebookRenderer notebook_gui;
    RoomFriendNotebook friends;
    RoomNotebookDiary diary;
    RoomMemories memories;
    RoomMemoriesRenderer memories_renderer;
    RoomCalendarItems calendar_items;
    RoomSceneRows scene_rows;
    RoomSceneModels scene_models;
    RoomShadows shadows;
    RoomCameraState camera;
    float radius = -50;

    // Called when the ordinary save script reaches the mode-1 staging
    // request. The following VM serialization and utility operation own
    // their own results.
    void RecordTable(const char* event, const KscSaveValue& cell, EventValues fields) {
        const auto bytes = EncodeKscSaveGraph(cell.children.at(0));
        DepartureEvent(event, fields);
        departure_events.back().text.emplace_back(bytes.begin(), bytes.end());
    }

    void BindHomeModels() {
        if (!profile) return;
        if (!scene_models.Bind(media, calendar_items, scene_rows, inventory, error, !actor_departed))
            throw std::runtime_error(error);
        RecordTable("home-model-rows", scene_rows.SaveTable(), {});
    }

    void UpdateHomeDecorations(uint32_t minute, recovered::RngNativeOwner& rng) {
        const int signed_minute = SignedTimeOperand(minute);
        const auto date = recovered::CalendarBcdDate68FE0(signed_minute);
        if (activity.day_number() >= 0) {
            const int selector = (signed_minute / 1440 + 5) % 7;
            const auto seasonal = calendar_items.Update(date, date, profile->packed_birthday);
            RecordTable("scene-rows-before", scene_rows.SaveTable(),
                            {{"day",activity.day_number()},{"selector",selector},{"date",int(date)},
                             {"calendar_items",int(seasonal)}});
            const auto draws = scene_rows.Update(selector, date, rng);
            RecordTable("scene-rows-updated", scene_rows.SaveTable(),
                            {{"roll0",draws[0]},{"roll1",draws[1]},{"roll2",draws[2]},
                             {"roll3",draws[3]},{"roll4",draws[4]}});
        }
        BindHomeModels();
    }

    void StageDiaryRows() {
        if (!save_profile.StoreDiary(diary)) throw std::logic_error("Invalid main diary owner");
    }

    void StageSaveHeader() {
        save_profile.SetOptions(options.values());
        StageDiaryRows();
        save_profile.StampForSave(clock);
    }

    std::size_t WriteCurrentSlot(bool extend=false) {
        StageSaveHeader();
        topics.messages().PrepareUsedDescriptorsForSave(); // 8D360 -> A0F3
        topics.PrepareTopicHistoryForSave(); // 8D36B -> 1D62
        const auto owners = RoomSaveOwners::Export(talk, scene_rows, activity, inventory, topics);
        RecordTable("system-save-inventory", owners.inventory, {{"root",2}});
        RecordTable("system-save-scene-rows", owners.scene_rows, {{"root",3}});
        RecordTable("system-save-home-timer", owners.home_counter, {{"root",16}});
        RecordTable("system-save-message-timer", owners.message_counter, {{"root",18}});
        RecordTable("system-save-used-diaries", owners.used_diaries, {{"root",21}});
        RecordTable("system-save-messages", owners.diary_staging, {{"root",26}});
        auto request = BuildRetailUtilityRequest(save_profile, owners.ToActorGraph(), word_entry.SaveHistory());
        DepartureEvent("system-save-utility", {{"bytes",int(request.size())}});
        // The full request contains the player profile. Capture its bytes only in the private save test.
        const char* capture = std::getenv("DOKODEMO_TEST_SAVE_SNAPSHOT");
        if (capture && std::string_view(capture) == "1")
            departure_events.back().text.emplace_back(request.begin(), request.end());
        WriteRetailSlot(game_directory/"savedata"/"UCJS10002000",game_directory,request);
        const auto length=request.size();
        if (extend) extension=std::move(request);
        return length;
    }

    void SubmitSlot() {
        constexpr unsigned save_site[]{0x8d382,0x6b247,0x67128,0x6b2ff,0x6b110};
        const bool to_title = last_menu_result == 15;
        // The diary owner requests event 9 once on exit (18790..1882C).
        // System Save and Return to Title still request events 8 and 7.
        const bool archive = last_menu_result == 16;
        DepartureEvent(archive ? "archive-save-request" :
                       to_title ? "system-title-request" : "system-save-request",
                       {{"result",last_menu_result},{"event",archive ? 9 : to_title ? 7 : 8}});
        try {
            const auto size = WriteCurrentSlot();
            DepartureEvent(archive ? "archive-save-written" : "system-save-written",
                           {{"result",last_menu_result},{"bytes",int(size)}});
            input_gate.SaveCompleted();
            return_to_title = to_title;
            if (to_title) fade_music = true;
        } catch (const std::exception& ex) {
            if (archive)
                DepartureEvent("archive-save-unavailable",{{"result",16},{"event",9}});
            else
                DepartureEvent(to_title ? "system-title-save-unavailable" : "system-save-unavailable",
                               {{"result",last_menu_result},{"game",46},{"script_site",int(save_site[profile->actor])}});
            departure_events.back().text.emplace_back(ex.what());
        }
    }

    void SwitchTo(View target) {
        next_view = target;
        switching = true;
    }

    void AdvanceCover(std::vector<uint8_t> &vram, std::size_t offset, std::uint32_t buttons) {
        const float limit = std::hypot(240.5f, 136.5f);
        if (!switching && radius == limit)
            return;
        ApplyRadialWipe(radius, vram, offset);
        if (switching) {
            radius = std::max(-50.f, radius - limit / 30.f);
            if (radius == -50.f) {
                switching = false;
                const auto previous = current_view;
                current_view = next_view;
                view_changed = true;
                if (current_view == View::inventory) {
                    if (const auto slot=talk.gift_view_requested()) {
                        inventory.OpenGift(*slot,buttons,directions.samples());
                        const auto* item=inventory.selected_item();
                        DepartureEvent("meeting-gift-view",{{"slot",*slot},{"filter",int(inventory.filter())},
                            {"count",int(inventory.count())},{"id",item?item->id:-1}});
                    } else {
                        inventory.Open(input_gate.owns_inventory() ? -1 : gift_slot, buttons, scene!=0,
                                       directions.samples());
                    }
                    ReceiveSystemSounds(inventory.TakeEffects());
                } else if (current_view == View::notebook) {
                    notebook.Open(talk.vocabulary(), buttons, directions.samples());
                    RecordMenuDestination("notebook-open");
                    ReceiveSystemSounds(notebook.TakeEffects());
                } else if (current_view == View::options) {
                    options.Open(buttons,directions.samples());
                    ReceiveSystemSounds(options.TakeEffects());
                } else if (current_view == View::friends) {
                    const auto purpose=talk.choosing_visitor() ? RoomFriendNotebook::Purpose::choose_guest :
                                                               RoomFriendNotebook::Purpose::browse;
                    friends.Open(buttons,&talk.vocabulary(),purpose,directions.samples());
                    ReceiveSystemSounds(friends.TakeEffects());
                } else if (current_view == View::diary) {
                    if (previous == View::diary) {
                        diary.FinishPageTurn(buttons);
                    } else {
                        save_profile.BindDiaryOwner();
                        diary.Open(buttons, clock[6], clock[5], clock[4], clock[3],
                                   actor_departed,directions.samples());
                        StageDiaryRows();
                        DepartureEvent("diary-page", {{"year",int(clock[6])},{"month",int(clock[5])},
                            {"day",int(clock[4])},{"hour",int(clock[3])},{"pages",int(diary.page_count())},
                            {"index",int(diary.selection())},{"content",int(diary.page_has_content())},
                            {"recorded",int(diary.has_entry())}});
                        RecordMenuDestination("diary-open");
                    }
                    ReceiveSystemSounds(diary.TakeEffects());
                } else if (current_view == View::memories) {
                    if (previous == View::memories) memories.FinishPageTurn(buttons);
                    else {
                        StageDiaryRows();
                        memories.Open(save_profile,last_menu_result==16,buttons,directions.samples());
                        RecordMenuDestination("memories-open");
                    }
                    ReceiveSystemSounds(memories.TakeEffects());
                } else if (previous == View::memories) {
                    input_gate.FinishNotebook(memories.changed());
                    if (memories.changed()) SubmitSlot();
                    RecordMenuDestination("memories-return");
                } else if (previous == View::diary) {
                    diary.Step(buttons, true);
                    input_gate.FinishNotebook();
                    RecordMenuDestination("diary-return");
                } else if (previous == View::options) {
                    input_gate.FinishOptions();
                } else if (previous == View::friends) {
                    friends.Step(buttons, true, nullptr);
                    if(talk.choosing_visitor()) talk.FinishVisitorChoice(friends.ChosenGuest());
                    else input_gate.FinishNotebook();
                } else if (previous == View::notebook) {
                    notebook.Step(buttons, true);
                    input_gate.FinishNotebook();
                    RecordMenuDestination("notebook-return");
                } else if (previous == View::inventory) {
                    inventory.Step(buttons, true);
                    if (talk.gift_view_requested()) {
                        const auto event=talk.FinishGiftView();
                        DepartureEvent("meeting-gift-event",{{"event",int(event.id)},{"slot",event.argument}});
                    } else if (input_gate.owns_inventory())
                        input_gate.FinishInventory();
                    else
                        talk.FinishInventory(!inventory.slot_item(gift_slot));
                }
            }
        } else {
            radius = std::min(limit, radius + limit / 30.f);
            if (radius == limit)
                music = true;
        }
    }

    void ReceiveSystemSounds(const std::vector<unsigned>& cues) {
        for (const auto sound : cues)
            effects.push_back({5, 0, sound, 128, false});
    }

    void ReceiveWordEntrySounds() {
        const auto sounds = talk.visitor_phone_requested() ? phone_editor.se_mask() : word_entry.se_mask();
        for (unsigned seq = 0; seq < 12; ++seq)
            if (sounds & (1u << seq)) effects.push_back({5, 0, seq, 128, false});
    }

    bool DrawNotebook(std::vector<std::uint8_t>& vram, std::size_t offset, std::uint32_t buttons,
                      const recovered::PackageView* font, const TitleRenderer* softkey) {
        if (!font) return false;
        const bool editing = notebook.reading_edit_active();
        notebook.Step(buttons, !switching && radius == std::hypot(240.5f, 136.5f));
        if(notebook.deletion_pending()) notebook.FinishDeletion(talk.vocabulary());
        ReceiveSystemSounds(notebook.TakeEffects());
        if (notebook.reading_edit_active()) {
            if (!softkey) return false;
            if (editing) {
                word_entry.Step(buttons, font);
            } else {
                const auto* word = notebook.selected_item();
                if (!word) return false;
                const std::string_view initial = word->reading;
                word_entry.OpenReading(initial == "(yomi=NULL)" ? std::string_view{} : initial,
                                       buttons, false, directions.samples());
            }
            ReceiveWordEntrySounds();
            using Phase = RoomWordEntry::Phase;
            switch (word_entry.phase()) {
            case Phase::closed_word:
                notebook.FinishReading(talk.vocabulary(), word_entry.written(), buttons, directions.samples());
                break;
            case Phase::closed_empty:
            case Phase::timed_out:
                notebook.FinishReading(talk.vocabulary(), std::nullopt, buttons, directions.samples());
                break;
            default: break;
            }
        }
        if (notebook.closing()) SwitchTo(View::room);
        if (!notebook_gui.Draw(notebook, *font, vram, offset)) return false;
        return !notebook.reading_edit_active() || word_entry.Draw(*softkey, vram, offset, font);
    }
    bool DrawOptions(std::vector<std::uint8_t>& vram, std::size_t offset, std::uint32_t buttons,
                     const recovered::PackageView* font) {
        if (!font) return false;
        options.Step(buttons, !switching && radius == std::hypot(240.5f, 136.5f));
        ReceiveSystemSounds(options.TakeEffects());
        if (options.closing()) SwitchTo(View::room);
        return options_gui.Draw(options, *font, vram, offset);
    }

    bool DrawFriends(std::vector<std::uint8_t>& vram, std::size_t offset, std::uint32_t buttons,
                     const recovered::PackageView* font, recovered::RngNativeOwner* rng) {
        if (!font || !profile) return false;
        friends.Step(buttons, !switching && radius == std::hypot(240.5f, 136.5f), rng);
        ReceiveSystemSounds(friends.TakeEffects());
        if (friends.deletion_pending()) {
            const int row=friends.selected_row();
            if (row<=600 || row>=700) throw std::logic_error("Invalid notebook deletion");
            if (talk.ForgetFriend(unsigned(row-600)))
                DepartureEvent("friend-deleted",{{"event",30},{"slot",row-600},{"row",row}});
            friends.FinishDeletion();
        }
        if (friends.closing()) SwitchTo(View::room);
        return friends.Draw(*profile, talk.vocabulary().player_saying(), *font, vram, offset);
    }
    bool DrawMemories(std::vector<std::uint8_t>& vram, std::size_t offset, std::uint32_t buttons,
                      const recovered::PackageView* font) {
        if (!font) return false;
        const auto copied=memories.Step(save_profile,buttons,!switching && radius==std::hypot(240.5f,136.5f));
        ReceiveSystemSounds(memories.TakeEffects());
        if (copied) {
            // 3A360 made occupied pages in the main diary visible as well.
            diary.Restore(save_profile);
            DepartureEvent("memories-copied",{{"bank",int(*copied)}});
        }
        if (memories.closing()) SwitchTo(View::room);
        else if (memories.turning_page() && !switching) SwitchTo(View::memories);
        return memories_renderer.Draw(memories,*font,vram,offset);
    }

    bool DrawDiary(std::vector<std::uint8_t>& vram, std::size_t offset, std::uint32_t buttons,
                   const recovered::PackageView* font) {
        if (!font) return false;
        diary.Step(buttons, !switching && radius == std::hypot(240.5f, 136.5f));
        ReceiveSystemSounds(diary.TakeEffects());
        if (diary.closing()) SwitchTo(View::room);
        else if (diary.turning_page() && !switching) SwitchTo(View::diary);
        return memories_renderer.DrawDiary(diary,*font,vram,offset);
    }

    void UpdateWordEntry(std::uint32_t buttons, const recovered::PackageView* font);
    void UpdateConversation(unsigned minute, unsigned period, recovered::RngNativeOwner& rng);
    bool HandleNamedOuting(unsigned minute,unsigned period,recovered::RngNativeOwner& rng);
    bool PrepareConversation(unsigned period);
    void UpdateNamedConversation(unsigned minute, unsigned period, recovered::RngNativeOwner& rng);
    unsigned BeginNamedTopic(unsigned minute, recovered::RngNativeOwner& rng);
    unsigned StartNamedTopicSelection(unsigned minute, recovered::RngNativeOwner& rng);
    unsigned ChooseNamedTopic(unsigned minute, recovered::RngNativeOwner& rng);
    RoomContactLocation ContactLocation();
    void OpenTopic(const RoomEventSelection& selection);
    bool DrawScene(std::vector<std::uint8_t> &vram, std::size_t offset, std::uint32_t buttons,
                   const recovered::PackageView *font, recovered::RngNativeOwner *rng, const TitleRenderer *softkey);
    bool DrawBag(std::vector<std::uint8_t> &vram, std::size_t offset, std::uint32_t buttons,
                 const recovered::PackageView *font, recovered::RngNativeOwner *rng);
};

bool PostProfile::Load(const std::filesystem::path &game_directory, unsigned actor,
                       const std::array<std::uint32_t, 7> &calendar, std::string &error) try {
    const unsigned month = calendar[5], day = calendar[4], hour = calendar[3], minute = calendar[2],
                   second = calendar[1];
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour >= 24 || minute >= 60 || second >= 60)
        throw std::runtime_error("Invalid scene calendar");
    const auto dir = game_directory / "assets/game/post-profile";
    auto next = std::make_shared<Data>();
    next->clock = calendar;
    next->media = dir;
    next->game_directory = game_directory;
    if (!next->background.Load(dir / "bg_room.bin", error, true))
        return false;
    if (!next->background.Duration(11))
        throw std::runtime_error("Missing authored room light control");
    for (const auto resource : RoomDecorations(dir, month, day)) {
        auto &decoration = next->decorations.emplace_back();
        if (!decoration.Load(dir / (DecorationName(resource) + ".bin"), error))
            return false;
    }
    next->season = RoomSolarSeason(month, day);
    next->light_time = hour * 216000 + minute * 3600 + second * 60;
    if (!next->actor.Load(game_directory, actor, RoomPeriod(next->season, hour, minute), error))
        return false;
    // 8110 initializes the camera before the first room command can move the actor.
    next->camera.x = std::clamp(next->actor.position()[0], -950.f, 950.f);
    data_ = std::move(next);
    return true;
} catch (const std::exception &ex) {
    error = ex.what();
    return false;
}

bool PostProfile::Load(const std::filesystem::path &game_directory, const AcceptedProfile &profile,
                       const std::array<std::uint32_t, 7> &calendar, std::string &error,
                       const RetailUtilityContents* previous) {
    if (!Load(game_directory, profile.actor, calendar, error))
        return false;
    auto &room = *data_;
    // Each actor starts with GAME78(false) before binding the room tables.
    room.input_gate.SetMenuEnabled(false);
    if (!room.activities.Load(room.media,error,profile.actor) ||
        !room.menu.Load(room.media,error) ||
        !room.friends_banner.Load(game_directory / "assets/game/room-talk",error) ||
        !room.options_gui.Load(room.media,error) ||
        !room.notebook_gui.Load(game_directory,error) ||
        !room.friends.Load(game_directory / "assets/game/notebook",error) ||
        !room.word_entry.Load(game_directory / "assets/game/title",error) ||
        !room.answer_gui.Load(game_directory / "assets/game",error) ||
        !room.topics.Load(room.media,profile.packed_birthday,error,RoomTopicTable::Actor(profile.actor)) ||
        !room.memories_renderer.Load(game_directory,error) ||
        !room.diary.Load(game_directory / "assets/game/notebook",error,profile.actor) ||
        !room.talk.Load(room.media, profile, error) ||
        !room.topics.messages().LoadDiary(room.media,profile.actor,profile.packed_birthday,
                                         room.talk.vocabulary(),error) ||
        !room.talk_gui.Load(game_directory / "assets/game", error) ||
        !room.inventory.Load(game_directory / "assets/game", error) ||
        !room.inventory_gui.Load(game_directory / "assets/game/inventory", error)) {
        data_.reset();
        return false;
    }
    try {
        room.scene_rows.Load(room.media);
        if (!room.calendar_items.Load(room.media, error)) throw std::runtime_error(error);
        if (previous) {
            const auto owners=RoomSaveOwners::FromActorGraph(previous->actor);
            room.talk.vocabulary().InheritDictionary(owners.dictionary,owners.relation_group);
            room.save_profile=previous->profile;
            room.save_profile.AdoptReplacing(profile);
            room.talk.SetLetterSender(room.save_profile);
            room.options.RestoreValues(room.save_profile.Options());
        } else {
            room.save_profile.Adopt(profile);
        }
    } catch (const std::exception& ex) {
        error = ex.what();
        data_.reset();
        return false;
    }
    room.talk.BindHomeInvitationReturn([owner=&room] { owner->topics.HomeInvitationReturned(); });
    room.talk.BindOutingGiftReturn([owner=&room](bool handled) { owner->topics.OutingGiftReturned(handled); });
    room.topics.BindPartnerTopic([owner=&room] { return owner->talk.PartnerTopic(); });
    room.topics.BindDiarySelection([owner=&room](std::uint32_t minute, recovered::RngNativeOwner& rng) {
        owner->StageCalendarDiary(minute,rng);
    });
    room.save_profile.EnterFirstDayRoom(profile.actor);
    room.profile = room.save_profile.ReadProfile();
    return true;
}

bool PostProfile::Load(const std::filesystem::path& game_directory,const RetailUtilityContents& saved,
                       const std::array<std::uint32_t,7>& calendar,std::string& error) try {
    const auto profile=saved.profile.ReadProfile();
    // Build a separate set of live owners. A rejected graph must not replace the active room.
    PostProfile resumed;
    if (!resumed.Load(game_directory,profile,calendar,error)) return false;
    auto& room=*resumed.data_;
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    owners.Restore(room.talk,room.scene_rows,room.activity,room.inventory,room.topics);
    room.save_profile=saved.profile;
    room.talk.SetLetterSender(room.save_profile);
    room.save_profile.EnterFirstDayRoom(profile.actor);
    room.options.RestoreValues(room.save_profile.Options());
    // An older slot has no extension. A malformed optional history leaves
    // the newly loaded keyboard cold without rejecting the room graph.
    room.word_entry.RestoreHistory(saved.word_history);
    room.diary.Restore(room.save_profile);
    room.loaded_save=true;
    data_=std::move(resumed.data_);
    return true;
} catch (const std::exception& ex) {
    error=ex.what();
    return false;
}

void PostProfile::BindMeetingOpener(OpenRoomMeeting open) {
    if (!data_ || !open) return;
    data_->open_meeting=std::move(open);
    data_->talk.EnablePeerMeetings();
}

void PostProfile::BindScriptModuleReader(RoomTalkState::ScriptModuleReader reader) {
    if (!data_) return;
    data_->module_reader=std::move(reader);
    data_->talk.BindScriptModuleReader(data_->module_reader);
}

void PostProfile::Data::BeginMeetingStage() {
    if(suspended_actor || !active_meeting || secondary_visible || actor_departed)
        throw std::logic_error("Invalid meeting speaker");
    suspended_actor.emplace(actor);
    const auto xy=actor.position();
    DepartureEvent("meeting-stage-open",{{"x",int(xy[0])},{"y",int(xy[1])},{"command",int(actor.command())}});
}

void PostProfile::Data::EndMeetingStage() {
    if(!suspended_actor) throw std::logic_error("Missing room actor");
    const auto from=actor.position();
    actor=std::move(*suspended_actor);
    suspended_actor.reset();
    const auto xy=actor.position();
    DepartureEvent("meeting-stage-close",{{"x",int(xy[0])},{"y",int(xy[1])},{"command",int(actor.command())},
                                          {"stage_x",int(from[0])},{"stage_y",int(from[1])}});
}

bool PostProfile::Data::UpdateCardView() {
    using Phase=RoomTalkState::CardPhase;
    const auto phase=talk.card_phase();
    const bool entered=std::exchange(last_card_phase,phase)!=phase;
    switch(phase) {
    case Phase::preview:
        if(entered) {
            card_view.emplace(game_directory/"assets/game/room-talk",profile->actor);
            const auto xy=actor.position();
            if(!suspended_actor || !actor.command_ready() || actor.command()!=266 ||
               xy[0]!=card_view->pose()[0] || xy[1]!=card_view->pose()[1])
                throw std::logic_error("Card speaker missed coordinate 341");
            DepartureEvent("meeting-card-ready",{{"command",int(actor.command())},{"x",int(xy[0])},{"y",int(xy[1])}});
            // 41EC0 opens mode zero. The initial cover has its own update
            // and the source script waits 60 ticks before asking for consent.
            effects.push_back({5,1,6,128,false});
            talk.SignalCardView(32);
            DepartureEvent("meeting-card-preview",{{"event",32}});
        }
        break;
    case Phase::consent:
        if(!entered) return false; // The phone panel and the live channel own input.
        DepartureEvent("meeting-card-phone",{{"share",0}});
        break;
    case Phase::showing:
        if(entered) {
            const unsigned row=talk.approved_card().value();
            const auto card=talk.vocabulary().FriendCard(row);
            card_view->Receive(card);
            // 1CB10 calls 41F60(1). The received branch rejoins the same
            // sound request via 4205C -> 41FB0 -> 41FC0.
            effects.push_back({5,1,6,128,false});
            DepartureEvent("meeting-card-show",{{"row",int(row)},{"game",53},
                {"visits",int(card.children.at(20).word&0x0fffffffu)}});
        }
        break;
    case Phase::closing:
        if(entered) DepartureEvent("meeting-card-closing",{{"game",62}});
        if(card_view->covered()) {
            // 41DD0 waits for the iris to close. 1ABA4 restores the room
            // and posts 33 before 8BF9B runs the two actor commands.
            EndMeetingStage();
            talk.SignalCardView(33);
            DepartureEvent("meeting-card-closed",{{"event",33}});
        }
        break;
    case Phase::returned:
        FinishMeeting(false);
        break;
    case Phase::placing: case Phase::starting: case Phase::approved: case Phase::closed:
        break;
    case Phase::inactive:
        throw std::logic_error("Missing card presentation");
    }
    return true;
}

void PostProfile::Data::UpdateMeeting(MeetingPlace request,std::uint32_t buttons,std::uint32_t minute,
                                      recovered::RngNativeOwner* rng) {
    if (!active_meeting) {
        active_meeting=request;
        shiritori_board.reset();
        shiritori_incompatible=false;
        meeting_mode=request.mode;
        shiritori_result=ShiritoriState::waiting;
        meeting_buttons=buttons;
        meeting_result_ticks=0;
        if (request.mode==MeetingMode::cards) {
            share_phone=false;
            story_review={};
            received_story.clear();
            BeginMeetingStage();
            talk.BeginCardPreview();
        }
        if (request.mode==MeetingMode::gifts) {
            const auto choices=inventory.ExchangeableGifts();
            if (choices.empty()) { FinishMeeting(false); return; }
            if (!roulette_gui) {
                RoomGiftRouletteRenderer renderer;
                std::string error;
                if (!renderer.Load(game_directory/"assets/game/inventory",error))
                    throw std::runtime_error(error);
                roulette_gui.emplace(std::move(renderer));
            }
            talk.BeginGiftOffer();
            DepartureEvent("meeting-gift-choice",{{"count",int(choices.size())}});
        }
    }
    if(request.mode==MeetingMode::gifts && talk.gift_opening()) {
        // Wait for the first successful PRESENT draw to deliver event 32.
        if(!suspended_actor) BeginMeetingStage();
        meeting_buttons=buttons;
        return;
    }
    if(request.mode==MeetingMode::gifts && talk.actor_command()==272) {
        // The script has returned from its motion helper. Let the room
        // admit the request before accepting input or opening a socket.
        meeting_buttons=buttons;
        return;
    }
    if (request.mode==MeetingMode::gifts && record_exchange &&
        record_exchange->state()==RecordExchangeState::complete) {
        // Both approvals are final. GAME57 and its event wait own input until
        // the script reaches 8C9F4. Stamp the incoming row on that room day.
        if (talk.gift_roulette_returned()) {
            const auto destination=record_exchange->received_row().value();
            const auto date=recovered::CalendarBcdDate68FE0(SignedTimeOperand(minute));
            talk.ReceiveGift(*prepared_gift,destination,date,*gift_sender,gift_local_id);
            EndMeetingStage();
            const auto* item=inventory.slot_item(int(destination));
            DepartureEvent("meeting-gift-received",{{"slot",int(destination)},{"id",item->id}});
        } else if (talk.gift_view_returned()) FinishMeeting(false);
        return;
    }
    if(request.mode==MeetingMode::cards && UpdateCardView()) {
        // Never forward a held key into consent. After commitment, the
        // close and interview cannot be interrupted by a channel cancel.
        meeting_buttons=buttons;
        return;
    }
    const auto edges=buttons&~std::exchange(meeting_buttons,buttons);
    if (request.mode==MeetingMode::gifts && !talk.gift_offer()) return;
    if (request.mode==MeetingMode::cards && !record_exchange && story_review.Update(edges,talk,rng)) return;
    if ((edges&0x4000) && (!shiritori || shiritori->can_cancel())) { FinishMeeting(true); return; }

    if (request.mode==MeetingMode::shiritori) { UpdateShiritori(request,minute); return; }

    if (!record_exchange) {
        if (request.mode==MeetingMode::gifts) {
            // The first GAME67 must return a real slot through event 35
            // before a channel is opened or an offer can be serialized.
            const auto slot=talk.gift_offer().value();
            const auto date=recovered::CalendarBcdDate68FE0(SignedTimeOperand(minute));
            const auto local=MeetingPlayer::FromCard(talk.vocabulary().OwnFriendCard());
            if(!local || local->actor!=profile->actor) { FinishMeeting(false); return; }
            try {
                gift_local_id=ExistingCardId(game_directory/"savedata");
            } catch (const std::runtime_error&) {
                DepartureEvent("meeting-identity-unavailable",{});
                FinishMeeting(false);
                return;
            }
            record_exchange.emplace(open_meeting(request),inventory.OfferGift(slot),
                [this,slot,date](const KscSaveValue& gift) {
                    prepared_gift=inventory.WithGiftSwap(slot,gift,date);
                    return true;
                },
                // Commit the destination. The presentation still needs both
                // the offered and accepted rows in their original order.
                [destination=inventory.GiftDestination(slot)](const KscSaveValue&) { return destination; },
                GiftNameExchange({local->player,gift_local_id},gift_sender));
        } else {
            // The card decision belongs to this meeting (ROBO 6A4AB).
            // A held confirmation from the venue must not send a card.
            if (const auto direction=edges&0xa0) {
                if (direction==0xa0) return;
                share_phone=!share_phone;
                DepartureEvent("meeting-card-selection",{{"share",int(share_phone)}});
                return;
            }
            if (!(edges&0x2000)) return;
            std::uint32_t id;
            try {
                id=LocalCardId(game_directory/"savedata");
            } catch (const std::runtime_error&) {
                DepartureEvent("meeting-identity-unavailable",{});
                FinishMeeting(false);
                return;
            }
            const auto card_offer=talk.vocabulary().OfferFriendCard(share_phone,id);
            try {
                card_seats.emplace(card_offer);
            } catch (const std::invalid_argument&) {
                FinishMeeting(false);
                return;
            }
            record_exchange.emplace(open_meeting(request),card_offer,
                [this](const KscSaveValue& card) { return talk.vocabulary().FriendCardSlot(card).has_value(); },
                [this](const KscSaveValue&) {
                    const unsigned row=prepared_row.value();
                    static_assert(std::is_nothrow_move_assignable_v<RoomVocabulary>);
                    if(story_review.include) talk.CommitCardStory(story_review.picked.value());
                    talk.vocabulary()=std::move(*prepared_card);
                    return row;
                },
                RoomRecordExchange::Supplement{
                    [this](const KscSaveValue& peer,bool first) {
                        card_seats->Pair(peer,first);
                        // GAME49 suspends the local script. Until both receipts,
                        // even the temporary send mark belongs to this copy.
                        prepared_card=talk.vocabulary();
                        VisitingCardNote note{prepared_card->OfferCardQuestion(peer,meeting_draw),{}};
                        if(story_review.include) {
                            const auto& pick=story_review.picked.value();
                            if(!talk.MatchesCardStory(pick)) throw std::logic_error("Stale card story");
                            note.story=pick.text;
                        }
                        return note.Record();
                    },
                    [this](const KscSaveValue& peer,const KscSaveValue& note) {
                        if (!card_seats->matches(peer)) return false;
                        prepared_row=prepared_card->ReceiveFriendCard(peer);
                        if (!card_seats->matches(prepared_card->FriendCard(*prepared_row))) return false;
                        auto incoming=VisitingCardNote::Read(note);
                        prepared_card->ReceiveCardQuestion(*prepared_row,incoming.question);
                        received_story=std::move(incoming.story);
                        return true;
                    }});
        }
        DepartureEvent("meeting-open",{{"mode",int(request.mode)},{"venue",int(request.venue)}});
    }
    const bool cards=request.mode==MeetingMode::cards;
    if (cards) {
        if (!rng) throw std::logic_error("Missing card selection random source");
        if (prepared_card) prepared_card->SetCalendarMinute(minute);
        meeting_draw=*rng;
    }
    const auto state=record_exchange->Poll();
    // The draw occurs when the validated identity arrives, exactly once.
    // Never hold a borrowed pointer to an earlier room update.
    if (cards) *rng=std::move(meeting_draw);
    if(state==RecordExchangeState::complete && request.mode==MeetingMode::gifts) {
        const auto row=record_exchange->received_row();
        const auto first=record_exchange->first_participant();
        if(!row || !first || !prepared_gift || !gift_sender)
            throw std::logic_error("Missing completed gift exchange input");
        const auto offered=talk.gift_offer().value();
        talk.BeginGiftRoulette(offered,*prepared_gift,*first);
        DepartureEvent("meeting-gift-approved",{{"slot",int(offered)},{"seat",*first?0:1}});
        return;
    }
    if(state==RecordExchangeState::complete && request.mode==MeetingMode::cards) {
        const auto row=record_exchange->received_row();
        if(!row || !rng) throw std::logic_error("Missing completed card exchange input");
        // Only the commit callback publishes the new dictionary. Drop
        // the connection now, before the local presentation or interview.
        talk.ApproveCard(*row,*card_seats,share_phone);
        DepartureEvent("meeting-card-seats",{{"local",int(card_seats->local())},{"peer",int(card_seats->other())}});
        card_seats.reset();
        record_exchange.reset();
        prepared_card.reset();
        prepared_row.reset();
        DepartureEvent("meeting-card-approved",{{"row",int(*row)},{"peer_done",1}});
        return;
    }
    if (state==RecordExchangeState::complete || state==RecordExchangeState::failed)
        FinishMeeting(false);
}

void PostProfile::Data::UpdateShiritori(MeetingPlace request,std::uint32_t minute) {
    const auto reject=[&](bool incompatible) {
        shiritori_incompatible=incompatible;
        if (incompatible) DepartureEvent("meeting-shiritori-incompatible",{});
        shiritori_result=ShiritoriState::failed;
        FinishMeeting(false);
    };
    if (!shiritori) {
        if (!shiritori_intro) {
            const auto local=MeetingPlayer::FromCard(talk.vocabulary().OwnFriendCard());
            if (!local || local->actor!=profile->actor) { reject(true); return; }
            shiritori_intro.emplace(open_meeting(request),*local);
            DepartureEvent("meeting-open",{{"mode",int(request.mode)},{"venue",int(request.venue)}});
        }
        using State=ShiritoriIntroduction::State;
        const auto state=shiritori_intro->Poll();
        if (state==State::waiting) return;
        if (state!=State::ready) { reject(state==State::incompatible); return; }
        const auto seat=shiritori_intro->local_seat();
        shiritori_board.emplace(game_directory/"assets/game/room-talk",seat,
                                shiritori_intro->local(),shiritori_intro->peer());
        shiritori.emplace(shiritori_intro->Release(),talk.vocabulary(),profile->actor);
        shiritori_intro.reset();
        return;
    }
    const bool waiting=shiritori->state()==ShiritoriState::waiting;
    const auto previous=shiritori->turns();
    shiritori_result=shiritori->Poll(effects);
    if (shiritori->repeated_introduction()) { reject(true); return; }
    if (shiritori_result!=ShiritoriState::waiting && shiritori_result!=ShiritoriState::failed) {
        if (shiritori_board->local()!=shiritori->local_seat()) { reject(true); return; }
        if (!waiting) shiritori_board->Advance(effects);
        shiritori_board->Observe(*shiritori);
    }
    if (shiritori->turns()!=previous) {
        const auto& word=shiritori->last_word();
        DepartureEvent("meeting-shiritori-word",{{"turn",int(shiritori->turns())},{"local",int(shiritori->last_word_local())}});
        departure_events.back().text={word.text,word.reading};
    }
    if (shiritori_result==ShiritoriState::waiting || shiritori_result==ShiritoriState::playing) return;
    if (shiritori_result==ShiritoriState::won || shiritori_result==ShiritoriState::lost) {
        const auto date=recovered::CalendarBcdDate68FE0(SignedTimeOperand(minute));
        if (shiritori->CommitScore(scene_rows.exchange(),scene_models,date))
            activity.QueueShiritoriPromotion();
    }
    FinishMeeting(false);
}

void PostProfile::Data::FinishMeeting(bool cancelled) {
    const auto row=record_exchange ? record_exchange->received_row() : talk.approved_card();
    const bool played=!cancelled && (shiritori_result==ShiritoriState::won || shiritori_result==ShiritoriState::lost);
    std::optional<unsigned> interview;
    meeting_received=row.has_value() || played;
    meeting_result_ticks=cancelled ? 0 : 90;
    if (row) {
        if (meeting_mode==MeetingMode::gifts) {
            meeting_result_ticks=0;
            DepartureEvent("meeting-gift-return",{{"slot",int(*row)}});
        } else {
            DepartureEvent("meeting-card-received",{{"row",int(*row)},{"peer_done",1}});
            interview=*row;
            meeting_result_ticks=0; // The script now owns the visible reply.
        }
    } else if (played) {
        auto& words=talk.vocabulary();
        for (const auto used : shiritori->used_rows()) words.WriteNumber(used,11,words.FieldInt(used,11)|8);
        const int result=shiritori_result==ShiritoriState::won ? 1 : -1;
        const auto& score=scene_rows.exchange();
        const auto item=score.item_row()[0];
        DepartureEvent("meeting-shiritori-finished",{{"result",result},{"turns",int(shiritori->turns())},
            {"points",score.points()},{"rank",score.rank()},{"model",item ? int(item&0x0fffffffu) : -1}});
    } else {
        DepartureEvent("meeting-closed",{{"cancelled",int(cancelled)}});
    }
    if (!played) shiritori_board.reset();
    shiritori_intro.reset();
    shiritori.reset();
    record_exchange.reset();
    if(suspended_actor) EndMeetingStage();
    active_meeting.reset();
    card_seats.reset();
    prepared_gift.reset();
    gift_sender.reset();
    gift_local_id.reset();
    prepared_card.reset();
    prepared_row.reset();
    if(card_view) {
        card_view.reset();
        last_card_phase=RoomTalkState::CardPhase::inactive;
    }
    story_review={};
    if(!interview) received_story.clear();
    talk.FinishPeerMeeting(meeting_received,interview,share_phone,std::exchange(received_story,{}));
}

std::shared_ptr<const RoomScriptVisits> PostProfile::TraceCurrentScript(unsigned actor) {
    if (!data_ || !data_->profile || data_->profile->actor!=actor)
        throw std::logic_error("No current room for the requested companion");
    return data_->talk.TraceProgram();
}

bool PostProfile::return_to_title_requested() const {
    return data_ && data_->return_to_title;
}

bool PostProfile::Draw(std::vector<std::uint8_t> &vram, std::size_t offset, std::uint32_t buttons,
                       const recovered::PackageView *common_font, recovered::RngNativeOwner *rng,
                       const std::array<std::uint32_t, 7> *calendar, const TitleRenderer *softkey) try {
    if (!data_ || offset > pixels * 4 || vram.size() < pixels * 10)
        return false;
    // The GAME75 branch at 198E0 keeps the extended stay in scene 6.
    // Re-enter from the same staging bytes we committed. A later disk
    // change must not replace the live player's state during the credits.
    const bool extend=data_->credits && data_->credits->done() && !data_->extension.empty();
    if (extend) {
        if (!rng || !calendar) throw std::runtime_error("Missing continuation calendar or RNG");
        const auto saved=DecodeRetailUtilityRequest(data_->extension,data_->save_profile);
        PostProfile next;
        std::string error;
        if (!next.Load(data_->game_directory,saved,*calendar,error))
            throw std::runtime_error("Cannot resume the extended stay. "+error);
        next.BindMeetingOpener(data_->open_meeting);
        next.BindScriptModuleReader(data_->module_reader);
        data_=std::move(next.data_);
    }
    auto &room = *data_;
    // The same held button can cross a scene, conversation or notebook
    // transition. Count each sampled frame once, including the opening tick.
    room.directions.Tick(buttons);
    room.music = false;
    if (calendar)
        room.clock = *calendar;
    room.effects.clear();
    room.departure_events.clear();
    room.fade_music = false;
    room.scene_music.reset();
    if (extend) {
        room.scene_music=SelectFirstRoomBank(room.clock[3],room.clock[2],rng->NextC3234());
        room.DepartureEvent("extension-resumed", {{"actor",int(room.profile->actor)},
                            {"bank",*room.scene_music}});
    }
    room.view_changed = false;
    std::fill_n(vram.begin() + offset, pixels * 4, 0);
    std::fill_n(vram.begin() + pixels * 8, pixels * 2, 0);
    if (room.credits && room.credits->active()) {
        if (!common_font) throw std::runtime_error("Missing staff font");
        auto& roll=*room.credits;
        if (roll.done()) {
            if (!room.end_card) return true;
            auto& card=*room.end_card;
            using State=RoomEndCard::State;
            const auto prior=card.state();
            if (prior==State::closed) return true;
            if (!card.tick()) {
                room.effects.push_back({5,0,13,128,false});
                room.DepartureEvent("endcard-open", {{"actor",int(room.profile->actor)}});
            }
            card.Draw((buttons&0x2000)!=0,vram,offset);
            if (card.state()!=prior) {
                if (card.state()==State::visible)
                    room.DepartureEvent("endcard-ready", {{"tick",int(card.tick())}});
                if (card.state()==State::closing) {
                    room.effects.push_back({5,0,14,128,false});
                    room.DepartureEvent("endcard-accept", {{"tick",int(card.tick())}});
                }
                if (card.state()==State::closed) {
                    room.DepartureEvent("endcard-complete", {{"tick",int(card.tick())}});
                    room.return_to_title=true;
                }
            }
            return true;
        }
        if (!roll.tick()) {
            // Scene 10, 19754 and 197DC. A finite bank replaces room music.
            room.scene_music=4;
            room.music=true;
            room.DepartureEvent("staff-start", {{"bank",4}});
        }
        roll.Draw(*common_font,vram,offset);
        if (roll.done()) {
            room.DepartureEvent("staff-complete", {{"updates",int(roll.tick())},
                                {"last",int(roll.first_row())},{"hold",int(roll.hold_frame())}});
            room.return_to_title=!room.end_card && room.extension.empty();
        }
        return true;
    }
    bool ok = false;
    switch (room.current_view) {
    case Data::View::options: ok = room.DrawOptions(vram, offset, buttons, common_font); break;
    case Data::View::room: ok = room.DrawScene(vram, offset, buttons, common_font, rng, softkey); break;
    case Data::View::inventory: ok = room.DrawBag(vram, offset, buttons, common_font, rng); break;
    case Data::View::notebook: ok = room.DrawNotebook(vram, offset, buttons, common_font, softkey); break;
    case Data::View::friends: ok = room.DrawFriends(vram, offset, buttons, common_font, rng); break;
    case Data::View::memories: ok = room.DrawMemories(vram, offset, buttons, common_font); break;
    case Data::View::diary: ok = room.DrawDiary(vram, offset, buttons, common_font); break;
    }
    if (!ok)
        return false;
    if (room.profile) {
        const bool named_actor = room.profile->actor>=1;
        const bool active = room.current_view == Data::View::room && !room.switching;
        const bool open = room.radius == std::hypot(240.5f, 136.5f);
        // Manager posts at the end of this update. The queued event is
        // delivered to the script on the next update, with the same owner.
        std::optional<int> menu_result;
        const bool was_open = room.menu.active();
        if (was_open) {
            const int column = room.menu.friends_column();
            const bool ready = room.menu.friends_ready();
            menu_result = room.menu.Step(buttons);
            const int next_column = room.menu.friends_column();
            if (column != next_column || ready != room.menu.friends_ready()) {
                if (column < 0 && next_column >= 0) {
                    room.RecordMenuDestination("friends-open",true);
                    room.friends_destination_pending = true;
                }
                room.DepartureEvent("friends-menu", {{"active",int(next_column >= 0)},{"column",next_column},
                                                      {"ready",int(room.menu.friends_ready())}});
            }
            if (menu_result) room.last_menu_result = *menu_result;
        }
        room.pending_input = room.input_gate.Step(buttons, {active, open,
                              !active || room.awaiting_entrance || room.talk.busy_for_room_input() ||
                                  room.word_open || (named_actor && !room.talk.finished() &&
                                      !room.talk.scheduled_room_event_active() && !room.talk.waiting_for_introduction()),
                              !room.actor_departed}, menu_result);
        const bool unavailable_travel=(!room.talk.has_named_outings() || !room.introduction_done ||
                                       room.scheduled_room_event) &&
            (room.pending_input==RoomInputEvent::outing || room.pending_input==RoomInputEvent::return_home);
        if (room.pending_input == RoomInputEvent::menu) {
            // This owner opens the full MMENU (13B28, mode from 2508C).
            if (!room.actor_departed) room.save_profile.SetFullMenuMode();
            room.menu.Open(buttons,room.scene!=0,RoomMemories::HasArchive(room.save_profile),
                           true,room.actor_departed,room.directions.samples());
            if (room.actor_departed) room.DepartureEvent("departed-menu",{});
            room.last_menu_result = -1;
        } else if (room.pending_input == RoomInputEvent::inventory) {
            room.SwitchTo(Data::View::inventory);
        } else if (room.pending_input == RoomInputEvent::save_request) {
            room.SubmitSlot();
        } else if (room.pending_input == RoomInputEvent::departed_action) {
            room.SwitchTo(Data::View::memories); // 2389C, 3E350(1)
        } else if (room.pending_input == RoomInputEvent::dismiss_save_notice) {
            room.DepartureEvent("system-save-dismissed", {});
        } else if (room.pending_input == RoomInputEvent::options) {
            room.SwitchTo(Data::View::options);
        } else if (room.pending_input == RoomInputEvent::notebook) {
            switch (room.last_menu_result) {
            case 3: room.SwitchTo(Data::View::friends); break;
            case 4: room.SwitchTo(Data::View::notebook); break;
            case 6: room.SwitchTo(Data::View::diary); break;
            case 7: room.SwitchTo(Data::View::memories); break; // 23814, 3E350(0)
            }
        } else if (named_actor && (unavailable_travel ||
                   (room.pending_input==RoomInputEvent::friends_action &&
                    (!room.introduction_done || room.scheduled_room_event ||
                     (room.last_menu_result==8 ? !room.talk.has_introduction_script()
                                               : !room.talk.has_exchange_script()))))) {
            // The native menu owns its input until the closed-menu event
            // returns. Unported actor callbacks must release that owner.
            room.input_gate.FinishAction();
            room.DepartureEvent(room.profile->actor==1?"robo-room-action-unavailable":"actor-room-action-unavailable",
                                {{"event",int(room.pending_input)},{"result",room.last_menu_result}});
            room.pending_input=RoomInputEvent::none;
        }
        if (was_open || room.pending_input == RoomInputEvent::menu) {
            for (const auto cue : room.menu.effects()) room.effects.push_back({5, 0, cue, 128, false});
            if (!room.menu.Draw(vram, offset)) return false;
        }
    }
    if (room.travel_cover == Data::TravelCover::inactive) room.AdvanceCover(vram, offset, buttons);
    else room.AdvanceTravelCover(vram, offset);
    if (room.input_gate.shows_save_notice()) {
        if (!common_font) throw std::runtime_error("Missing room font for save notice");
        DrawRoomNotice(*common_font,vram,offset,
                       {"Windows port: Save unavailable","Cannot write the protected slot.","Enter / Esc: return to room"});
    }
    if (room.friends_destination_pending && room.input_gate.room_controls_ready() && !room.menu.active() &&
        !room.talk.busy_for_room_input() && room.current_view == Data::View::room) {
        room.RecordMenuDestination("friends-return",true);
        room.friends_destination_pending = false;
    }
    if (room.report_control && room.input_gate.room_controls_ready() && !room.report_view &&
        room.travel_cover == Data::TravelCover::inactive && !room.talk.busy_for_room_input()) {
        room.DepartureEvent(room.scene ? "control" : "return", {{"scene",int(room.scene)}});
        room.report_control = false;
    }
    return true;
} catch (const std::exception &ex) {
    if (data_)
        data_->error = ex.what();
    return false;
}

void PostProfile::Data::AdvanceTravelCover(std::vector<std::uint8_t>& vram, std::size_t offset) {
    const float full = std::hypot(240.5f,136.5f);
    ApplyRadialWipe(radius,vram,offset);
    if (travel_cover == TravelCover::closing) {
        radius = std::max(-50.f,radius - full/30.f);
        if (radius == -50.f) travel_cover = TravelCover::closed;
    } else if (travel_cover == TravelCover::opening) {
        radius = std::min(full,radius + full/30.f);
        if (radius == full) {
            travel_cover = TravelCover::inactive;
            music = true;
        }
    }
}

void PostProfile::Data::AdvanceFarewell() {
    using Action = RoomTalkState::FarewellAction;
    const auto action=talk.pending_farewell_action();
    if (!action) return;
    const auto sites=talk.farewell_sites();
    switch (*action) {
    case Action::wait_for_cover:
        // GAME75's room-manager request waits for the closing transition.
        if (switching || travel_cover!=TravelCover::closed) return;
        // Check the projected staff table before the last-day slot is replaced.
        credits.emplace(media);
        if (talk.farewell_mode()==2) end_card.emplace(media,profile->actor);
        save_profile.RememberLetterSender();
        DepartureEvent("farewell-cover-closed", {{"game",75},{"site",int(sites.game75)},{"mode",int(talk.farewell_mode())}});
        break;
    case Action::write_slot:
        try {
            const auto size=WriteCurrentSlot(talk.farewell_mode()==1);
            DepartureEvent("farewell-save-written", {{"game",46},{"site",int(sites.game46)},{"bytes",int(size)}});
        } catch (const std::exception& ex) {
            throw std::runtime_error(std::string("Cannot save the farewell: ")+ex.what());
        }
        break;
    case Action::wait_for_slot:
        // The native utility returns only after the protected slot is committed.
        DepartureEvent("farewell-save-acknowledged", {{"site",int(sites.game75+11)}});
        break;
    }
    talk.FinishFarewellAction(*action);
}

void PostProfile::Data::HandleTravel(unsigned period, recovered::RngNativeOwner& rng) {
    const auto& flow = conversation.snapshot();
    const bool invited=talk.visiting_place() || flow.topic_pc==home_invitation_entries.at(profile->actor);
    if (!flow.running || (flow.argument != 3 && flow.argument != 4 &&
                          !invited && !talk.card_award_returning() &&
                          flow.topic_pc != outing_gift_entries.at(profile->actor))) return;
    if ((flow.argument == 3 || invited) && talk.outing_descriptor() && descriptor_serial != flow.serial) {
        const auto& d = *talk.outing_descriptor();
        DepartureEvent("selected", {{"index",int(d.destination)},{"kind",int(d.kind)},{"row",int(d.word)},
            {"eligibility",int(d.eligibility_word)},{"primary",int(d.primary_filter)},{"secondary",int(d.secondary_filter)}});
        departure_events.back().text = {d.written,d.label,d.title,d.description};
        descriptor_serial = flow.serial;
    }
    for (const unsigned site : talk.outing_sites()) {
        DepartureEvent("signal", {{"site",int(site)}});
        if (site == 0x1c5a) caller_parked = true;
    }
    departure_wide = talk.TakeOutingWideCamera();
    if (const auto open = talk.TakeOutingWipe()) {
        travel_cover = *open ? TravelCover::opening : TravelCover::closing;
        DepartureEvent("wipe", {{"open",int(*open)}});
    }
    if (talk.outing_inventory_restore_requested()) {
        BindHomeModels();
        if (!talk.FinishOutingInventoryRestore()) throw std::logic_error("Lost outing inventory owner");
        int first_placed = -1;
        for (int slot = 0; slot < RoomInventory::slot_count; ++slot) {
            if (inventory.slot_item(slot) && inventory.PlacementWord(slot,7)) {
                first_placed = slot;
                break;
            }
        }
        DepartureEvent("inventory", {{"slot",first_placed}});
    }
    const auto request = talk.outing_scene_request();
    if (!request) return;
    if (!pending_scene) {
        const bool departure=scene==0 && (*request==12 || OutingScene::Supports(*request));
        if (!departure && (scene==0 || *request!=0))
            throw std::runtime_error("Unsupported outing scene request " + std::to_string(*request));
        pending_scene = request;
        fade_music = true;
        if (travel_cover != TravelCover::closed) travel_cover = TravelCover::closing;
        DepartureEvent("requested", {{"scene",int(*request)}});
        return;
    }
    if (pending_scene != request) throw std::logic_error("Outing selector changed during scene preparation");
    if (travel_cover != TravelCover::closed || (!caller_parked && !talk.named_outing_parked())) return;
    const bool named=profile->actor!=0;

    // Scene unload clears the old bank. 19B6C chooses the new bank before 5F58 loads the model.
    const int bank = SelectTravelRoomBank(period,rng.NextC3234());
    if (*request != 0) {
        scene_models.Clear();
        if (*request==12) {
            if (!roof.Load(media,period,rng,error))
                throw std::runtime_error(error);
        } else if (!destination.Load(media,*request,period,error)) {
            throw std::runtime_error(error);
        }
        const auto resource=*request==12 ? roof.resource() : destination.resource();
        if (!signs.Load(media,resource,talk.outing_labels(),error)) throw std::runtime_error(error);
    } else {
        destination={};
        signs={};
        // Restore the room's own scene controls. Its mesh stays resident during the outing.
        room_objects={};
        lamp_time = 0;
    }
    const auto* placement=OutingScene::Supports(*request) ? &destination.Placement() : nullptr;
    if (!actor.AdoptScene(*request,placement)) throw std::runtime_error("Outing actor placement failed");
    light_time = clock[3]*216000 + clock[2]*3600 + clock[1]*60;
    motion_effects.Clear();
    scene = *request;
    camera.SetFollow(false); // 126DB, 13122, 12CFA, 13762, 1326D, on both scene transfers.
    if(!scene && (talk.card_award_returning() || flow.topic_pc==outing_gift_entries.at(profile->actor))) {
        secondary_visible=false;
        secondary_actor.reset();
        camera={};
    }
    if (!scene && named) BindHomeModels();
    scene_music = bank;
    report_view = true;
    view_changed = true;
    if (!talk.FinishOutingScene(scene)) throw std::logic_error("No waiting outing caller for adopted scene");
    pending_scene.reset();
    caller_parked = false;
    if (scene) {
        DepartureEvent("consumed", {{"scene",int(scene)},{"resource",int(SceneResource())},{"period",int(period)},{"bank",bank}});
        if (const auto deadline=talk.outing_return_deadline()) {
            departure_events.back().values.emplace_back("minute",int(CurrentMinute()));
            departure_events.back().values.emplace_back("deadline",int(*deadline));
        }
    } else DepartureEvent("consumed", {{"scene",0},{"period",int(period)},{"bank",bank}});
}

bool PostProfile::Data::HandleNamedOuting(unsigned minute,unsigned period,recovered::RngNativeOwner& rng) {
    const auto& flow=conversation.snapshot();
    if(flow.running && (talk.visiting_place() || talk.card_award_returning() ||
                        flow.topic_pc==home_invitation_entries.at(profile->actor) ||
                        flow.topic_pc==outing_gift_entries.at(profile->actor))) {
        HandleTravel(period,rng);
        // The ordinary contact owns cleanup and increments the contact count.
        return false;
    }
    if(flow.running && (flow.argument==3 || flow.argument==4)) {
        HandleTravel(period,rng);
        if(talk.ordinary_source_return()) {
            report_control=scene!=0 || flow.argument==4;
            conversation.Finish();
            input_gate.FinishAction();
            activity.ReturnToRoom(minute,talk.mood(),rng,false);
            departure_wide=true;
        }
        return true;
    }
    const bool returning=pending_input==RoomInputEvent::return_home ||
                         activity.state()==RoomActivityPhase::State::return_home;
    if(pending_input!=RoomInputEvent::outing && !returning) return false;
    const bool has_activity=activity.BeginOrdinary();
    const bool has_conversation=has_activity && conversation.Begin(returning?4u:3u);
    if(has_conversation) {
        if(talk.BeginNamedOuting(period,returning,rng)) {
            conversation.Play(talk.named_outing_entry(returning));
            input_gate.RequestAction();
            return true;
        }
        conversation.Finish();
    }
    if(has_activity) activity.ResumeRoomTurn();
    input_gate.ReleaseUnavailableContact();
    DepartureEvent("outing-unavailable",{{"activity",int(has_activity)},{"conversation",int(has_conversation)},
                                        {"site",int(activity.alternate_pc())}});
    return true;
}

void PostProfile::Data::AdvanceRoomActivity(uint32_t minute, unsigned period, recovered::RngNativeOwner& rng) {
    const RoomActivityFrame frame{period, actor.light_on(), talk.mood(), talk.mood_age(),
                                  actor.source_field50(), actor.source_field5c(), actor.source_flag25a(),
                                  actor.started_activity(), actor.command_ready(),scene, talk.outing_return_deadline(),activity_flag};
    activity.Advance(minute, frame, rng);
    if (activity.state()==RoomActivityPhase::State::invitation) {
        // A running menu still owns the next input. Keep the due invitation
        // pending until control returns, or the selected action takes the turn.
        if(!input_gate.room_controls_ready()) return;
        const auto who=profile->actor;
        if (!(who ? conversation.BeginNamedContact(who,6) : conversation.Begin(6)) || !activity.BeginOrdinary())
            throw std::logic_error("Cannot start the room invitation");
        input_gate.RequestAction();
        return;
    }
    if (activity.interrupt_requested() && !actor.InterruptCommand()) activity.RefuseControl();
    if (const auto command=activity.control_command()) {
        // 1346F records CT3DF7 before issuing the command. Direct posture
        // and switch requests bypass this routine and leave it unchanged.
        if (*command==162) camera.SetFollow(false); // 137F9
        if ((*command>=157 && *command<=162) || *command==168 || *command==171 ||
            (*command>=178 && *command<=185)) camera.room_motion=*command;
        if (!actor.RequestRoomControl(*command)) activity.RefuseControl();
        else DepartureEvent("room-control-request",{{"command",int(*command)}});
    }
    if (const auto mood = activity.mood_write()) {
        talk.SetMood(*mood);
        actor.SetMood(*mood);
    }
    if (activity.state() == RoomActivityPhase::State::select) {
        // Scene 0 is the room registered at 8E161. GAME23/24/28/36
        // and mood are sampled again by 13482 on every turn.
        const RoomActivityInputs input{activity.first_after_cleanup(), int(scene), int(actor.source_field58()),
                                       int(actor.source_field50()), int(period), talk.mood(),
                                       activity_flag};
        const auto selection = activities.Select(input, rng);
        if (selection.command) camera.room_motion=*selection.command; // 13573
        const bool accepted = !selection.command || actor.RequestActivity(*selection.command);
        activity.FinishSelection(input, selection, accepted, rng);
    }
}

void PostProfile::Data::LoadScheduledCompanion() {
    secondary_actor.emplace();
    secondary_visible=false;
    if (!secondary_actor->Load(game_directory,5,RoomPeriod(season,clock[3],clock[2]),error))
        throw std::runtime_error("Cannot load secondary room actor: "+error);
}

void PostProfile::Data::StartRoomEvent() {
    const auto midnight=activity.DaySaveWords()[1].word & 0x0fffffffu;
    const auto sender=save_profile.ReadLetterSender();
    const RoomTalkState::ScheduledProgress progress{topics.total_contacts(),save_profile.MainDiaryCount(),
        CalendarMinute(profile->adopted_at),sender?std::optional<unsigned>{sender->actor}:std::nullopt};
    const unsigned event=scheduled_room_event.value();
    if (!talk.BeginScheduledRoomEvent(event,midnight,progress))
        throw std::runtime_error("Missing scheduled room event media: "+std::to_string(event));
    // Row zero entered the action gate before its approach. Posting a
    // second request here would consume the first input after the return.
    if (event!=0) input_gate.RequestScheduledAction();
    DepartureEvent("scheduled-room-event", {{"event",int(event)},{"day",activity.day_number()}});
}

RoomMessages::DiaryContext PostProfile::Data::DiaryInputs(recovered::RngNativeOwner& rng) {
    std::optional<unsigned> word;
    const auto location=talk.contact_location();
    if(location.descriptor_id) {
        const auto& trip=talk.outing_descriptor();
        if(!trip || trip->destination!=location.descriptor_id)
            throw std::logic_error("Missing active diary destination word");
        word=trip->word;
    }
    return {talk.vocabulary(),rng,profile->nickname.text(),profile->player.text(),word};
}

void PostProfile::Data::CommitDiary(unsigned descriptor, const char* event) {
    auto& messages=topics.messages();
    // A19F commits G44C8 before GAME71 tests the dated row's reveal flag.
    if(diary.RecordToday(descriptor,messages.DiaryText(),clock[6],clock[5],clock[4])) {
        messages.DiaryCommitted();
        StageDiaryRows();
    }
    RecordTable(event,messages.SaveTable(),{{"root",26}});
}

void PostProfile::Data::StageCalendarDiary(std::uint32_t minute, recovered::RngNativeOwner& rng) {
    // 899FB has already cleared the vocabulary flags before the farewell.
    // Keep the farewell's own word marks while A496 chooses the diary words.
    const auto date=recovered::CalendarBcdDate68FE0(SignedTimeOperand(minute));
    talk.vocabulary().SetCalendarMinute(minute);
    if(const auto id=topics.messages().SelectCalendarDiary(date,DiaryInputs(rng)))
        CommitDiary(*id,"calendar-diary-staged");
}

bool PostProfile::Data::StageDiary(const std::vector<RoomTalkState::ScheduledDiary>& requests,
                                 recovered::RngNativeOwner& rng, const char* event) {
    auto& messages=topics.messages();
    std::vector<const RoomTalkState::ScheduledDiary*> available;
    for (const auto& request : requests)
        if (!messages.DescriptorUsed(request.descriptor)) available.push_back(&request);
    if (available.empty()) return false;

    const auto& request=*available[rng.NextC3234()%available.size()];
    auto context=DiaryInputs(rng);
    const auto sender=save_profile.ReadLetterSender();
    if(sender) {
        context.sender_nickname=sender->nickname;
        context.sender_player=sender->player;
    }
    const bool recorded=messages.RecordScheduledDiary(request.descriptor,request.text,request.priority,context);
    if (recorded) CommitDiary(request.descriptor,event);
    return recorded;
}

void PostProfile::Data::EnterDepartedRoom(int previous_day, recovered::RngNativeOwner& rng) {
    if (activity.last_day()!=0) {
        // Each actor's cold entry offers diary 9 before disabling the expired stay.
        StageDiary({talk.expired_stay_diary()},rng,"expired-stay-diary");
        auto stay=activity.ProgressionSaveWords();
        stay[0].word=0x20000000;
        activity.RestoreProgressionSaveWords(stay);
        constexpr std::array reset_sites{0x8e158,0x6c019,0x67efc,0x6c0d1,0x6bee4};
        DepartureEvent("expired-stay-closed",{{"site",reset_sites.at(profile->actor)}});
    }
    save_profile.RestrictRoomMenus();
    actor_departed=true;
    talk.EnterWithoutIntroduction();
    introduction_done=true;
    report_view=true;
    DepartureEvent("departed-room",{{"previous_day",previous_day}});
    if (profile->actor<2)
        departure_events.back().values.emplace_back("site",profile->actor==1?0x6bc94:0x8ddd3);
}

bool PostProfile::Data::DrawScene(std::vector<std::uint8_t> &vram, std::size_t offset, std::uint32_t buttons,
                                  const recovered::PackageView *font, recovered::RngNativeOwner *rng, const TitleRenderer *softkey) {
    talk.SetMessageSpeed(options.values()[0]);
    const auto minute = CurrentMinute();
    const bool robo=profile && profile->actor==1;
    const bool alternate=profile && profile->actor>=2;
    const bool following_before=camera.follow;
    const auto register_day=[&] {
        if (!activity.RegisterDay(minute)) return false;
        topics.ResetMessageDay(minute);
        RecordTable("diary-staging-clear",topics.messages().SaveTable(),{{"root",26}});
        return true;
    };
    if(alternate && !actor_script_started) {
        if (!rng) return false;
        if (!loaded_save) {
            talk.vocabulary().StartActorScript(rng->NextC3234(),rng);
            topics.StartActorScript(minute);
        }
        const auto previous_day=activity.day_number();
        register_day();
        const auto event=activity.ScheduledEvent(talk.ProgressFlagWords()[0].word&0x0fffffffu);
        if (loaded_save && activity.day_number()<1)
            EnterDepartedRoom(previous_day,*rng);
        if ((activity.day_number()<1 && !actor_departed) || event>7)
            throw std::runtime_error("This saved actor's scheduled scene is not available");
        UpdateHomeDecorations(minute,*rng);
        if (!actor_departed) activity.Enter(minute,*rng);
        if (loaded_save && !actor_departed) {
            if (event==2 || event==4 || event==7) LoadScheduledCompanion();
            if (event>=2) scheduled_room_event=event;
            actor.EnterWithoutInvitation();
            talk.EnterWithoutIntroduction();
            topics.ResumeDay(minute);
            awaiting_entrance=true;
            DepartureEvent("room-load-restored",{{"day",activity.day_number()},
                                                 {"previous_day",previous_day},{"graph_fields",27}});
        }
        // GAME6 returns before GAME78(true), including the empty room.
        input_gate.SetMenuEnabled(true);
        actor_script_started=true;
    }
    if(robo && !actor_script_started) {
        if(!rng) return false;
        if (!loaded_save) {
            talk.vocabulary().StartActorScript(rng->NextC3234(),rng);
            topics.StartActorScript(minute);
        }
        const int previous_day=activity.day_number();
        register_day(); // 6BFFB -> 1B35
        const unsigned event=activity.ScheduledEvent(talk.ProgressFlagWords()[0].word & 0x0fffffffu);
        if (loaded_save && activity.day_number()<1)
            EnterDepartedRoom(previous_day,*rng);
        if (event>7) throw std::runtime_error("Unsupported Robo stay event at 6BC4D");
        UpdateHomeDecorations(minute,*rng); // 6C039 / 6C046 / 6C05B
        if (!actor_departed) activity.Enter(minute,*rng); // 6BCC1..6BCD1
        if (loaded_save && !actor_departed && event!=1) {
            if (event==2 || event==4 || event==7) LoadScheduledCompanion();
            if (event>=2) scheduled_room_event=event;
            actor.EnterWithoutInvitation();
            talk.EnterWithoutIntroduction();
            topics.ResumeDay(minute);
            // CADF is a script-local clock. 6B801 writes it on conversation cleanup.
            awaiting_entrance=true;
        }
        if (loaded_save) DepartureEvent("room-load-restored",{{"day",activity.day_number()},
                                         {"previous_day",previous_day},{"graph_fields",27}});
        // GAME6 returns before GAME78(true), including the empty room.
        input_gate.SetMenuEnabled(true);
        actor_script_started=true;
    }
    std::optional<unsigned> scheduled_camera;
    if (profile && profile->actor == 0 && !actor_departed && activity.state() == RoomActivityPhase::State::unloaded) {
        if (!rng) return false;
        // 183E0 selects the room bank before this VM starts. 17A6 picks
        // the adopted player row's initial saying before 8DDF5 sets timers.
        if (!loaded_save) {
            talk.vocabulary().StartActorScript(rng->NextC3234(),rng);
            topics.StartActorScript(minute);
        }
        const int previous_day = activity.day_number();
        register_day(); // 8E13A calls 1B34 before calendar/model setup.
        if (loaded_save) {
            if (activity.day_number() < 1) EnterDepartedRoom(previous_day,*rng);
            DepartureEvent("room-load-restored", {{"day",activity.day_number()},
                           {"previous_day",previous_day},{"graph_fields",27}});
        }
        UpdateHomeDecorations(minute,*rng); // 8DDFC schedules 3A91/393C before the room deadlines.
        if (!actor_departed) activity.Enter(minute,*rng);
        const auto scheduled=actor_departed?0:activity.ScheduledEvent(talk.ProgressFlagWords()[0].word & 0x0fffffffu);
        if (loaded_save && !actor_departed && scheduled!=1) {
            if (scheduled==2 || scheduled==4 || scheduled==7) LoadScheduledCompanion();
            actor.EnterWithoutInvitation();
            talk.EnterWithoutIntroduction();
            topics.ResumeDay(minute);
            awaiting_entrance=true;
            if (scheduled>=2) scheduled_room_event=scheduled;
        }
        if (scheduled==1) input_gate.RequestAction(); // 8DDA3: dispatch first-day introduction.
        else if (scheduled && !scheduled_room_event)
            throw std::runtime_error("Unsupported room event at 8DD8C: "+std::to_string(scheduled));
        input_gate.SetMenuEnabled(true); // NEKO 8DDEE (departed) or 8DE25 (present)
    }
    const auto register_live_day=[&] {
        const int previous_day=activity.day_number();
        const bool changed=register_day();
        if (activity.day_number()<1) {
            EnterDepartedRoom(previous_day,*rng);
        } else {
            // Both live checks call 8DD8C on change. 3A91 rolls the room
            // decorations at entry and homecoming (8DDFC/126CD) only.
            const auto event=changed ? activity.ScheduledEvent(talk.ProgressFlagWords()[0].word&0x0fffffffu) : 0u;
            activity.FinishDayRegistration(event>=2);
            if (event>=2) {
                if (event==2 || event==4 || event==7) LoadScheduledCompanion();
                scheduled_room_event=event;
                StartRoomEvent();
            }
        }
    };
    // The five activity loops call daily registration at 8DE7C, 6BD3D,
    // 67C20, 6BDF5 and 6BC08 respectively, after the previous actor wait.
    if (profile && !actor_departed && introduction_done && !switching && !menu.active() &&
        !awaiting_entrance && !scheduled_room_event && talk.finished() &&
        activity.state()==RoomActivityPhase::State::calendar) {
        if (!rng) return false;
        register_live_day();
    }
    if (!actor_departed && !actor.Advance(minute))
        throw std::runtime_error(actor.error().empty() ? "Room actor update failed" : actor.error());
    if (secondary_visible && !secondary_actor->Advance(minute))
        throw std::runtime_error(secondary_actor->error().empty() ?
                                 "Secondary room actor update failed" : secondary_actor->error());
    if (awaiting_entrance && actor.entrance_finished()) {
        awaiting_entrance=false;
        if (scheduled_room_event) StartRoomEvent();
        else {
            activity.EnterUnscheduledLoop();
            introduction_done=true;
        }
    }
    if (const auto light = actor.lamp_write()) {
        if (*light) {
            lamp_time = 0; // 707C seeks the LIGHT_ON control to zero.
        } else {
            // 7048 -> 709C -> 72B8 selects the current seasonal track
            // and seeks it to the source hour, minute and second.
            season = RoomSolarSeason(clock[5], clock[4]);
            light_time = clock[3] * 216000 + clock[2] * 3600 + clock[1] * 60;
        }
    }
    if (const auto value = actor.game28_write())
        activity_flag = *value != 0;
    if (!switching && radius == std::hypot(240.5f, 136.5f)) {
        effects.insert(effects.end(), actor.sounds().begin(), actor.sounds().end());
        if (secondary_visible)
            effects.insert(effects.end(), secondary_actor->sounds().begin(), secondary_actor->sounds().end());
    }
    if (profile && !actor_departed && !switching) {
        // (12,4) runs in main case 1 with a non-NIL G9[8]. The sender
        // can be actor zero. The same check applies in a settled outing.
        if (input_gate.camera_requested() && introduction_done && talk.has_letter_sender() &&
            !scheduled_room_event && !scheduled_camera_held && !awaiting_entrance &&
            !menu.active() && !word_open && !pending_scene && travel_cover==TravelCover::inactive &&
            activity.state()!=RoomActivityPhase::State::ordinary &&
            activity.state()!=RoomActivityPhase::State::other_source_path && camera.room_motion!=162)
            camera.SetFollow(!camera.follow);
        if (last_travel_command && actor.command_ready()) {
            DepartureEvent("ready", {{"command",int(*last_travel_command)},
                                     {"posture",int(actor.source_field50())},
                                     {"television",int(activity_flag)},{"lamp",int(actor.light_on())}});
            last_travel_command.reset();
        }
        talk.SetCalendarMinute(minute);
        talk.SetRoomDay(activity.day_number());
        talk.SetOutingEnvironment(activity_flag, actor.light_on(), RoomPeriod(season, clock[3], clock[2]),
                                  camera.mode == RoomCameraState::Mode::approaching || camera.mode == RoomCameraState::Mode::close);
        talk.SetOutingActorFlags(actor.source_field5c(), actor.source_flag25a());
        talk.SetActorField50(int(actor.source_field50()));
        const bool answer_was_ready = talk.answer_interactive();
        const unsigned previous_answer = talk.answer_cursor();
        if (talk.AdvanceGiftRoulette(effects)) {
            const auto& wheel=*talk.gift_roulette();
            DepartureEvent("meeting-gift-stopped",{{"event",36},{"seat",wheel.target()},{"ticks",int(wheel.ticks())}});
        }
        talk.Step(buttons, actor.talk_ready(), actor.command_ready(), font, actor.invitation_expired(),
                  profile->actor>=1 && !talk.scheduled_room_event_active() && !talk.waiting_for_introduction()
                      ? std::nullopt : std::optional<bool>(pending_input == RoomInputEvent::during_action), rng,
                  secondary_actor && secondary_actor->command_ready());
        if (const auto row=talk.TakeCardInterviewReturn()) {
            // NEKO 8D195 records this after the local questions have used the RNG.
            if (!rng) throw std::logic_error("Missing card diary random source");
            topics.messages().RememberCardMeeting(talk.vocabulary().FriendCard(*row),*rng);
            DepartureEvent("meeting-card-interview",{{"row",int(*row)}});
        }
        if (talk.TakeVisitorContact()) {
            if (const auto boundary=topics.RecordVisitorContact(minute,rng))
                conversation.Boundary(boundary);
            else DepartureEvent("visitor-contact",{{"contacts",int(topics.total_contacts())}});
        }
        // The channel closes as soon as the result is committed. Only
        // the display can finish its pending seat animation afterwards.
        if (shiritori_board && !shiritori && meeting_result_ticks) shiritori_board->Advance(effects);
        if (const auto meeting=talk.meeting_request()) UpdateMeeting(*meeting,buttons,minute,rng);
        if (talk.scheduled_room_event_active() && talk.answer_interactive() && !answer_was_ready)
            DepartureEvent("scheduled-room-choice", {{"count",int(talk.answer_options().size())}});
        if (conversation.snapshot().argument == 2 && talk.answer_interactive() &&
            (!answer_was_ready || previous_answer != talk.answer_cursor())) {
            DepartureEvent("friends-ask", {{"cursor",int(talk.answer_cursor())},
                                            {"count",int(talk.answer_options().size())}});
            departure_events.back().text = talk.answer_options();
        }
        friends_banner.Step();
        for (const auto selection : talk.TakeScheduledActorSelections()) {
            if (scene && conversation.snapshot().topic_pc==outing_gift_entries.at(profile->actor) && !secondary_visible)
                LoadScheduledCompanion();
            if (!secondary_actor) throw std::logic_error("Scheduled actor selection has no secondary actor");
            secondary_visible=true; // GAME37 writes the secondary model's visibility byte on either selection.
            DepartureEvent("scheduled-actor-selection", {{"record",int(selection)}});
        }
        if (const auto deadline=talk.TakeScheduledActivityDeadline()) activity.SetAmbientDeadline(*deadline);
        scheduled_camera=talk.TakeScheduledCamera();
        if (scheduled_camera) scheduled_camera_held=*scheduled_camera==3; // 23580 -> 8490 holds the current view.
        if (const auto requests=talk.scheduled_diaries(); !requests.empty()) {
            if (!rng) throw std::runtime_error("Missing scheduled diary selector RNG");
            const auto event=scheduled_room_event==7?"letter-diary-staged":
                             scheduled_room_event==6?"return-diary-staged":"farewell-diary-staged";
            talk.FinishScheduledDiary(StageDiary(requests,*rng,event));
        }
        if (scheduled_room_event==3 || scheduled_room_event==5) {
            const auto writes=talk.TakeScheduledStayWrites();
            if (writes[0] || writes[1]) {
                auto stay=activity.ProgressionSaveWords();
                for (unsigned i=0;i<stay.size();++i)
                    if (writes[i]) stay[i].word=0x20000000u|*writes[i];
                activity.RestoreProgressionSaveWords(stay);
                DepartureEvent("scheduled-stay-written",{{"last_day",int(stay[0].word&0x0fffffffu)},
                                                          {"return_day",int(stay[1].word&0x0fffffffu)}});
            }
            if (talk.TakeScheduledMenuRestriction()) {
                const auto before=save_profile.RoomMenuMode();
                save_profile.RestrictRoomMenus();
                DepartureEvent("scheduled-menu-restriction",{{"event",int(*scheduled_room_event)},
                                                           {"before",int(before)},
                                                           {"after",int(save_profile.RoomMenuMode())}});
            }
            if (const auto open=talk.TakeOutingWipe()) {
                travel_cover=*open ? TravelCover::opening : TravelCover::closing;
                // Start the Windows music envelope with the final GAME7.
                // Even at maximum volume its 32 steps fit inside the wipe.
                if (!*open) fade_music=true;
            }
            AdvanceFarewell();
            if (talk.TakeFarewellComplete()) {
                DepartureEvent("scheduled-farewell-complete", {{"event",int(*scheduled_room_event)},
                               {"day",activity.day_number()},{"site",int(talk.farewell_sites().reset)}});
                scheduled_room_event.reset();
                if (!credits) throw std::runtime_error("Farewell did not prepare the staff list");
                credits->Begin();
                return true;
            }
        }
        if (const auto show = talk.TakeScheduledNavigation()) {
            friends_banner.SetNavigation(*show);
            DepartureEvent("scheduled-navigation", {{"show",int(*show)}});
        }
        if (const auto show = talk.TakeFriendsBanner()) {
            friends_banner.Set(*show);
            DepartureEvent("friends-banner", {{"show",int(*show)}});
        }
        actor.SetMood(talk.mood());
        if (!talk.error().empty())
            throw std::runtime_error(talk.error());
        if (talk.scheduled_room_event_active() && talk.ordinary_frontier())
            throw std::runtime_error("Unsupported scheduled room procedure "+std::to_string(*talk.ordinary_frontier()));
        if (talk.TakeFirstDayDiaryRequest()) {
            if (!rng) throw std::logic_error("Missing first-day diary selector RNG");
            const auto diary_name=profile->actor==1 || profile->actor==3 ? profile->nickname.text() : profile->player.text();
            if (diary.RecordFirstDay(topics.messages(), *rng, diary_name, clock[6], clock[5], clock[4])) {
                StageDiaryRows();
                RecordTable("diary-staging-written", topics.messages().SaveTable(), {{"root",26}});
                DepartureEvent("diary-created", {{"year",int(clock[6])},{"month",int(clock[5])},
                                                 {"day",int(clock[4])},{"hour",int(clock[3])}});
                departure_events.back().text = {std::string(profile->player.text())};
            }
        }
        for(const auto topic : talk.TakeTopicEnqueues()) {
            if (profile->actor) named_pending_topics.Enqueue(topic);
            else topics.Enqueue(topic);
        }
        if (talk.consumed())
            effects.push_back({5, 0, 4, 128, true}); // 1D05C
        for (const auto sound : talk.TakeEffects())
            effects.push_back({5, 0, sound, 128, false});
        if (const auto sound = talk.TakeScheduledSound())
            effects.push_back(*sound);
        if (talk.TakeOutingInterrupt() && !actor.InterruptCommand())
            throw std::runtime_error("Outing actor interrupt failed");
        for (unsigned record=0; record<2; ++record) {
            if (const auto command=talk.TakeScheduledActorCommand(record)) {
                auto& command_actor=record ? secondary_actor.value() : actor;
                if (!command_actor.Request(*command))
                    throw std::runtime_error("Unimplemented scheduled actor request "+std::to_string(*command));
                DepartureEvent("scheduled-actor-command", {{"command",int(*command)},{"record",int(record)}});
            }
        }
        if (const auto command = talk.actor_command()) {
            const auto posture=actor.source_field50();
            if (!actor.Request(*command)) throw std::runtime_error("Unimplemented room actor request " + std::to_string(*command));
            if(suspended_actor) {
                const auto xy=actor.position();
                DepartureEvent("meeting-stage-command",{{"command",int(actor.command())},
                                                         {"x",int(xy[0])},{"y",int(xy[1])}});
            }
            if (talk.outing_descriptor() && conversation.snapshot().running &&
                (conversation.snapshot().argument == 3 || conversation.snapshot().argument == 4 ||
                 talk.visiting_place() || conversation.snapshot().topic_pc==home_invitation_entries.at(profile->actor))) {
                last_travel_command = command;
                camera.room_motion = *command;
                DepartureEvent("task", {{"command",int(*command)},
                                        {"posture",int(posture)},{"mood",talk.mood()},
                                        {"television",int(activity_flag)},{"lamp",int(actor.light_on())}});
            }
        }
        if (const auto modulus = talk.random_requested()) {
            if (!rng || !*modulus)
                throw std::runtime_error("Room script requested RNG without a positive bound");
            talk.SupplyRandom(rng->NextC3234() % *modulus);
        }
        if (talk.word_entry_requested()) UpdateWordEntry(buttons, font);
        if (talk.gift_requested()) {
            if (!rng)
                return false;
            const unsigned choice = rng->NextC3234() % 5;
            const auto date = recovered::CalendarBcdDate68FE0(SignedTimeOperand(minute));
            gift_slot = inventory.AwardGiftOnDate(profile->actor, choice, profile->nickname.text(), date);
            if (const auto* gift = inventory.slot_item(gift_slot))
                RecordTable("gift-received", inventory.SaveRow(gift_slot),
                            {{"slot",gift_slot},{"id",gift->id}});
            talk.SupplyGift(gift_slot);
        }
        if (talk.choosing_visitor()) SwitchTo(View::friends);
        if (talk.gift_view_requested()) SwitchTo(View::inventory);
        if (const auto wanted = talk.inventory_requested()) {
            gift_slot = *wanted;
            SwitchTo(View::inventory);
        }
    }
    bool return_wide = profile && profile->actor>=1 && talk.wide_camera_requested();
    const bool named_outing=(alternate || robo) && !actor_departed && !switching && introduction_done &&
                            !scheduled_room_event && rng && talk.has_named_outings() &&
                            HandleNamedOuting(minute,RoomPeriod(season,clock[3],clock[2]),*rng);
    if ((alternate || robo) && !actor_departed && !switching && !named_outing) {
        if (!rng) return false;
        const auto period=RoomPeriod(season,clock[3],clock[2]);
        if (const auto counted=talk.TakeScheduledReturn()) {
            if (const auto boundary=topics.FinishExternalContact(minute,*counted,rng))
                throw std::runtime_error("Unsupported scheduled cleanup procedure "+std::to_string(boundary));
            named_cleanup_minute=minute;
            input_gate.FinishAction();
            activity.ReturnToRoom(minute,talk.mood(),*rng);
            introduction_done=true;
            return_wide=true;
            if (scheduled_room_event==0) conversation.Finish();
            DepartureEvent("scheduled-room-return", {{"event",int(scheduled_room_event.value())},{"day",activity.day_number()}});
            scheduled_room_event.reset();
        } else if (scheduled_room_event) {
            // The pending source callback owns the scene until its enclosing return.
        } else if (return_wide && !talk.ordinary_source_return()) {
            // The welcome and a completed introduction both request the
            // wide camera. Only the latter still owns a menu conversation.
            introduction_done=(talk.ProgressFlagWords()[0].word&1)!=0;
            if (introduction_done) {
                topics.FinishIntroduction(minute);
                if (alternate) input_gate.FinishAction();
            }
            if (robo) talk.vocabulary().BeginConversation();
            named_cleanup_minute=minute;
            activity.ReturnToRoom(minute,talk.mood(),*rng);
        } else if (talk.ordinary_source_return()) {
            const bool counted=conversation.snapshot().argument==0 || talk.counted_contact();
            if (const auto boundary=topics.FinishExternalContact(minute,counted,rng))
                throw std::runtime_error("Unsupported named contact cleanup "+std::to_string(boundary));
            // Re-arm from the selector's original minute after an accepted reply.
            if (named_hour_topic) named_next_hour_topic=SignedTimeOperand(*named_hour_topic+180);
            named_hour_topic.reset();
            named_cleanup_minute=minute; // 6B801 stamps CT CADF after the contact finishes.
            talk.vocabulary().BeginConversation(); // 6B7F5 -> 0FD1
            conversation.Finish();
            input_gate.FinishAction();
            const auto arg=conversation.snapshot().argument;
            activity.ReturnToRoom(minute,talk.mood(),*rng,
                                  (arg<7 && arg!=2) || talk.friends_reset_contact_timer());
            return_wide=true;
            if (robo) DepartureEvent("robo-contact-return", {{"site",0x6b7f3},{"contacts",int(topics.total_contacts())}});
            else DepartureEvent("named-contact-return",{{"contacts",int(topics.total_contacts())}});
        } else if (introduction_done && (pending_input==RoomInputEvent::ordinary ||
                   pending_input==RoomInputEvent::teaching || pending_input==RoomInputEvent::friends_action)) {
            const auto argument=pending_input==RoomInputEvent::friends_action ? FriendsArgument(last_menu_result) :
                                pending_input==RoomInputEvent::teaching ? 1u : 0u;
            const bool started=activity.BeginOrdinary();
            if (started && conversation.BeginNamedContact(profile->actor,argument)) {
                if (pending_input==RoomInputEvent::friends_action)
                    DepartureEvent("friends-choice", {{"result",last_menu_result},{"argument",int(argument)}});
                // The four companion scripts play GAME73(0,4,128) when
                // accepting an ordinary call. Menu actions have their own SE.
                if (!argument) effects.push_back({5,0,4,128,true});
                input_gate.RequestAction();
                UpdateNamedConversation(minute,period,*rng);
            } else {
                if(started) activity.ResumeRoomTurn();
                input_gate.ReleaseUnavailableContact();
            }
        } else if (activity.state()==RoomActivityPhase::State::ordinary) {
            UpdateNamedConversation(minute,period,*rng);
        } else if (introduction_done) {
            AdvanceRoomActivity(minute,period,*rng);
        }
    }
    if (profile && profile->actor == 0 && !actor_departed && !switching) {
        if (!rng) return false;
        const auto period = RoomPeriod(season, clock[3], clock[2]);
        HandleTravel(period, *rng);
        if (const auto scheduled_return=talk.TakeScheduledReturn()) {
            const auto boundary=topics.FinishExternalContact(minute,*scheduled_return,rng);
            if (boundary)
                throw std::runtime_error("Unsupported scheduled cleanup procedure "+std::to_string(boundary));
            input_gate.FinishAction();
            activity.ReturnToRoom(minute,talk.mood(),*rng);
            introduction_done=true;
            return_wide=true;
            if (scheduled_room_event==0) conversation.Finish();
            DepartureEvent("scheduled-room-return", {{"event",int(scheduled_room_event.value())},{"day",activity.day_number()}});
            scheduled_room_event.reset();
        } else if (scheduled_room_event) {
            // Including row zero, the scheduled wrapper owns the invitation and its return.
        } else if (talk.wide_camera_requested() || talk.ordinary_source_return()) {
            introduction_done = true;
            unsigned boundary = 0;
            if (talk.ordinary_source_return()) {
                const unsigned argument = conversation.snapshot().argument;
                if (argument == 3 && !scene && !talk.TakeOutingRoomRequest())
                    throw std::logic_error("Outing returned without a current-room request");
                if ((argument == 3 && scene != 0) || argument == 4) {
                    if (pending_scene || (argument == 4 && scene != 0))
                        throw std::logic_error("Outing caller returned before its scene was adopted");
                    report_control = true;
                }
                boundary = topics.FinishConversation(minute, argument == 0 || talk.counted_contact(), rng);
                if (boundary) conversation.Boundary(boundary);
                else conversation.Finish();
            } else {
                topics.FinishIntroduction(minute);
            }
            if (!boundary) {
                talk.vocabulary().BeginConversation(); // 8D934 before return to room
                input_gate.FinishAction(); // GAME3 in 8D932(false)
                const auto argument = conversation.snapshot().argument;
                const bool reset_timer = !talk.ordinary_source_return() || argument < 2 ||
                                         ((argument == 2 || (argument >= 7 && argument <= 9)) &&
                                          talk.friends_reset_contact_timer());
                activity.ReturnToRoom(minute, talk.mood(), *rng, reset_timer);
                return_wide = true;
            }
        } else if (pending_input == RoomInputEvent::ordinary || pending_input == RoomInputEvent::teaching ||
                   pending_input == RoomInputEvent::outing || pending_input == RoomInputEvent::return_home ||
                   pending_input == RoomInputEvent::friends_action) {
            unsigned argument = 0;
            switch (pending_input) {
            case RoomInputEvent::teaching: argument = 1; break;
            case RoomInputEvent::friends_action: argument = FriendsArgument(last_menu_result); break;
            case RoomInputEvent::outing: argument = 3; break;
            case RoomInputEvent::return_home: argument = 4; break;
            default: break;
            }
            if (conversation.Begin(argument)) {
                if (pending_input == RoomInputEvent::friends_action)
                    DepartureEvent("friends-choice", {{"result", last_menu_result},{"argument",int(argument)}});
                if (activity.BeginOrdinary()) {
                    if (!argument) effects.push_back({5,0,4,128,true}); // 8D507
                    input_gate.RequestAction(); // 8DA44 -> 8D4CC(2,0)
                    UpdateConversation(minute, period, *rng);
                } else {
                    // The manager delivered (0,0), but this VM is no longer
                    // executing the admitted ambient branch.
                    conversation.Boundary(activity.alternate_pc() ? activity.alternate_pc() : 0x8da35);
                }
            }
        } else if (activity.state() == RoomActivityPhase::State::ordinary) {
            UpdateConversation(minute, period, *rng);
        } else {
            AdvanceRoomActivity(minute,period,*rng);
            if (activity.state() == RoomActivityPhase::State::return_home && conversation.Begin(4) && activity.BeginOrdinary()) {
                input_gate.RequestAction();
                UpdateConversation(minute,period,*rng);
            }
        }
    }
    // The action returns at 8E02B, 6BEEC, 67DCF, 6BFA4 and 6BDB7 have
    // a separate daily check after cleanup and before the next room turn.
    if (!actor_departed && activity.state()==RoomActivityPhase::State::calendar_after_action) {
        if (!rng) return false;
        register_live_day();
    }
    const auto secondary_pair=secondary_visible ? secondary_actor->scene_pair_requested() : -1;
    const auto pair = secondary_pair >= 0 ? secondary_pair : actor.scene_pair_requested();
    if (pair>=0 && !ApplySceneControl(scene,unsigned(pair),room_objects,destination))
        throw std::runtime_error("Invalid destination object command");
    if (!scheduled_camera_held)
        camera.Move(suspended_actor ? suspended_actor->position() : actor.position(),
                    actor.zoom_requested() || conversation.close_camera() || scheduled_camera==1u,
                    return_wide || departure_wide || conversation.wide_camera() || scheduled_camera==0u,
                    scheduled_camera==2u, scene!=0);
    if (camera.follow!=following_before)
        DepartureEvent("room-camera", {{"follow",int(camera.follow)},{"scene",int(scene)},
                       {"fov",int(camera.fov)},{"x",int(camera.x)},{"z",int(camera.z)}});
    departure_wide = false;
    const auto* roulette=talk.gift_roulette();
    const bool present=suspended_actor && meeting_mode==MeetingMode::gifts;
    const auto* card_display=card_view && talk.card_phase()!=RoomTalkState::CardPhase::closed
        ? &*card_view : nullptr;
    auto fov=camera.fov;
    auto view=RoomCamera(camera.x,camera.z,fov);
    if(card_display) {
        if(!font || actor_departed || secondary_visible)
            throw std::runtime_error("Missing card presentation owner");
        // 41ED8 chooses preset 1. Keep the meeting pose separate from
        // the actor's permanent room coordinates.
        const auto& eye=card_display->eye();
        fov=card_display->fov();
        view=RoomCamera(eye[0],eye[2],fov,-eye[1]);
        // ASC266 has already placed and turned the actor at point 341.
    }
    if (present) {
        if (!roulette_gui || !font || actor_departed || secondary_visible)
            throw std::runtime_error("Missing gift presentation owner");
        // 43DF0 and 43E18 select the participant's view. ASC 272 places
        // the live speaker in front of PRESENT without moving the room.
        const auto& eye=roulette_gui->camera(profile->actor);
        fov=roulette_gui->fov();
        view=RoomCamera(eye[0],eye[2],fov,-eye[1]);
        actor.SetPresentationPose(roulette_gui->speaker_pose());
    }
    const unsigned seasonal_clip = actor.light_on() ? 11 : 4 + season;
    const auto time = actor.light_on() ? lamp_time : light_time;
    std::vector<std::pair<unsigned, std::uint32_t>> clips{{seasonal_clip, time}};
    room_objects.Append(clips);
    if (!scene && scene_models.bound()) scene_models.UpdateClocks(clock);
    RoomLighting lighting;
    RoomDrawQueue layers;
    lighting.queue=&layers;
    const bool measuring = report_view && travel_cover == TravelCover::inactive && !switching &&
                           radius == std::hypot(240.5f,136.5f);
    const auto draw_scene = [&](bool* changed = nullptr) {
        if (card_display) return card_display->DrawBackground(vram,offset);
        if (present) return roulette ? roulette_gui->Draw(*roulette,*font,vram,offset)
                                     : roulette_gui->DrawBackground(vram,offset);
        const auto draw_destination = [&](const auto& model) {
            return model.Draw(view,vram,offset,lighting,changed) &&
                   signs.Draw(model.Background(),model.main_clips(),view,lighting,vram,offset);
        };
        if (scene == 12) return draw_destination(roof);
        if (scene) return draw_destination(destination);
        if (scene_models.bound()) {
            if (!scene_models.Draw(background, clips, view, vram, offset, &lighting)) return false;
        } else {
            for (const auto &decoration : decorations)
                if (!decoration.Draw({}, identity, view, vram, offset, &lighting)) return false;
        }
        const bool ok = changed || lighting.shadows
            ? background.Draw(clips, identity, view, vram, offset, &lighting)
            : background.DrawBackground(clips, view, vram, offset, lighting, background_cache);
        return ok && (!scene_models.bound() || scene_models.DrawGifts(background, clips, view, vram, offset, &lighting));
    };
    bool drawn = false;
    if (scene == 12) {
        if (!roof.PrepareFrame(season,light_time,lighting)) return false;
    } else if (scene) {
        if (!destination.PrepareFrame(season,light_time,lighting)) return false;
    } else lighting = background.Lighting(clips);
    if (!draw_scene(measuring ? &drawn : nullptr)) return false;
    if (!scene && measuring) {
        for (std::size_t i=offset; i<offset+pixels*4 && !drawn; i+=4)
            drawn = vram[i] || vram[i+1] || vram[i+2];
    }
    if (measuring && drawn) {
        DepartureEvent("view", {{"scene",int(scene)},{"drawn",1},{"wipe",0}});
        report_view = false;
    }
    const auto draw_actors = [&] {
        // Keep the room in view until ASC266 releases the waiting script.
        const auto& visible=suspended_actor && !card_display && !present ? *suspended_actor : actor;
        if (!actor_departed && !visible.Draw(view,vram,offset,&lighting))
            throw std::runtime_error("Room actor draw failed");
        if (secondary_visible && !secondary_actor->Draw(view,vram,offset,&lighting))
            throw std::runtime_error("Secondary room actor draw failed");
    };
    if (!card_display && !present && (!actor_departed || secondary_visible) && shadows.Begin(lighting))
        lighting.shadows = &shadows;
    draw_actors();
    // The usual lists, including +4, precede the stencil build at 8E75C.
    // The +12 backdrop effects run after the shadow state has been reset.
    if (!layers.Draw(vram,offset,nullptr,4)) return false;
    lighting.queue=nullptr;
    if (lighting.shadows && shadows.Resolve(vram,lighting)) {
        RoomDrawQueue receivers;
        lighting.queue=&receivers;
        if (!draw_scene()) return false;
        draw_actors();
        if (!receivers.Draw(vram,offset,nullptr,4,shadows.mask())) return false;
        lighting.queue=nullptr;
    }
    if (!layers.Draw(vram,offset,nullptr)) return false;
    if (scene == 12) roof.Advance();
    else if (scene) destination.Advance();
    else if (scene_models.bound()) scene_models.AdvanceGifts();
    DrawMotionEffects(view,vram,offset);
    if (card_display && !card_display->Draw(*font,vram,offset))
        throw std::runtime_error("Card presentation draw failed");
    if (present && talk.gift_opening()) {
        talk.SignalGiftOpening();
        DepartureEvent("meeting-gift-preview",{{"event",32}});
    }
    if (!card_display && !present && !friends_banner.Draw(vram, offset))
        throw std::runtime_error("Room navigation banner draw failed");
    if (profile && talk.prompt_visible()) {
        prompt_frame = std::min(8u, prompt_frame + 1);
        if (!talk_gui.DrawPrompt(vram, offset, prompt_frame))
            return false;
    } else
        prompt_frame = 0;
    if (profile && talk.visible()) {
        if (!font)
            throw std::runtime_error("Missing room conversation font");
        if(talk.secondary_speaker() && (!secondary_visible || !secondary_actor))
            throw std::runtime_error("Missing secondary room speaker");
        const auto& speaker=talk.secondary_speaker() ? *secondary_actor : actor;
        const auto xy = speaker.draw_position();
        RoomSpeechPlacement placement;
        placement.style=talk.message_style();
        std::array<float, 3> body;
        if (!speaker.SpeechAnchor(body))
            throw std::runtime_error("Missing room conversation actor anchor");
        if (!RoomTalkRenderer::Project(view, fov, body, {xy[0], xy[1], 0}, placement, talk.rows()))
            throw std::runtime_error("Room conversation anchor projection failed");
        std::vector<RoomTextLine> text;
        for (const auto &line : talk.lines())
            text.push_back({line, float(text.size() * 18) - talk.scroll(), 0});
        if (!talk_gui.DrawMessage(placement, talk.appearance(), text, vram, offset,
                                  [&](const RoomTextLine &line, int left, int top, int width, int height) {
                                      DrawUiText(line.cp932, left + int(line.x), top + int(line.y), *font,
                                                 vram, offset, {85, 47, 13}, 1.f,
                                                 {left, top, left + width, top + height});
                                  }, talk.cols(), talk.rows()))
            throw std::runtime_error("Room conversation balloon draw failed");
    }
    if (talk.answer_visible() &&
        (!font || !answer_gui.Draw(talk.answer_options(), talk.answer_cursor(), talk.answer_frame(),
                                   talk.answer_closing(), *font, vram, offset, talk.answer_ticks())))
        throw std::runtime_error("Room conversation answers draw failed");
    if (word_open && (!softkey || !(talk.visitor_phone_requested()
            ? font && phone_editor.Draw(*softkey, *font, vram, offset)
            : word_entry.Draw(*softkey, vram, offset, font))))
        throw std::runtime_error("Missing room word-entry SOFTKEY renderer");
    const bool gifts=meeting_mode==MeetingMode::gifts;
    if (font && (shiritori_intro || shiritori)) {
        if (shiritori_intro || shiritori->state()==ShiritoriState::waiting) {
            DrawRoomNotice(*font,vram,offset,{"Waiting for another player","","Esc: return to room"});
        } else if (!shiritori_board || !shiritori_board->Draw(shiritori_result,shiritori->can_cancel(),*font,vram,offset))
            throw std::runtime_error("Shiritori board draw failed");
    } else if (font && record_exchange && record_exchange->state()!=RecordExchangeState::complete && !roulette) {
        const bool waiting=record_exchange->state()==RecordExchangeState::waiting;
        DrawRoomNotice(*font,vram,offset,{waiting ? "Waiting for another player" :
                       gifts ? "Exchanging gifts" : "Exchanging cards",
                       "Choose the same place on this network.","Esc: return to room"},
                       gifts ? NoticePosition::above_gift : NoticePosition::below_card);
    } else if (font && active_meeting && talk.card_phase()==RoomTalkState::CardPhase::consent) {
        if(story_review.open) story_review.Draw(*font,vram,offset);
        else {
            const char* heading=!talk.HasCardStory() ? "Include your phone number?" :
                story_review.include ? "Phone number?   Story: Yes [Up]" : "Phone number?   Story: No [Up]";
            DrawRoomNotice(*font,vram,offset,{heading,share_phone ? "No     [Yes]" : "[No]     Yes",
                           "Left/Right   Send [Enter]   Back [Esc]"}, NoticePosition::below_card);
        }
    } else if (font && meeting_result_ticks) {
        --meeting_result_ticks;
        if (meeting_received && meeting_mode==MeetingMode::shiritori) {
            if (!shiritori_board || !shiritori_board->Draw(shiritori_result,false,*font,vram,offset))
                throw std::runtime_error("Shiritori result board draw failed");
            if (!meeting_result_ticks) shiritori_board.reset();
        } else if (meeting_mode==MeetingMode::shiritori && shiritori_incompatible) {
            DrawRoomNotice(*font,vram,offset,{"Incompatible Shiritori players",
                           "Check the game versions and names.",""});
        } else if (meeting_mode==MeetingMode::shiritori) {
            DrawRoomNotice(*font,vram,offset,{"The word game ended",
                           "Check the connection and game versions.","No score was recorded."});
        } else {
            DrawRoomNotice(*font,vram,offset,{meeting_received ? "Friend card received" : "The meeting ended",
                           meeting_received ? "Open the friend notebook to see the card." : "Nothing was exchanged.",""});
        }
    }
    if(card_view) card_view->AdvanceCover(talk.card_phase()==RoomTalkState::CardPhase::closing,vram,offset);
    room_objects.Advance(background);
    if (actor.light_on())
        lamp_time = std::min(lamp_time + 160, background.Duration(11));
    // 89ACC with delta 160 and seasonal speed 30 advances one DAK time unit.
    light_time = (light_time + 1) % (24u * 216000);
    return true;
}

void PostProfile::Data::DrawMotionEffects(const std::array<float,16>& view,
                                          std::vector<std::uint8_t>& vram, std::size_t offset) {
    const auto add = [&](const ColdRoomActor& source) {
        for (const auto& spawn : source.effect_spawns()) {
            if (motion_effects.Spawn(media,spawn))
                DepartureEvent("room-motion-effect",{{"resource",int(spawn.resource)},{"command",int(source.command())}});
        }
    };
    add(actor);
    if (secondary_visible) add(*secondary_actor);
    const auto finished=motion_effects.Draw(view,vram,offset);
    for (unsigned resource=1;resource<finished.size();++resource) {
        if (finished[resource])
            DepartureEvent("room-motion-effect-finished",{{"resource",int(resource)},{"count",int(finished[resource])}});
    }
}

void PostProfile::Data::UpdateWordEntry(std::uint32_t buttons, const recovered::PackageView* font) {
    using Phase = RoomWordEntry::Phase;
    // The guest uses the same direct digit keypad as the profile. Keep
    // this draft separate from both the player and the word converter.
    if (talk.visitor_phone_requested()) {
        if (word_open) phone_editor.Step(buttons);
        else {
            phone_editor.OpenPhone({}, buttons, directions.samples());
            word_open = true;
        }
        ReceiveWordEntrySounds();
        if (const auto& number = phone_editor.result()) {
            talk.FinishWordEntry(*number, {});
            word_open = false;
        }
        return;
    }
    if (word_open) {
        word_entry.Step(buttons, font);
    } else {
        if (auto& initial = talk.keyboard_initial_reading(); initial)
            word_entry.OpenReading(*initial, buttons, true, directions.samples());
        else
            word_entry.Open(buttons, directions.samples());
        word_open = true;
    }
    ReceiveWordEntrySounds();
    switch (word_entry.phase()) {
    case Phase::closed_empty:
    case Phase::closed_word:
        if (conversation.snapshot().argument == 2) {
            DepartureEvent("friends-word", {{"empty",int(word_entry.written().empty())}});
            departure_events.back().text = {word_entry.written(),word_entry.reading()};
        }
        talk.FinishWordEntry(word_entry.written(), word_entry.reading());
        word_open = false;
        break;
    case Phase::timed_out:
        conversation.Boundary(0x20fb8);
        break;
    case Phase::character_input:
        conversation.Boundary(word_entry.boundary_pc());
        break;
    default:
        break;
    }
}

void PostProfile::Data::OpenTopic(const RoomEventSelection& selection) {
    if (scene && conversation.snapshot().argument==0) {
        const auto place=talk.contact_location();
        DepartureEvent("contact-topic", {{"place",int(place.descriptor_id)},{"kind",int(place.kind)},
            {"location_check",int(topics.last_location_check())},{"topic",int(selection.topic_pc.value_or(0))},
            {"boundary",int(selection.boundary_pc)}});
    }
    if (selection.greeting) {
        if (!talk.BeginContactGreeting()) conversation.Boundary(0x7d4cc);
    } else if (selection.topic_pc) {
        conversation.Play(*selection.topic_pc);
        const bool started = *selection.topic_pc == 0x8dba ? talk.BeginTeaching()
                           : *selection.topic_pc == 0x12f39 ? talk.BeginHomeInvitation()
                           : *selection.topic_pc == 0x12c61 ? talk.BeginOutingGift(inventory)
                           : talk.BeginOrdinaryTopic(selection);
        if (!started) conversation.Boundary(*selection.topic_pc);
    } else if (selection.finished) {
        if (!talk.BeginOrdinaryFarewell()) conversation.Boundary(0x899f9);
    } else {
        conversation.Boundary(selection.boundary_pc ? selection.boundary_pc : 0x89f81);
    }
}

unsigned PostProfile::Data::BeginNamedTopic(unsigned minute, recovered::RngNativeOwner& rng) {
    // ROBO 67957 increments G59D4 cumulatively. Only the separate timed
    // G59CF counter is tested at 6795E. 67D3A admits later conversations.
    if (conversation.snapshot().argument==0 && activity.day_number()<1)
        return named_selectors.at(profile->actor-1).entry;
    talk.SetMood(0);
    actor.SetMood(0);
    // Each named script checks its own cleanup time before clearing word marks.
    if (SignedTimeOperand(minute)-SignedTimeOperand(named_cleanup_minute)>=5)
        return talk.BeginContactGreeting() ? 0 : talk.greeting_entry();
    return StartNamedTopicSelection(minute,rng);
}

unsigned PostProfile::Data::StartNamedTopicSelection(unsigned minute, recovered::RngNativeOwner& rng) {
    const bool robo=profile->actor==1;
    if (conversation.snapshot().argument==1) {
        constexpr unsigned callers[]{0,0x6bdfd,0x67ce0,0x6beb5,0x6bcc8};
        talk.vocabulary().BeginConversation();
        const auto lesson=talk.lesson_entry();
        conversation.Play(lesson);
        DepartureEvent(robo ? "robo-contact-topic" : "named-contact-topic",
                       {{"topic",int(lesson)},{"row",-1},{"site",int(callers[profile->actor])}});
        named_hour_topic.reset();
        return talk.BeginTeaching() ? 0 : lesson;
    }
    if (!robo && !talk.has_contact_catalog()) {
        const auto topic=talk.named_contact_entry();
        conversation.Play(topic);
        if (!talk.BeginNamedContact()) return topic;
        DepartureEvent("named-contact-topic",{{"topic",int(topic)}});
        return 0;
    }
    talk.vocabulary().BeginConversation(); // 67904 -> 0FD1
    named_hour_topic.reset();
    topics.SetStayDay(activity.day_number(),activity.last_day(),talk.progress_flags());
    named_topic_stage=NamedTopicStage::penultimate;
    if (const auto queued=named_pending_topics.Pop(rng)) {
        conversation.Play(*queued);
        DepartureEvent(robo?"robo-contact-topic":"named-contact-topic",
                       {{"topic",int(*queued)},{"row",-1},{"site",int(named_selectors.at(profile->actor-1).queue)}});
        return talk.BeginOrdinaryTopic(*queued,true) ? 0 : *queued;
    }
    return ChooseNamedTopic(minute,rng);
}

RoomContactLocation PostProfile::Data::ContactLocation() {
    auto location=talk.contact_location();
    location.stamp_transfer_minute=[this](std::uint32_t now){ talk.StampContactLocation(now); };
    location.current_minute=[this]{ return CurrentMinute(); };
    location.current_destination_id=[this]{ return talk.contact_location().descriptor_id; };
    location.select_home_offer=[this](unsigned mode,recovered::RngNativeOwner& owner) {
        return talk.SelectHomeInvitation(mode,RoomPeriod(season,clock[3],clock[2]),owner);
    };
    return location;
}

unsigned PostProfile::Data::ChooseNamedTopic(unsigned minute, recovered::RngNativeOwner& rng) {
    const int now=SignedTimeOperand(minute);
    const auto date=recovered::CalendarBcdDate68FE0(now);
    RoomEventSelection selection;
    const auto& route=named_selectors.at(profile->actor-1);
    unsigned site=route.catalog;
    for (;;) {
        switch (named_topic_stage) {
        case NamedTopicStage::penultimate:
            named_topic_stage=NamedTopicStage::partner;
            selection=topics.SelectPenultimateTopic(rng);
            break;
        case NamedTopicStage::partner:
            named_topic_stage=NamedTopicStage::first_word;
            selection=topics.SelectPartnerTopic();
            if (selection.topic_pc) site=route.entry+0x3c;
            break;
        case NamedTopicStage::first_word: {
            named_topic_stage=NamedTopicStage::calendar;
            auto& vocabulary=talk.vocabulary();
            if (rng.NextC3234()%100<=40 &&
                vocabulary.FirstContactSpecial(route.first_filter,route.next_filter)) {
                site=route.entry+0x46;
                selection.topic_pc=introductions[profile->actor].FollowUp();
            }
            break;
        }
        case NamedTopicStage::calendar:
            named_topic_stage=NamedTopicStage::invitation;
            selection=topics.SelectCatalogTopic(date&0xffffu,false,rng); // 67BAA
            break;
        case NamedTopicStage::invitation:
            named_topic_stage=NamedTopicStage::day_class;
            selection=topics.SelectNamedTravelEvent(minute,ContactLocation(),rng);
            if(selection.boundary_pc) return selection.boundary_pc;
            if(selection.topic_pc)
                site=route.entry+(scene ? 0x98 : topics.home_offer_mode()?0x8b:0x7e);
            break;
        case NamedTopicStage::day_class:
            named_topic_stage=NamedTopicStage::alternative;
            selection=topics.SelectDayGroup(rng); // 67DF7 / 67E16
            break;
        case NamedTopicStage::alternative: {
            named_topic_stage=NamedTopicStage::fallback;
            const auto roll=rng.NextC3234()%100; // 67E24 tests this one result in order.
            if (roll<10) {
                const auto month=10*((date>>12)&15)+((date>>8)&15);
                if (month<1 || month>12) return route.month;
                selection=topics.SelectCatalogTopic(1u<<(15+month),true,rng);
            } else if (roll<20) {
                if (named_next_hour_topic<now) {
                    const auto time=recovered::CalendarBcdTime6912C(now);
                    const auto hour=10*((time>>12)&15)+((time>>8)&15);
                    selection=topics.SelectCatalogTopic(100+hour/3,false,rng);
                    if (selection.topic_pc) named_hour_topic=minute;
                }
            } else if (roll<23) {
                // 11B0 inside each actor's selector draws and marks one word.
                // An empty result returns false and continues at the fallback.
                if (talk.supports_ordinary_topic(talk.reading_entry())) {
                    selection.topic_pc=talk.reading_entry();
                    site=route.entry+0x139;
                    break;
                }
                // Old media did not include this procedure.
                auto& vocabulary=talk.vocabulary();
                const auto count=vocabulary.Candidates(route.reading_filter,0,true,talk.destination_word());
                vocabulary.FinishLookup(count ? rng.NextC3234()%count : 0);
                if (count) return route.reading_question;
            } else if (roll<58 && talk.rumors().candidates()) {
                if (!talk.supports_ordinary_topic(talk.rumor_entry())) return route.rumor;
                selection.topic_pc=talk.rumor_entry();
                site=route.entry+0x150;
                break;
            }
            break;
        }
        case NamedTopicStage::fallback:
            named_topic_stage=NamedTopicStage::exhausted;
            named_hour_topic.reset();
            selection.topic_pc=talk.named_contact_entry();
            site=route.entry+0x15e;
            break;
        case NamedTopicStage::exhausted:
            return route.entry+0x162;
        }
        if (selection.topic_pc) break;
    }

    const auto topic=*selection.topic_pc;
    conversation.Play(topic);
    DepartureEvent(profile->actor==1?"robo-contact-topic":"named-contact-topic", {{"topic",int(topic)},
       {"row",selection.selected_row ? int(*selection.selected_row) : -1},{"site",int(site)}});
    if (topic==outing_gift_entries.at(profile->actor))
        return talk.BeginOutingGift(inventory) ? 0 : topic;
    if (topic==home_invitation_entries.at(profile->actor))
        return talk.BeginHomeInvitation() ? 0 : topic;
    if (profile->actor>=2 && topic==talk.named_contact_entry())
        return talk.BeginNamedContact() ? 0 : topic;
    return talk.BeginOrdinaryTopic(selection) ? 0 : topic;
}

bool PostProfile::Data::PrepareConversation(unsigned period) {
    if (!conversation.snapshot().running) return false;
    if (talk.TakeIntroductionReturn()) conversation.ReturnToIntroduction();
    const unsigned sleep_site=RoomConversationFlow::sleep_checks.at(profile->actor);
    const auto kind=profile->actor ? scene : talk.contact_location().kind;
    const RoomConversationFrame frame{actor.light_on(),actor.source_flag25a(),actor.source_field50(),
        actor.source_field5c(),period,talk.mood(),actor.started_activity(),actor.command_ready(),kind,activity_flag};
    if (talk.ordinary_active()) {
        if (const auto* posture=talk.AdvanceWakePosture(frame)) {
            if (posture->interrupt() && !actor.InterruptCommand()) conversation.Boundary(conversation.interrupt_site());
            if (const auto command=posture->command()) {
                if (!actor.RequestConversationControl(*command)) conversation.Boundary(sleep_site+posture->site_offset());
                else DepartureEvent("wake-posture",{{"command",int(*command)}});
            }
        }
        return false;
    }
    if (const auto decision=talk.TakeSleepCheckReturn()) {
        conversation.FinishSleepCheck(decision->wake);
        DepartureEvent("sleep-check-return",{{"wake",int(decision->wake)},{"mood",frame.mood},
                                             {"response",int(decision->response.value_or(0))}});
        if (!decision->wake) {
            // 8DEFE issues GAME3 and re-enters case 1 with no cleanup,
            // contact count, farewell, rest-deadline redraw or 60-tick wait.
            input_gate.FinishAction();
            activity.ResumeRoomTurn();
            return false;
        }
    }
    if (talk.room_attention_return()) conversation.FinishAttention();
    else if (conversation.wants_attention()) return false;
    const bool roof_contact=scene!=0 && conversation.snapshot().argument==0;
    conversation.Advance(frame, [&] {
        conversation_region = SceneBackground().QueryActorRegion(actor.position());
        if (roof_contact) DepartureEvent("contact-region", {{"inside",int(conversation_region.inside)}});
        return conversation_region.inside;
    }, [&] {
        const bool arrived=actor.ConversationApproachDone();
        if (arrived && roof_contact) DepartureEvent("contact-arrived", {{"scene",int(scene)}});
        return arrived;
    });
    if (roof_contact && conversation.close_camera()) DepartureEvent("contact-zoom", {{"scene",int(scene)}});
    if (conversation.wants_sleep_check()) {
        const auto argument=conversation.snapshot().argument;
        if (!talk.BeginSleepCheck(argument)) conversation.Boundary(sleep_site);
        else DepartureEvent("sleep-check",{{"argument",int(argument)},{"mood",frame.mood}});
    } else if (conversation.wants_attention()) {
        if (!talk.BeginRoomAttentionMessage()) conversation.Boundary(talk.attention_entry());
    } else if (conversation.interrupt_requested()) {
        if (!actor.InterruptCommand()) conversation.Boundary(conversation.interrupt_site());
    } else if (auto command = conversation.actor_request()) {
        if (!actor.RequestConversationControl(*command)) conversation.Boundary(conversation.actor_request_site());
        else if (roof_contact) DepartureEvent("contact-command", {{"command",int(*command)},{"site",int(conversation.actor_request_site())}});
    } else if (conversation.start_approach()) {
        if (!actor.BeginConversationApproach(SceneBackground(),conversation_region))
            conversation.Boundary(conversation.approach_site());
        else if (roof_contact) DepartureEvent("contact-approach", {{"scene",int(scene)}});
    }
    return conversation.wants_topic();
}

void PostProfile::Data::UpdateNamedConversation(unsigned minute, unsigned period, recovered::RngNativeOwner& rng) {
    const bool robo=profile->actor==1;
    auto stop=[&](unsigned pc) {
        conversation.Boundary(pc);
        conversation.ReleaseBoundary();
        talk.ReleaseOrdinaryFrontier();
        activity.ResumeRoomTurn();
        input_gate.ReleaseUnavailableContact();
        departure_wide=true;
        DepartureEvent(robo?"robo-contact-boundary":"named-contact-boundary", {{"site",int(pc)}});
    };
    if (const auto recovery=talk.TakeContactRecovery()) {
        // The script returned to the dispatcher without completing the
        // topic. Skip the farewell, rewards and rejected-topic retry.
        conversation.UnwindContact();
        named_hour_topic.reset();
        activity.ResumeRoomTurn();
        input_gate.ReleaseUnavailableContact();
        departure_wide=true;
        DepartureEvent("named-contact-recovery",{{"site",int(*recovery)}});
        return;
    }
    if (const auto pc=talk.ordinary_frontier()) return stop(*pc);
    if (talk.TakeContactGreetingReturn()) {
        if (const auto boundary=StartNamedTopicSelection(minute,rng)) stop(boundary);
        return;
    }
    if (talk.ordinary_rejected()) {
        if (!robo && !talk.has_contact_catalog()) return stop(talk.named_contact_entry());
        DepartureEvent("named-contact-rejected", {{"topic",int(conversation.snapshot().topic_pc)}});
        named_hour_topic.reset();
        if (const auto boundary=ChooseNamedTopic(minute,rng)) stop(boundary);
        return;
    }
    const bool ready=PrepareConversation(period);
    if (const auto boundary=conversation.snapshot().boundary_pc) return stop(boundary);
    if (ready) {
        const auto argument=conversation.snapshot().argument;
        if (argument==2) {
            const auto& route=introductions[profile->actor];
            const auto entry=talk.resuming_introduction()?route.visit:route.entry;
            conversation.Play(entry);
            if(!talk.BeginFriendsIntroduction(&inventory)) stop(entry);
            return;
        }
        if (argument>=7 && argument<=9) {
            const auto entry=friends_routes[profile->actor].Exchange(argument);
            conversation.Play(entry);
            if (!talk.BeginFriendsExchange(argument,inventory)) stop(entry);
            return;
        }
        if (conversation.snapshot().argument==6) {
            conversation.Play(talk.RoomEventWrapper());
            scheduled_room_event=0;
            return StartRoomEvent();
        }
        if (const auto boundary=BeginNamedTopic(minute,rng)) stop(boundary);
    }
}

void PostProfile::Data::UpdateConversation(unsigned minute, unsigned period, recovered::RngNativeOwner& rng) {
    if (auto pc = talk.ordinary_frontier()) {
        conversation.Boundary(*pc);
        return;
    }
    if (talk.TakeContactGreetingReturn()) {
        OpenTopic(topics.ResumeAfterGreeting(clock[5],clock[4],minute,rng,
            [&] { return talk.vocabulary().FirstContactSpecial(); },
            [&] { talk.vocabulary().BeginConversation(); }));
        return;
    }
    if (talk.ordinary_rejected()) {
        OpenTopic(topics.ResumeAfterRejectedTopic(conversation.snapshot().topic_pc, rng,
                                                 [&] { return talk.vocabulary().FirstContactSpecial(); }));
        return;
    }
    if (PrepareConversation(period)) {
        const auto argument = conversation.snapshot().argument;
        if (argument==6) {
            conversation.Play(talk.RoomEventWrapper());
            scheduled_room_event=0;
            return StartRoomEvent();
        }
        if (argument == 0 || argument == 1 || argument == 3) {
            talk.SetMood(0); // Ordinary/teaching and 13219 initialize mood.
            actor.SetMood(0);
        }
        const auto reset_vocabulary = [&] { talk.vocabulary().BeginConversation(); };
        if (argument == 3 || argument == 4) {
            const bool returning = conversation.snapshot().argument == 4;
            const auto outing = topics.SelectOuting(returning);
            conversation.Play(*outing.topic_pc);
            if (!(returning ? talk.BeginOutingReturn() : talk.BeginOuting(period))) conversation.Boundary(*outing.topic_pc);
        } else if (argument==2 && talk.resuming_introduction()) {
            // 8DF29 keeps the existing friends action until the final 8D932.
            const auto entry=introductions[0].visit;
            conversation.Play(entry);
            if(!talk.BeginFriendsIntroduction(&inventory)) conversation.Boundary(entry);
        } else if (argument == 2 || (argument >= 7 && argument <= 9)) {
            const auto action = topics.SelectFriendsAction(argument);
            conversation.Play(*action.topic_pc);
            const bool started = argument == 2 ? talk.BeginFriendsIntroduction() : talk.BeginFriendsExchange(argument, inventory);
            if (!started) conversation.Boundary(*action.topic_pc);
        } else if (conversation.snapshot().argument == 1)
            OpenTopic(topics.SelectTeaching(minute, reset_vocabulary, activity.contact_midnight()));
        else {
            topics.SetStayDay(activity.day_number(),activity.last_day(),talk.progress_flags());
            OpenTopic(topics.SelectConversation(clock[5], clock[4], minute, rng,
                                                [&] { return talk.vocabulary().FirstContactSpecial(); },
                                                reset_vocabulary, ContactLocation(), activity.contact_midnight()));
        }
    }
}

bool PostProfile::Data::DrawBag(std::vector<std::uint8_t> &vram, std::size_t offset, std::uint32_t buttons,
                                const recovered::PackageView *font, recovered::RngNativeOwner *rng) {
    if (!font)
        return false;
    inventory.Step(buttons, !switching && radius == std::hypot(240.5f, 136.5f));
    ReceiveSystemSounds(inventory.TakeEffects());
    if (auto event = inventory.requested_action()) {
        const auto *item = inventory.action_item();
        if (!item)
            return false;
        const int slot = item->slot;
        const int id = item->id;
        if (event == 13) {
            if (!rng) throw std::runtime_error("Missing live placement RNG");
            if (!scene_models.PlaceGift(media, calendar_items, inventory, slot, *rng, error))
                throw std::runtime_error(error);
        } else if (!scene_models.StoreGift(calendar_items, inventory, slot, error)) {
            throw std::runtime_error(error);
        }
        inventory.CompleteAction();
        RecordTable("inventory-action-applied", inventory.SaveRow(slot),
                    {{"slot",slot},{"id",id},{"event",int(event)}});
    }
    if (inventory.closing())
        SwitchTo(View::room);
    return inventory_gui.Draw(inventory, *font, vram, offset);
}

std::optional<unsigned> PostProfile::first_activity() const {
    return data_ ? data_->activity.first_started() : std::nullopt;
}

RoomActivitySnapshot PostProfile::activity_snapshot() const {
    if (!data_) return {};
    const auto& activity=data_->activity;
    auto status=activity.snapshot();
    status.boundary_pc=activity.alternate_pc();
    status.waiting_control=activity.waiting_control();
    status.subject_x=(data_->suspended_actor ? *data_->suspended_actor : data_->actor).position()[0];
    status.camera_x=data_->camera.x;
    status.wide_view=data_->camera.mode==RoomCameraState::Mode::wide;
    return status;
}

bool PostProfile::introduction_finished() const { return data_ && data_->introduction_done; }

RoomOptionsSnapshot PostProfile::options_snapshot() const {
    RoomOptionsSnapshot result;
    if (!data_) return result;
    const auto& options = data_->options;
    result.values = options.values();
    if (data_->current_view == Data::View::options) {
        result.visible = true;
        result.active = options.interactive();
        result.row = options.cursor();
        if (options.prompt().active()) result.prompt_choice = int(options.prompt().cursor());
    }
    return result;
}

RoomInventorySnapshot PostProfile::inventory_snapshot() const {
    RoomInventorySnapshot result;
    if (!data_ || data_->current_view != Data::View::inventory) return result;
    const auto& bag = data_->inventory;
    result.visible = bag.visible();
    result.list_ready = bag.list_ready();
    result.actions_ready = bag.actions_ready();
    result.filter = bag.filter();
    result.selection = bag.selection();
    result.count = bag.count();
    result.action_cursor = bag.action_cursor();
    result.discard_choice = bag.active_discard_choice();
    result.offering = bag.offering();
    result.viewing_gift = bag.viewing_gift();
    if (bag.offering()) result.offer_choice = bag.active_confirmation();
    if (const auto* item = bag.selected_item()) {
        result.slot = item->slot;
        result.id = item->id;
        result.category = item->category;
    }
    return result;
}

RoomNotebookSnapshot PostProfile::notebook_snapshot() const {
    RoomNotebookSnapshot result;
    if (!data_) return result;
    result.menu_column = data_->menu.notebook_column();
    if (data_->current_view == Data::View::memories) {
        const auto& book=data_->memories;
        const auto& state=book.snapshot();
        const auto& slot=state.banks.at(state.selection);
        result.resource=13;
        result.visible=true;
        result.list_ready=state.ready;
        result.detail=state.detail;
        result.count=state.detail?state.page_count:unsigned(state.banks.size());
        result.selection=int(state.detail?state.page_index:state.selection);
        result.archive_write=state.archive;
        result.archive_slot=int(state.selection)+1;
        result.archive_actor=slot.actor;
        result.archive_photo=state.page.photo;
        result.archive_entries=slot.count;
        if (book.confirming() && book.prompt().active()) result.overwrite_choice=int(book.prompt().cursor());
        result.written=state.detail?state.page.text:slot.nickname;
        return result;
    }
    if (data_->current_view == Data::View::diary) {
        result.resource = 12;
        result.visible = data_->diary.visible();
        result.count = data_->diary.page_count();
        result.selection = int(data_->diary.selection());
        result.list_ready = data_->diary.ready();
        result.detail = result.list_ready && data_->diary.page_has_content();
        if (result.detail) {
            result.row=int(data_->diary.row_index());
            result.archive_photo=data_->diary.page().photo;
            result.written=data_->diary.page().text;
        }
        return result;
    }
    if (data_->current_view == Data::View::friends) {
        result.resource = 9;
        result.visible = true;
        result.detail = data_->friends.detail();
        result.delete_choice=data_->friends.active_delete_choice();
        if (data_->friends.actions_ready()) result.action_cursor=int(data_->friends.action_cursor());
        result.list_ready = data_->friends.ready() && !result.detail;
        result.tab = int(data_->friends.tab()) + 1;
        result.count = data_->friends.count();
        result.selection = int(data_->friends.selection());
        result.row = data_->friends.selected_row();
        if (result.row>=0) {
            result.written = data_->talk.vocabulary().FieldText(unsigned(result.row),1);
            result.reading = data_->talk.vocabulary().FieldText(unsigned(result.row),2);
        }
        return result;
    }
    if (data_->current_view != Data::View::notebook) return result;
    result.resource = 8;
    const auto& note = data_->notebook;
    result.visible = note.visible();
    result.list_ready = note.list_ready();
    result.delete_choice = note.active_delete_choice();
    result.tab = int(note.tab());
    result.count = note.count();
    result.selection = result.count ? int(note.selection()) : -1;
    if (note.actions_ready()) result.action_cursor = int(note.action_cursor());
    if (const auto* word = note.selected_item()) {
        result.row = int(word->row);
        result.written = word->written;
        result.reading = word->reading;
        if (note.reading_edit_active()) {
            const auto& keyboard = data_->word_entry;
            result.edit.word_row = int(word->row);
            result.edit.phase = unsigned(keyboard.phase());
            result.edit.keyboard_row = keyboard.row();
            result.edit.column = keyboard.column();
            result.edit.page = keyboard.page();
            result.edit.picking = keyboard.picking();
            result.edit.written = keyboard.written();
            result.edit.composition = keyboard.composition();
        }
    }
    return result;
}

RoomConversationSnapshot PostProfile::conversation_snapshot() const {
    if (!data_) return {};
    auto status = data_->conversation.snapshot();
    const auto& talk = data_->talk;
    status.invitation_ready=talk.prompt_visible();
    status.introduction_title=data_->friends_banner.title_visible();
    status.introduction_navigation=data_->friends_banner.navigation_visible();
    status.introduction_waiting=talk.waiting_for_introduction();
    status.dialogue_motion=talk.actor_command();
    // The replacement greeting can ask for input before the first contact serial.
    const bool greeting=data_->profile && (data_->profile->actor>=1 ||
                        (!data_->introduction_done && talk.has_letter_sender()));
    const bool scheduled=talk.scheduled_room_event_active();
    if (status.serial || greeting || scheduled) {
        status.word_entry_interactive = data_->word_open && (talk.visitor_phone_requested()
            ? data_->phone_editor.editing() : data_->word_entry.phase() == RoomWordEntry::Phase::editing);
        if (talk.visible()) {
            status.message_pc = talk.message_pc();
            status.indirect_topic = talk.message_indirect_topic();
            status.message = talk.text();
            status.word_rows = talk.message_word_rows();
            status.word_operands = talk.message_word_operands();
            status.message_revealed = talk.message_revealed();
            if (status.message_revealed) status.displayed_lines = talk.lines();
        }
        if (talk.answer_interactive()) {
            status.displayed_options = talk.answer_options();
            status.option_count = static_cast<unsigned>(status.displayed_options.size());
        }
        if (status.topic_pc || greeting || scheduled) status.chosen_option = talk.last_answer();
    }
    return status;
}

RoomTeachingSnapshot PostProfile::teaching_snapshot() const {
    RoomTeachingSnapshot result;
    if (!data_) return result;
    result.menu_open = data_->menu.active();
    if (result.menu_open) {
        result.menu_cursor = data_->menu.cursor();
        result.menu_column = data_->menu.column();
    }
    result.menu_boundary_pc = data_->menu.boundary_pc();
    result.menu_result = data_->last_menu_result;
    const auto& talk = data_->talk;
    result.learned_serial = talk.learned_word_serial();
    if (auto row = talk.learned_word_row()) {
        result.learned_row = int(*row);
        result.learned_written = talk.learned_word();
        result.learned_reading = talk.learned_reading();
    }
    if (talk.visitor_phone_requested()) {
        result.word_open = data_->word_open;
        if (result.word_open) {
            result.written = data_->phone_editor.text();
            result.written_bytes = unsigned(result.written.size());
        }
        return result;
    }
    const auto& editor = data_->word_entry;
    if (editor.is_reading_edit()) return result;
    result.word_open = data_->word_open;
    result.word_phase = unsigned(editor.phase());
    result.row = editor.row();
    result.column = editor.column();
    result.page = editor.page();
    result.picking = result.word_open && editor.picking();
    result.choosing_candidate = result.word_open && editor.choosing_candidate();
    result.written_bytes = static_cast<unsigned>(editor.written().size());
    result.reading_bytes = static_cast<unsigned>(editor.reading().size());
    result.composition_bytes = static_cast<unsigned>(editor.composition().size());
    result.written = editor.written();
    result.reading = editor.reading();
    result.composition = editor.composition();
    if (result.word_open) {
        result.candidates_known = editor.candidates_known();
        result.candidates = editor.candidate_texts();
        result.candidate_count = static_cast<unsigned>(result.candidates.size());
        if (editor.choosing_candidate()) result.candidate_index = int(editor.candidate_index());
    }
    return result;
}

bool PostProfile::changed_view() const { return data_ && data_->view_changed; }
bool PostProfile::fade_scene_music() const { return data_ && data_->fade_music; }
std::optional<int> PostProfile::new_scene_music() const { return data_ ? data_->scene_music : std::nullopt; }
const std::vector<RoomDepartureEvent>& PostProfile::departure_events() const {
    static const std::vector<RoomDepartureEvent> empty;
    return data_ ? data_->departure_events : empty;
}
int PostProfile::selected_music() const { return data_ && data_->current_view != Data::View::room ? 2 : -1; }
const std::vector<RoomSound> &PostProfile::requested_effects() const {
    static const std::vector<RoomSound> empty;
    return data_ ? data_->effects : empty;
}

const std::string &PostProfile::last_error() const {
    static const std::string empty;
    return data_ ? data_->error : empty;
}

bool PostProfile::music_requested() const { return data_ && data_->music; }

// The room must own the scene and the current view at 4AEA0. A trip
// or a full-screen menu has a different music owner.
bool PostProfile::home_music_owner() const {
    return data_ && !data_->scene && data_->current_view == Data::View::room &&
        !data_->switching && data_->travel_cover == Data::TravelCover::inactive &&
        !data_->return_to_title && !(data_->credits && data_->credits->active());
}

bool PostProfile::room_controller_free() const {
    return data_ && data_->input_gate.room_controls_ready();
}

} // namespace dokodemo::gameplay
