#include "cold_room_actor.h"
#include "room_camera.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace dokodemo::gameplay {
namespace {
constexpr float pi = 3.14159265358979323846f;
float Wrap(float a) { return std::remainder(a, 2 * pi); }
// 248DC visits the next opcodes of the active ASC frame in file order.
// Neither loop backedges nor the actor's live cursor are taken by this scan.
auto InterruptExit(const std::vector<uint32_t>& words, unsigned cursor) {
    return std::find_if(words.begin() + cursor, words.end(), [](uint32_t word) {
        return word == 0x8043 || word == 0x8000;
    });
}
struct ControlFile {
    explicit ControlFile(const std::filesystem::path &p) : input(p, std::ios::binary) {}
    uint32_t Word() {
        uint32_t value;
        if (!input.read(reinterpret_cast<char *>(&value), 4))
            throw std::runtime_error("Short room actor control");
        return value;
    }
    unsigned Count(unsigned max) {
        const auto n = Word();
        if (!n || n > max)
            throw std::runtime_error("Room actor control count");
        return n;
    }
    float Float() {
        const auto w = Word();
        float v;
        std::memcpy(&v, &w, 4);
        if (!std::isfinite(v))
            throw std::runtime_error("Invalid actor position");
        return v;
    }
    std::ifstream input;
};
} // namespace
bool ColdRoomActor::Load(const std::filesystem::path &dir, unsigned actor, int period, std::string &error) {
    try {
        if (actor > 5)
            throw std::runtime_error("Invalid room actor species");
        ColdRoomActor next;
        const auto base = dir / "assets" / "game" / "post-profile";
        const auto name = "actor-" + std::to_string(actor);
        if (!next.mesh_.Load(base / (name + ".bin"), error))
            return false;
        ControlFile f(base / (name + ".ascbin"));
        const auto format = f.Word();
        if (format != 0x34415343 && format != 0x35415343)
            throw std::runtime_error("Invalid room actor header");
        next.species_ = actor;
        next.invite_motion_ = f.Word();
        next.anchor_ = f.Word();
        for (unsigned i = 0, n = f.Count(256); i < n; ++i) {
            if (!next.mesh_.Duration(i) || !next.clips_.emplace(f.Word(), i).second)
                throw std::runtime_error("Invalid room actor clip");
            next.sound_keys_.push_back(next.mesh_.SoundKeys(i));
            next.effect_keys_.push_back(next.mesh_.EffectKeys(i));
        }
        for (unsigned i = 0, n = f.Count(1294); i < n; ++i) {
            auto &words = next.commands_[f.Word()];
            words.resize(f.Count(324)); // The longest sequence is Robo ASC 19.
            for (auto &w : words)
                w = f.Word();
        }
        const auto activity_count = f.Word();
        if (activity_count > next.commands_.size())
            throw std::runtime_error("invalid activity count");
        for (unsigned i = 0; i < activity_count; ++i) {
            const auto id = f.Word();
            if (!next.commands_.count(id) || !next.activity_ids_.insert(id).second)
                throw std::runtime_error("invalid activity record binding");
        }
        for (unsigned i = 0, n = f.Count(1024); i < n; ++i) {
            const auto index = f.Word();
            const float x = float(int32_t(f.Word())), y = float(int32_t(f.Word()));
            next.points_[index] = {x, y};
        }
        for (unsigned i = 0, n = f.Count(128); i < n; ++i)
            next.secondary_nodes_.push_back(f.Word());
        next.x_ = f.Float();
        next.y_ = f.Float();
        next.z_ = f.Float();
        next.heading_ = f.Float();
        next.room_placement_ = {next.x_, next.y_, next.z_};
        next.scene_heading_ = next.heading_;
        if (format == 0x35415343)
            next.roof_placement_ = std::array<float,3>{f.Float(), f.Float(), f.Float()};
        for (auto &table : next.strides_) {
            for (unsigned i = 0, n = f.Count(8); i < n; ++i) {
                const auto distance = f.Word(), ticks = f.Word();
                if (!ticks || distance > 1000)
                    throw std::runtime_error("Invalid actor stride");
                table.emplace_back(distance, ticks);
            }
        }
        if (f.input.peek() != std::char_traits<char>::eof())
            throw std::runtime_error("Trailing actor control");
        next.period_ = period;
        if (!next.StartLogical(9))
            throw std::runtime_error("Missing actor standing motion");
        if (actor == 5) next.entry_sequence_ = false;
        else next.StartCommand(176);
        *this = std::move(next);
        return true;
    } catch (const std::exception &e) {
        error = e.what();
        return false;
    }
}
void ColdRoomActor::QueueMotionSound(uint32_t word) {
    sounds_.push_back({species_, (word >> 16) & 255, word & 255, (word >> 8) & 255, true});
}

void ColdRoomActor::RepeatMotionSounds() {
    // At B624 the same-motion path seeks to 160. The callback at 899E0
    // sees the old pass counter. B63C marks the repeated pass afterwards.
    if (!repeated_clip_ && time_ >= mesh_.Duration(clip_)) {
        for (const auto& cue : sound_keys_.at(clip_))
            if (cue.tick == 160 && cue.word >> 24 == 7) QueueMotionSound(cue.word);
    }
    repeated_clip_ = true;
}

bool ColdRoomActor::StartClip(uint32_t motion, unsigned blend_ticks) {
    // B810/B828 compare the two seat motions in sequence. Both select the
    // normal idle for the upper body, including its mood-dependent variant.
    for (const unsigned seat : {13u, 14u}) {
        if (commands_.count(seat) && motion == LogicalMotion(seat))
            motion = LogicalMotion(9);
    }
    // BA30/BA20/BA10 resolve all three standard requests using A690(+54).
    const auto variant = MotionVariant();
    if (variant) {
        for (const unsigned logical : {9u, 1u, 5u}) {
            if (motion == LogicalMotion(logical))
                motion = LogicalMotion(logical + variant);
        }
    }
    // The actor's posture and movement mode are independent. B990
    // turns only the feet, B9D0 and BA00 use a full-body seated turn.
    unsigned lower = 0;
    switch (field50_) {
    case 0:
    case 1:
        if (turning_) lower = 15;
        break;
    case 3:
        if (turning_) motion = LogicalMotion(16);
        else lower = 13;
        break;
    case 4:
        lower = 14;
        break;
    case 5:
        if (turning_) motion = LogicalMotion(17);
        else lower = 14;
        break;
    }
    const auto it = clips_.find(motion);
    if (it == clips_.end())
        return false;
    const int previous_secondary = secondary_clip_;
    blend_ = {clip_, time_, 0, previous_secondary, secondary_time_};
    secondary_clip_ = -1;
    // BCB0 checks the primary channel alone to wake ASC.
    if (lower && commands_.count(lower)) {
        const auto track = LogicalMotion(lower);
        if (track != motion)
            secondary_clip_ = int(clips_.at(track));
    }
    secondary_time_ = 0;
    const bool same = clip_started_ && clip_ == it->second && previous_secondary == secondary_clip_;
    blend_ticks_ = clip_started_ && !same ? blend_ticks : 0;
    if (same) RepeatMotionSounds();
    else repeated_clip_ = false;
    blend_elapsed_ = 0;
    clip_started_ = true;
    first_sample_ = true;
    clip_ = it->second;
    time_ = 0;
    segment_ = 0;
    return true;
}
unsigned ColdRoomActor::MotionVariant() const {
    // A690 keeps 0..3, maps moods 4/5 to 3/2, otherwise returns zero.
    if (mood_ >= 0 && mood_ <= 3) return unsigned(mood_);
    if (mood_ == 4) return 3;
    if (mood_ == 5) return 2;
    return 0;
}
uint32_t ColdRoomActor::LogicalMotion(unsigned record) const {
    // BA60 scans 64 words from the ASQ payload, even past an 8000.
    // The packed records keep the padding and omit each four-word header.
    // In particular Kuro's empty 13 and 14 find their motion in 15.
    unsigned remaining = 64;
    for (;;) {
        const auto& words = commands_.at(record++);
        for (size_t p = 0; p < words.size() && remaining; ++p, --remaining) {
            if (words[p] == 0x8010)
                return words.at(p + 1);
        }
        if (remaining <= 4) break;
        remaining -= 4;
    }
    throw std::runtime_error("missing logical actor motion");
}
bool ColdRoomActor::StartLogical(unsigned record) {
    return StartClip(LogicalMotion(record));
}
void ColdRoomActor::StartCommand(unsigned record) {
    command_ = record;
    // GAME37 enables Kuro before ASC 280 moves him to the hall. His load
    // pose is still behind the TV for the first two parameter updates.
    waiting_for_visit_point_ = species_ == 5 && record == 280;
    cursor_ = 0;
    in_loop_ = false;
    interrupt_region_ = false;
    interrupt_pending_ = false;
    interrupt_requested_ = false;
    flag25a_ = false;
    field5c_ = 0; // 24758/24760 at each new external command.
    ready_ = false;
    repeat_ready_ = false;
    wait_clip_ = false;
}
bool ColdRoomActor::Request(unsigned command) {
    const auto found=commands_.find(command);
    if (!command || found==commands_.end()) return false;
    // The alternate participant's 8020 0 / 8021 placeholders have no
    // motion to yield on. 24308 immediately rejoins the dispatcher.
    // Refuse the request before replacing the current command.
    const auto& words=found->second;
    constexpr uint32_t empty_repeat[]{0x8020,0,0x8021};
    if (std::search(words.begin(),words.end(),std::begin(empty_repeat),std::end(empty_repeat))!=words.end())
        return false;
    // A direct script gesture can replace a walk before FinishTravel.
    // Once its movement is gone, GAME23 must no longer report walking.
    // Queued controls such as the face turn keep their own posture path.
    if (!pending_activity_ && moving_ >= 0 && field50_ == 0) field50_ = 1;
    pending_activity_.reset();
    activity_active_ = false;
    activity_was_ready_ = false;
    moving_ = -1;
    turning_ = false;
    conversation_approach_ = false;
    approach_waypoints_.clear();
    entry_sequence_ = false;
    greeting_ = false;
    repeat_delay_ = -1;
    StartCommand(command);
    return true;
}
bool ColdRoomActor::AdoptScene(unsigned selector,const std::array<float,3>* destination) {
    if (selector==0) destination=&room_placement_;
    else if (selector==12 && roof_placement_) destination=&*roof_placement_;
    if (!destination) return false;
    // D2D0 reads three floats from the selector's 16-byte DATA row.
    // BD28 writes position and heading only. The running ASC keeps its cursor.
    const auto& placement=*destination;
    x_ = placement[0];
    y_ = placement[1];
    z_ = placement[2];
    heading_ = scene_heading_;
    return true;
}
bool ColdRoomActor::RequestActivity(unsigned command) {
    return activity_ids_.count(command) && QueueCommand(command);
}
bool ColdRoomActor::RequestRoomControl(unsigned command) {
    if (command>=144 && command<=152) return RequestConversationControl(command);
    return (command==153 || command==154 || (command>=156 && command<=162) ||
            command==168 || command==171 || (command>=178 && command<=185) || command==288) &&
           commands_.count(command) && QueueCommand(command);
}
bool ColdRoomActor::RequestConversationControl(unsigned command) {
    // A newly offered VM script issues its own B1D4 request. B1D4 writes
    // +38C even when the former neutral VM was waiting on another ASC.
    if (((command < 144 || command > 154) && command != 156 && command != 157 && command != 178 && command != 186) ||
        !commands_.count(command))
        return false;
    pending_activity_ = command;
    return true;
}
bool ColdRoomActor::InterruptCommand() {
    if (!command_) return false;
    const auto& words = commands_.at(command_);
    const auto end = InterruptExit(words, cursor_);
    if (end == words.end()) {
        error_ = "GAME26 found no interrupt exit in the current ASC frame";
        return false;
    }
    // C1CC sets 25C/254/25B. 248DC can signal 25E immediately only
    // when it encounters 8000 before 8043; that scan leaves playback alone.
    interrupt_requested_ = interrupt_region_ = interrupt_pending_ = true;
    if (*end == 0x8000) {
        field5c_ = 0;
        ready_ = true;
    }
    return true;
}
bool ColdRoomActor::BeginConversationApproach(const RoomMesh& room, const RoomActorRegion& saved_query) {
    std::vector<std::array<float,2>> route;
    if (!saved_query.inside) {
        route=room.ActorRoute(position(),saved_query.target);
        if (route.empty()) {
            error_ = "GAME17 found no passable route to the saved conversation center";
            return false;
        }
    }
    // GAME17 -> C144 terminates the ASC and sets its 258 ready bit.
    // The independent movement owner (+298) is what GAME18 polls.
    StartCommand(0);
    ready_ = true;
    conversation_approach_ = true;
    moving_ = -1;
    turning_ = false;
    approach_waypoints_.clear();
    if (saved_query.inside)
        return BeginTurn(pi); // 8B5C converts zero degrees by its +180 convention.
    // A278 chooses logical walk 1 or run 5 once for the whole route.
    float length=0;
    auto previous=position();
    for (const auto& point:route) {
        length+=std::hypot(point[0]-previous[0],point[1]-previous[1]);
        previous=point;
    }
    moving_=length<600.f ? 0 : 1;
    target_=route.front();
    approach_waypoints_.assign(route.rbegin(),route.rend()-1);
    field50_ = 0;
    return StartLogical(moving_ ? 5 : 1);
}
bool ColdRoomActor::QueueCommand(unsigned command) {
    if (pending_activity_ || (activity_active_ && !activity_was_ready_ && !command_ready()))
        return false;
    // B1D4 queues +38C and sets +394. The new record consumes no DAK time
    // and none of its ready bits exist until the next B774/24700 admission.
    pending_activity_ = command;
    return true;
}
bool ColdRoomActor::FinishTravel() {
    // B124/B178 finish modes 3/4 and 2 once their target tests succeed.
    // B188/B194 replaces a cleared actor+50 at this point.
    if (field50_ == 0)
        field50_ = 1;
    conversation_approach_ = false;
    return StartLogical(9);
}
bool ColdRoomActor::BeginTurn(float direction) {
    target_heading_ = Wrap(direction);
    turning_ = true;
    // A624, B69C and B678 select logical idle with a 0x500 blend when
    // the actor still needs to turn. A settled heading skips this motion.
    if (std::abs(Wrap(target_heading_ - heading_)) < pi / 180)
        return true;
    return StartClip(LogicalMotion(9), 8);
}
bool ColdRoomActor::AdvanceTurn() {
    const float difference = Wrap(target_heading_ - heading_);
    // 9DB0 chooses a cap from D7E80..D7E88 using posture, separately
    // from the turn clip. Moving, standing and other poses turn at 8,
    // 10 and 2 degrees per update. A624 checks the remaining angle.
    const float limit = field50_ == 0 ? 8 * pi / 180 : field50_ == 1 ? pi / 18 : pi / 90;
    heading_ = Wrap(heading_ + std::clamp(difference, -limit, limit));
    if (std::abs(Wrap(target_heading_ - heading_)) < pi / 180) {
        heading_ = target_heading_;
        turning_ = false;
        return FinishTravel();
    }
    return true;
}
bool ColdRoomActor::AdvanceMovement() {
    const float dx = target_[0] - x_, dy = target_[1] - y_;
    const float remaining = std::hypot(dx, dy);
    if (remaining < 2) {
        x_ = target_[0];
        y_ = target_[1];
        if (conversation_approach_ && !approach_waypoints_.empty()) {
            target_=approach_waypoints_.back();
            approach_waypoints_.pop_back();
            return true;
        }
        moving_ = -1;
        return FinishTravel();
    }
    const auto &steps = strides_.at(4 * moving_ + MotionVariant());
    const auto [distance, duration] = steps.at(segment_);
    const float step = std::min(remaining, float((distance * 10) / duration));
    // 08A88 returns the current segment's integral stride before advancing.
    const auto frame = time_ / 160;
    if (frame == 1)
        segment_ = 0;
    else if (frame > 1 && frame % duration == 1)
        segment_ = (segment_ + 1) % steps.size();
    heading_ = std::atan2(-dx, dy);
    x_ += dx * step / remaining;
    y_ += dy * step / remaining;
    return true;
}
bool ColdRoomActor::Parameter(uint32_t key, uint32_t value) {
    switch (key) {
    case 0:
        field50_ = value;
        return true;
    case 1:
        // D9910[1] -> 24544 writes the actor's +54 mood field.
        mood_ = static_cast<int>(value);
        // Only a queued selector activity can update the ambient mood.
        // Direct requests such as the two farewell walks retain their script owner.
        if (activity_active_ && activity_ids_.count(command_)) activity_mood_write_=mood_;
        return true;
    case 5:
        field58_ = value;
        return true;
    case 2:
        return BeginTurn((float(int32_t(value)) + 180) * pi / 180);
    case 3: {
        const auto p = points_.at(value);
        x_ = p[0];
        y_ = p[1];
        waiting_for_visit_point_ = false;
        heading_ = pi;
        return StartLogical(9);
    }
    case 4:
    case 11:
        target_ = points_.at(value);
        moving_ = key == 4 ? 0 : 1;
        field50_ = 0;
        return StartLogical(moving_ ? 5 : 1);
    case 6:
        game28_write_ = value;
        return true;
    case 7:
        field5c_ = value;
        return true;
    case 9:
        field60_ = value;
        return true;
    case 8:
        light_ = value != 0;
        lamp_write_ = light_;
        return true;
    case 10:
        if (value > 13)
            return false;
        scene_pair_ = int(value);
        return true;
    default:
        return false;
    }
}
bool ColdRoomActor::Advance(std::optional<uint32_t> calendar_minute) {
    try {
        // A KSC wait can wake on 258 before a later ASC loop clears it.
        // Once the script has that receipt, its 30..60-tick delay need not
        // finish while the same raw flag is still asserted.
        if (activity_active_ && command_ready())
            activity_was_ready_ = true;
        started_activity_.reset();
        if (pending_activity_ && !conversation_approach_) {
            const unsigned request = *pending_activity_;
            if (!Request(request))
                throw std::runtime_error("pending room activity was not bound");
            activity_active_ = true;
            started_activity_ = request;
        }
        sounds_.clear();
        effect_spawns_.clear();
        invitation_expired_ = false;
        scene_pair_ = -1;
        game28_write_.reset();
        activity_mood_write_.reset();
        lamp_write_.reset();
        zoom_requested_ = false;
        // 8D922 waits 15 script ticks following GAME44(1). The subsequent
        // selected invitation at 8940D enables GAME43 and enters 1A44.
        if (zoom_delay_ > 0 && --zoom_delay_ == 0) {
            greeting_ = true;
            if (calendar_minute)
                invitation_deadline_ = *calendar_minute + 5; // 89947 passes 5 to 8940D.
            StartCommand(invite_motion_);
        }
        // 1A69 yields for the active command, then 1A6C waits 60 script
        // ticks before 1A62 may repeat the invitation motion.
        if (greeting_ && repeat_delay_ < 0 && command_ready())
            repeat_delay_ = 60;
        else if (greeting_ && repeat_delay_ > 0 && --repeat_delay_ == 0) {
            if (calendar_minute && invitation_deadline_ && *calendar_minute >= *invitation_deadline_) {
                greeting_ = false;
                invitation_expired_ = true;
            } else
                StartCommand(invite_motion_);
            repeat_delay_ = -1;
        }
        const auto duration = mesh_.Duration(clip_);
        if (!duration)
            return false;
        // 89BA8 compares the time at entry to the DAK duration. The
        // update which first advances to the end still has playback state 3.
        const bool clip_ended = blend_elapsed_ >= blend_ticks_ && time_ >= duration;
        if (blend_elapsed_ < blend_ticks_) {
            ++blend_elapsed_;
            blend_.weight = float(blend_elapsed_) / blend_ticks_;
        } else {
            const auto prior_lower = secondary_time_;
            // During a turn the channels can end on different updates.
            // B5FC and B624 seek each completed one to tick 160. 89954
            // dispatches keys exactly at that tick, even on a repeated pass.
            const bool seek_lower = turning_ && secondary_clip_ >= 0 &&
                                    prior_lower >= mesh_.Duration(secondary_clip_);
            if (secondary_clip_ >= 0)
                secondary_time_ = seek_lower ? 160 : std::min(mesh_.Duration(secondary_clip_), prior_lower + 160);
            const auto previous = time_;
            const bool seek_turn = turning_ && clip_ended && !wait_clip_;
            if (time_ < duration)
                time_ = std::min(duration, time_ + 160);
            else if (!wait_clip_) {
                RepeatMotionSounds();
                time_ = seek_turn ? 160 : 0;
                first_sample_ = !seek_turn;
            }
            for (const auto& key : effect_keys_.at(clip_)) {
                if ((!first_sample_ && key.tick <= previous) || key.tick > time_) continue;
                const auto resource=key.control & 255;
                if ((key.control >> 24) != 128 || key.node < 0)
                    throw std::runtime_error("Unsupported timed DAK effect control "+std::to_string(key.control));
                std::array<float,16> node;
                const RoomJointLayer layer{secondary_nodes_,secondary_clip_,secondary_time_};
                if (!mesh_.NodeWorld(unsigned(key.node),{{clip_,time_}},node,nullptr,&layer))
                    throw std::runtime_error("Missing actor node for timed DAK effect");
                const auto root = World();
                std::array<float,3> local{}, position{};
                for (unsigned axis=0;axis<3;++axis)
                    local[axis]=node[12+axis]+node[axis]*key.offset[0]+node[axis+4]*key.offset[1]+node[axis+8]*key.offset[2];
                for (unsigned axis=0;axis<3;++axis)
                    position[axis]=root[12+axis]+root[axis]*local[0]+root[axis+4]*local[1]+root[axis+8]*local[2];
                effect_spawns_.push_back({resource,position});
            }
            // BE90 and A928 set complementary joint weights. On normal
            // advances 8A120 skips the callback for a zero-weight joint.
            const auto lower_joint = [&](int node) {
                return node >= 0 && std::find(secondary_nodes_.begin(), secondary_nodes_.end(),
                                               unsigned(node)) != secondary_nodes_.end();
            };
            for (const auto& cue : sound_keys_.at(clip_)) {
                // 8850 dispatches both types through 889C. Only type 7
                // consults the active motion's pass counter at 8974.
                if (cue.word >> 24 == 7 && repeated_clip_) continue;
                if (seek_turn) {
                    if (cue.tick == time_) QueueMotionSound(cue.word);
                    continue;
                }
                if (secondary_clip_ >= 0 && cue.tick && lower_joint(cue.node)) continue;
                if ((cue.tick > previous || first_sample_) && cue.tick <= time_)
                    QueueMotionSound(cue.word);
            }
            if (secondary_clip_ >= 0) {
                for (const auto& cue : sound_keys_.at(secondary_clip_)) {
                    if (seek_lower ? cue.tick == secondary_time_ :
                        lower_joint(cue.node) && prior_lower < cue.tick && cue.tick <= secondary_time_)
                        QueueMotionSound(cue.word);
                }
            }
            first_sample_ = false;
        }
        if (moving_ >= 0)
            return AdvanceMovement();
        if (turning_)
            return AdvanceTurn();
        if (wait_clip_ && !clip_ended)
            return true;
        wait_clip_ = false;
        if (!command_)
            return true;
        // 24168 -> 24700 replaces the active ASC and rejoins the dispatcher.
        // A malformed cycle must not prevent the next game update.
        for (unsigned instructions = 0; instructions < 4096; ++instructions) {
            const auto &words = commands_.at(command_);
            if (cursor_ >= words.size())
                throw std::runtime_error("ASC record ended without return");
            if (interrupt_pending_ && !flag25a_) {
                // Mask 0x01000000 on control[258..25B] suppresses the
                // ordinary ASC handlers. Neither 8043 nor 8000 is masked.
                const auto exit = InterruptExit(words, cursor_);
                if (exit == words.end())
                    throw std::runtime_error("missing interrupt exit");
                cursor_ = static_cast<unsigned>(exit - words.begin());
            }
            const auto op = words.at(cursor_++);
            switch (op) {
            case 0x8040:
                flag25a_ = words.at(cursor_++) != 0;
                break;
            case 0x8030: {
                const auto parameter = words.at(cursor_++), value = words.at(cursor_++);
                if (!Parameter(parameter, value))
                    throw std::runtime_error("Unhandled actor parameter "+std::to_string(parameter)+
                                             " value "+std::to_string(value));
                if (parameter != 10)
                    return true;
                break;
            }
            case 0x8020:
                if (in_loop_)
                    return false;
                loop_remaining_ = words.at(cursor_++);
                loop_start_ = cursor_;
                in_loop_ = true;
                repeat_ready_ = false;
                break;
            case 0x8021:
                if (!in_loop_)
                    return false;
                if (loop_remaining_ == 1) {
                    // 2484C first pushed the owning command at depth zero.
                    // 24328 pops the embedded finite loop back to that owner.
                    // Only depth -1 would set 258 in 24334/24338.
                    in_loop_ = false;
                    break;
                } else {
                    if (loop_remaining_)
                        --loop_remaining_;
                    else
                        repeat_ready_ = true;
                    cursor_ = loop_start_;
                }
                break; // 24308 rejoins the ASC dispatcher on this update.
            case 0x8010: {
                const auto motion = words.at(cursor_++);
                const auto blend_ticks = words.at(cursor_++);
                wait_clip_ = true;
                return StartClip(motion, blend_ticks);
            }
            case 0x8042:
                interrupt_region_ = true;  // 24434, command+254.
                break;
            case 0x8041:
                interrupt_region_ = interrupt_pending_ = false;
                if (interrupt_requested_) {
                    ready_ = true; // 244E0: locked normal path releases 25E.
                    return true;
                }
                break;
            case 0x8043:
                interrupt_region_ = false;
                if (interrupt_pending_) {
                    // 244B0 continues this very frame into its cleanup tail.
                    interrupt_pending_ = false;
                    break;
                }
                if (in_loop_ && !interrupt_requested_)
                    return false;
                StartCommand(0);
                ready_ = true;
                return true;
            case 0x8031:
                ready_ = true;
                if (entry_sequence_ && command_ == 178 && zoom_delay_ < 0) {
                    zoom_requested_ = true;
                    zoom_delay_ = 15;
                }
                return true;
            case 0x8001: {
                const auto target = words.at(cursor_++);
                if (!commands_.count(target))
                    throw std::runtime_error("Missing ASC transfer target");
                StartCommand(target);
                break;
            }
            case 0x8000:
                // Cold route 8DE18/8DE46 and 8D798. The lighting helper
                // asks for light outside scene periods
                // 1..3 and only issues an ASC if the scene light differs.
                if (in_loop_ && !interrupt_requested_)
                    return false;
                if (entry_sequence_ && command_ == 176) {
                    const bool wanted = period_ < 1 || period_ > 3;
                    StartCommand(wanted != light_ ? (wanted ? 153 : 154) : 157);
                } else if (entry_sequence_ && (command_ == 153 || command_ == 154))
                    StartCommand(157);
                else if (entry_sequence_ && command_ == 157 && invite_after_entry_)
                    StartCommand(178);
                else {
                    const auto finished = command_;
                    if (finished == 157 && !invite_after_entry_) entry_sequence_ = false;
                    StartCommand(0);
                    ready_ = true;
                    if (entry_sequence_ && finished == 178 && zoom_delay_ < 0) {
                        zoom_requested_ = true;
                        zoom_delay_ = 15;
                    }
                    return true;
                }
                return true;
            default:
                return false;
            }
        }
        throw std::runtime_error("ASC did not yield");
    } catch (const std::exception &e) {
        error_ = "ASC " + std::to_string(command_) + " at word " + std::to_string(cursor_) + ": " + e.what();
        return false;
    }
}
std::array<float,16> ColdRoomActor::World() const {
    const auto xy=draw_position();
    const float heading=presentation_pose_ ? Wrap(((*presentation_pose_)[2]+180)*pi/180) : heading_;
    const float angle = Wrap(heading + pi), c = std::cos(angle), s = std::sin(angle);
    return {{c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, xy[0], xy[1], z_, 1}};
}
bool ColdRoomActor::FrameCamera(RoomCameraState& camera, bool solo_dialogue) const {
    const bool speaking = solo_dialogue && camera.SingleShot();
    if (!speaking) camera.ReleaseSpeaker();
    if (!camera.walk_weight && !speaking) return true;
    const bool entering = speaking && camera.mode == RoomCameraState::Mode::approaching;
    const auto lens = entering ? camera.target_fov : camera.fov;
    WalkerBounds bounds(lens);
    const auto world=World();
    const RoomJointLayer layer{secondary_nodes_,secondary_clip_,secondary_time_};
    if (!mesh_.MeasureWalker(bounds,world,clip_,time_,blend_elapsed_<blend_ticks_?&blend_:nullptr,&layer))
        return false;
    // The walk lookahead narrows the allowed track to spread motion
    // over several ticks. The return from a portrait must instead use
    // the actual visible edge, including the first tick of walking.
    const float right = bounds.right;
    // Ease toward the visible part of the current motion before a high
    // step or jump reaches the top of the frame. Only evaluate the clip
    // already playing. Never step the action or dispatch a motion key.
    const auto duration = mesh_.Duration(clip_);
    const bool vertical = camera.follow || draw_position()[1] < -250.f;
    // Follow the same clip at the target lens throughout the zoom.
    // Deferring the first prediction to the settled shot would let a
    // raised hand or ear shift the whole room on that one frame.
    const bool portrait = entering || (speaking && camera.mode == RoomCameraState::Mode::close);
    if (bounds.nearest && ((camera.walk_weight && (vertical || camera.framing != 0.f)) || portrait) &&
        time_ < duration) {
        const float eye = portrait ? (entering ? 600.f : camera.z) + camera.shot_lift
                                   : camera.z + camera.lift;
        const float center = portrait ? (entering ? position()[0] : camera.x) + camera.reserve
                                      : camera.x + camera.framing + camera.lateral;
        const unsigned remaining = blend_ticks_ - std::min(blend_ticks_,blend_elapsed_);
        for (const unsigned wait : {2u, 4u, 7u, 10u}) {
            const unsigned advance = 160 * (wait - std::min(remaining,wait));
            const unsigned next = std::min(duration,time_ + advance);
            auto lower = layer;
            if (lower.clip >= 0)
                lower.time = std::min(mesh_.Duration(lower.clip),lower.time + advance);
            auto blend = blend_;
            if (wait < remaining)
                blend.weight = float(blend_elapsed_ + wait) / blend_ticks_;
            WalkerBounds ahead(lens);
            if (!mesh_.MeasureWalker(ahead,world,clip_,next,wait<remaining?&blend:nullptr,&lower))
                return false;
            if (vertical || portrait) bounds.Anticipate(ahead,eye,wait);
            if (portrait) {
                if (ahead.nearest)
                    bounds.for_message = std::max(bounds.for_message,
                                                  center + (ahead.for_message - center) / wait);
                if (next == duration) break;
                continue;
            }
            if (ahead.nearest) {
                bounds.left = std::max(bounds.left, center + (ahead.left - center) / wait);
                bounds.right = std::min(bounds.right, center + (ahead.right - center) / wait);
            }
            if (next == duration) break;
        }
    }
    camera.FitWalker(bounds);
    if (speaking) camera.FitSpeaker(bounds, position(), right);
    return true;
}
bool ColdRoomActor::SpeechAnchor(std::array<float,3>& position) const {
    std::array<float,16> node;
    const RoomJointLayer layer{secondary_nodes_,secondary_clip_,secondary_time_};
    if (!mesh_.NodeWorld(anchor_, {{clip_,time_}}, node, blend_elapsed_ < blend_ticks_ ? &blend_ : nullptr, &layer))
        return false;
    const auto world = World();
    for (unsigned i=0; i<3; ++i)
        position[i] = world[12+i] + world[i]*node[12] + world[4+i]*node[13] + world[8+i]*node[14];
    return true;
}
bool ColdRoomActor::Draw(const std::array<float, 16> &vp, std::vector<uint8_t> &vram, size_t offset,
                         const RoomLighting *lights, RoomDrawBand* band) const {
    if (waiting_for_visit_point_) return true;
    const RoomJointLayer layer{secondary_nodes_,secondary_clip_,secondary_time_};
    return mesh_.Draw({{clip_, time_}}, World(), vp, vram, offset, lights,
                      blend_elapsed_ < blend_ticks_ ? &blend_ : nullptr, &layer, nullptr, band);
}
} // namespace dokodemo::gameplay
