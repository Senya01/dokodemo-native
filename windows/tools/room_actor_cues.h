#pragma once
#include "gameplay/cold_room_actor.h"
#include "core_hash.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace dokodemo::gameplay {

// Independent room_cap_audio_reference.py PCM for both the standalone
// port sweep and the three simultaneous requests from a Shiritori loss.
struct PortPcmReference {
    unsigned seq, second_start, first_end, second_end, frames;
    const char* stereo[5];
};
inline constexpr PortPcmReference port_pcm_references[] = {
    {1,3925,70075,73162,76249,{
        "78da1e5582f2533831a0de56b1b85928c471260ea0d93eb9b7f9658e5e32e2f8",
        "f329208ca3be20acf6457c51af1a9c1c1014527c2bc8016a2fac04e5f27c619f",
        "94a298eb0cef5c90d03f78ed9a53967b242384978094a9339b273e8b9198c5c0",
        "f0c351c8c08ef2ac294691aa0f5d174845a58acba82f39a782eb24da1d8fed18",
        "3fd871cdcb6a2b660f2840376fab2a5248c96d1d3e306d3c1af2dd6051d675b5"}},
    {3,0,16660,33320,33320,{
        "f3818df9fee756f412035f6667f55b2089f20853a1922e0a0d756b5dd71aec45",
        "46ed20f16fccfbe70704151c4d5e3fc80cc9ca637eebd299715ae1ad1861978a",
        "ca26154fda5c7650d28fa10db5eefde73e7eaff404cc13d3fdeaa07bea686e6f",
        "63852fccdf505d47382d5aff13dcc8ed634ea74cca33a0576c94cb1e2eda927d",
        "100ae0b8104991d543251f42df4f8f05745a4faaa959501ed9e7c24409e7dd40"}}
};

// The same traversal runs in the actor test and in the null player test.
// The digest includes the request boundaries and actual event positions.
// A repeated cue in another update must not disappear into a set of IDs.
struct ActorSoundRun {
    struct Output {
        virtual ~Output() = default;
        virtual void Begin() = 0;
        virtual void Submit(unsigned tick, const RoomSound& sound) = 0;
    };
    Output* output;
    unsigned sequences=0, updates=0, tick=0, events=0;
    core::Sha256 journal;

    void Begin(unsigned model, unsigned command, unsigned branch=0) {
        const std::uint32_t fields[]{0,model,command,branch,tick,0};
        journal.update(reinterpret_cast<const std::uint8_t*>(fields),sizeof(fields));
        ++sequences;
        tick=0;
        if (output) output->Begin();
    }

    void Frame(const std::vector<RoomSound>& sounds) {
        ++tick;
        ++updates;
        for (const auto& s:sounds) {
            const std::uint32_t fields[]{tick,s.bank,s.group,s.sequence,s.volume,s.scaled};
            journal.update(reinterpret_cast<const std::uint8_t*>(fields),sizeof(fields));
            ++events;
            if (output) output->Submit(tick,s);
        }
    }

    void Report() const {
        std::cout<<"Actor sounds runs="<<sequences<<" updates="<<updates<<" events="<<events
                 <<" sha256="<<core::hex_digest(journal.digest())<<'\n';
    }
};

// Compare an update with a separate read of the motion file. A script can
// change the clip, or even request the same clip again, after sampling it.
// Only the cursor at entry identifies the sounds due on this update.
class ActorCueTest {
    struct Key { unsigned tick, word, index; int node; };
    struct Clip { unsigned length; std::vector<Key> keys; };
    ActorSoundRun& run_;
    unsigned model_;
    bool first_pass_=true;
    std::vector<Clip> clips_;
    std::string hits_;
    std::set<unsigned> moving_;
    unsigned events_ = 0, last_ = 0, between_ = 0, blended_ = 0, restarts_ = 0;

  public:
    // A non-yielding command must leave even a busy actor alone.
    static void CheckRefused(const ColdRoomActor& initial, unsigned record) {
        auto actor = initial;
        if (!actor.Request(39) || !actor.Advance() || !actor.command())
            throw std::runtime_error("No motion running before rejected command");
        const auto cursor = actor.cursor_;
        const auto clip = actor.clip_;
        const auto time = actor.time_;
        if (actor.Request(record) || actor.command()!=39 || actor.cursor_!=cursor ||
            actor.clip_!=clip || actor.time_!=time || !actor.Advance() || actor.command()!=39)
            throw std::runtime_error("Refused command replaced active motion");
        if (!actor.RequestConversationControl(157) || actor.Request(record) ||
            actor.pending_activity_!=157u || !actor.Advance() || actor.command()!=157)
            throw std::runtime_error("Refused command lost a pending movement");
    }

    static void CheckWeightedSound(const std::filesystem::path& dir) {
        // 686 ends with a motion that also authors foot sounds on four of
        // the five residents. At posture 4 the legs keep motion 13.
        for (unsigned model=0; model<5; ++model) {
            ColdRoomActor actor;
            std::string error;
            if (!actor.Load(dir,model,1,error)) throw std::runtime_error(error);
            constexpr unsigned final[]{82,68,22,80,90};
            constexpr unsigned upper[]{3,3,2,2,3}, lower[]{0,1,2,1,1};
            const auto target=actor.clips_.at(final[model]);
            if (!actor.Request(686)) throw std::runtime_error("Missing seat command");
            unsigned heard=0;
            for (unsigned frame=0; !actor.command_ready(); ++frame) {
                const bool watched=actor.clip_==target;
                if (watched && (actor.field50_!=4 || actor.secondary_clip_!=int(actor.clips_.at(13))))
                    throw std::runtime_error("Lost lower channel before seat sound");
                if (frame>=3000 || !actor.Advance()) throw std::runtime_error("Seat did not release");
                if (watched) heard+=unsigned(actor.sounds().size());
            }
            if (heard!=upper[model] || actor.sound_keys_.at(target).size()!=upper[model]+lower[model])
                throw std::runtime_error("Unweighted seated sound on model "+std::to_string(model));
        }
    }

    static void CheckTurns(const std::filesystem::path& dir) {
        RoomMesh room;
        std::string error;
        if (!room.Load(dir/"assets/game/post-profile/bg_room.bin",error,true)) throw std::runtime_error(error);
        for (unsigned model=0; model<6; ++model) {
            ColdRoomActor initial;
            if (!initial.Load(dir,model,1,error)) throw std::runtime_error(error);
            for (unsigned mode=0; mode<8; ++mode) {
                for (bool approach:{false,true}) {
                    auto actor=initial;
                    actor.SetMood(2);
                    if (!actor.Parameter(0,mode) || !actor.StartLogical(9))
                        throw std::runtime_error("No pre-turn pose");
                    actor.heading_=0;
                    const auto check=[&](unsigned upper, int lower) {
                        if (actor.clip_!=actor.clips_.at(upper) ||
                            actor.secondary_clip_!=(lower<0 ? -1 : int(actor.clips_.at(unsigned(lower)))))
                            throw std::runtime_error("Incorrect turn tracks for posture "+std::to_string(mode));
                    };
                    const unsigned idle=model==5 ? 2 : 10;
                    const int seat=mode==3 ? 12 : mode==4 || mode==5 ? 13 : -1;
                    const int after=seat>=0 && model==5 ? 3 : seat;
                    check(idle,after);
                    if (!(approach ? actor.BeginConversationApproach(room,{true,{}}) : actor.Parameter(2,0)) ||
                        !actor.turning_) throw std::runtime_error("In-place turn refused");
                    if (mode<2) check(idle,model==5 ? 3 : 14);
                    else if (mode==3 || mode==5) check(model==5 ? 4 : mode==3 ? 15 : 16,-1);
                    else check(idle,after);
                    unsigned steps=0;
                    const auto blend=actor.blend_ticks_;
                    const unsigned rate=mode==0 ? 8 : mode==1 ? 10 : 2;
                    unsigned seek_notes=0;
                    constexpr float radians=0.01745329238474369f;
                    while (!actor.ConversationApproachDone()) {
                        if (++steps>90 || !actor.Advance()) throw std::runtime_error("Unfinished in-place turn");
                        if (std::abs(actor.heading_-float(std::min(180u,rate*steps))*radians)>0.00001f)
                            throw std::runtime_error("Incorrect rotation for posture "+std::to_string(mode));
                        if (actor.ConversationApproachDone()) continue;
                        const auto expected=[&](unsigned track) {
                            if (steps<=blend) return 0u;
                            const auto frames=actor.mesh_.Duration(track)/160;
                            if (!frames) throw std::runtime_error("No turn duration");
                            return 160*((steps-blend-1)%frames+1);
                        };
                        if (actor.time_!=expected(actor.clip_) ||
                            (actor.secondary_clip_>=0 && actor.secondary_time_!=expected(unsigned(actor.secondary_clip_))))
                            throw std::runtime_error("Turn restarted at the wrong sample");
                        if (model==1 && mode==3 && actor.time_==160) {
                            const auto& notes=actor.sounds();
                            if (notes.size()!=1 || notes[0].group!=3 || notes[0].sequence!=17 || notes[0].volume!=70)
                                throw std::runtime_error("Robo turn lost first-step sound");
                            ++seek_notes;
                        }
                    }
                    if (model==1 && mode==3 && seek_notes!=3)
                        throw std::runtime_error("Wrong number of Robo turn steps");
                    if (steps!=(180+rate-1)/rate || actor.field50_!=(mode==0 ? 1 : mode))
                        throw std::runtime_error("Incorrect posture after turn");
                    check(idle,after);
                    // Repeating the target does not start a second turn clip.
                    if (!actor.Parameter(2,0)) throw std::runtime_error("Settled heading refused");
                    check(idle,after);
                    if (!actor.Advance() || !actor.ConversationApproachDone())
                        throw std::runtime_error("A settled heading still owns the turn");
                    // Cross the seam in the negative direction, including a
                    // partial step. Use a fresh movement owner in each case.
                    actor.heading_=-172*radians;
                    if (!actor.Parameter(0,mode) || !actor.Parameter(2,uint32_t(-10)))
                        throw std::runtime_error("Reverse turn refused");
                    steps=0;
                    while (!actor.ConversationApproachDone()) {
                        if (++steps>10 || !actor.Advance()) throw std::runtime_error("Unfinished reverse turn");
                        const float angle=actor.heading_/radians;
                        const float expected=-172.f-std::min(18u,rate*steps);
                        if (std::abs(std::remainder(angle-expected,360.f))>0.001f)
                            throw std::runtime_error("Reverse turn crossed the wrong seam");
                    }
                }
            }
        }
    }

    static void CheckSeats(const std::filesystem::path& dir) {
        for (unsigned model=0; model<6; ++model) {
            ColdRoomActor actor;
            std::string error;
            if (!actor.Load(dir,model,1,error)) throw std::runtime_error(error);
            const auto select=[&](unsigned command, unsigned frames) {
                if (!actor.Request(command)) throw std::runtime_error("Seat command refused");
                for (unsigned i=0; i<frames; ++i)
                    if (!actor.Advance()) throw std::runtime_error(actor.error());
            };
            const auto pair=[&](unsigned mode, unsigned upper, int lower) {
                if (actor.source_field50()!=mode || actor.clip_!=actor.clips_.at(upper) ||
                    actor.secondary_clip_!=(lower<0 ? -1 : int(actor.clips_.at(unsigned(lower)))))
                    throw std::runtime_error("Wrong seat layers for model "+std::to_string(model)+
                                             " posture "+std::to_string(mode));
            };
            if (model<5) {
                select(261,24);
                pair(3,8,12);
                select(722,17);
                constexpr unsigned expression[]{35,103,24,39,108};
                pair(4,expression[model],13);
                select(509,115);
                pair(5,8,13);
            }
            // B800 resolves 13/14 before the mood-dependent standard idle.
            for (int mood=0; mood<=5; ++mood) {
                constexpr unsigned idle[]{8,9,10,11,11,10};
                actor.SetMood(mood);
                for (unsigned posture=0; posture<8; ++posture) {
                    if (!actor.Parameter(0,posture)) throw std::runtime_error("Actor posture failed");
                    for (unsigned logical:{13u,14u}) {
                        if (!actor.StartLogical(logical)) throw std::runtime_error("No seated idle");
                        const int lower=posture==3 ? 12 : posture==4 || posture==5 ? 13 : -1;
                        pair(posture,model==5 ? 2 : idle[mood],model==5 && lower>=0 ? 3 : lower);
                    }
                }
            }
        }
    }

    static void CheckSelectors(const ColdRoomActor& initial) {
        // Compared with the independent BA60 scan from the shipped ASQ headers.
        constexpr unsigned guest[]{0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,4,4};
        for (unsigned index=0; index<std::size(guest); ++index) {
            if (initial.LogicalMotion(index+1)!=(initial.species_==5 ? guest[index] : index))
                throw std::runtime_error("Wrong logical motion selector");
        }
    }

    ActorCueTest(const std::filesystem::path& dir, unsigned model, ActorSoundRun& run)
        : run_(run), model_(model) {
        RoomMesh mesh;
        std::string error;
        if (!mesh.Load(dir/"assets/game/post-profile"/("actor-"+std::to_string(model)+".bin"),error))
            throw std::runtime_error(error);
        for (unsigned i=0;mesh.Duration(i);++i) {
            Clip clip{mesh.Duration(i),{}};
            for (auto [at,word,node]:mesh.SoundKeys(i)) {
                clip.keys.push_back({at,word,unsigned(hits_.size()),node});
                hits_+=at>clip.length?'X':'.';
            }
            clips_.push_back(std::move(clip));
        }
    }

    void Begin(unsigned command, unsigned branch=0) {
        first_pass_=true;
        run_.Begin(model_,command,branch);
    }

    void Step(ColdRoomActor& actor) {
        const auto slot=actor.clip_;
        const auto& clip=clips_.at(slot);
        if (!actor.command_ready() && actor.source_field50()==0)
            moving_.insert(actor.clip_);
        const unsigned tick=actor.time_;
        const int lower=actor.secondary_clip_;
        const unsigned lower_tick=actor.secondary_time_;
        const auto belongs_to_lower=[&](const Key& k) {
            for (unsigned node:actor.secondary_nodes_)
                if (int(node)==k.node) return true;
            return false;
        };
        const bool blend=actor.blend_elapsed_<actor.blend_ticks_;
        const bool restart=tick==clip.length && !actor.wait_clip_;
        const bool start=actor.first_sample_ || restart;
        const bool turn=actor.turning_;
        if (tick>clip.length || (tick<clip.length && tick%160))
            throw std::runtime_error("Invalid motion cursor");
        if (!actor.Advance()) throw std::runtime_error("Actor update failed: "+actor.error());
        const auto& sounds=actor.sounds();
        // Observe the next cursor without consulting the production pass flag.
        const bool changed=slot!=actor.clip_ || lower!=actor.secondary_clip_;
        const bool seek=!changed && tick==clip.length && (actor.time_==0 || (turn && restart));
        if (blend) ++blended_;
        else if (restart) ++restarts_;
        size_t used=0;
        auto consume=[&](const Key& k, unsigned duration) {
            if (used==sounds.size()) throw std::runtime_error("Motion skipped a scheduled cue");
            const auto& actual=sounds[used++];
            if (actual.bank!=model_ || actual.group!=((k.word>>16)&255) ||
                actual.sequence!=(k.word&255) || actual.volume!=((k.word>>8)&255) || !actual.scaled)
                throw std::runtime_error("Motion cue order, bank or gain changed");
            auto& hit=hits_.at(k.index);
            hit=hit=='.'?'1':'R';
            ++events_;
            last_+=k.tick==duration;
            between_+=k.tick%160!=0;
        };
        for (const auto& k:clip.keys) {
            // Positive ticks belong to 1..160, 161..320, etc. A final key
            // counts on the last advancing update, never on a held tail.
            if (blend || k.tick>clip.length) continue;
            const bool first_only=k.word>>24==7;
            if (first_only && !first_pass_) continue;
            const bool due=((turn && restart) || (first_only && seek)) ? k.tick==160 :
                           k.tick ? tick<clip.length && (k.tick-1)/160==tick/160 : start;
            // Direct cursor seeks at 89954 use the original object list.
            if (lower>=0 && k.tick && !(turn && restart) && !(first_only && seek) && belongs_to_lower(k)) continue;
            if (due) consume(k,clip.length);
        }
        if (lower>=0 && !blend) {
            const auto& legs=clips_.at(lower);
            for (const auto& k:legs.keys) {
                if (turn && lower_tick==legs.length) {
                    if (k.tick==160) consume(k,legs.length);
                } else if (belongs_to_lower(k) && k.tick && k.tick<=legs.length &&
                           lower_tick<legs.length && (k.tick-1)/160==lower_tick/160)
                    consume(k,legs.length);
            }
        }
        if (used!=sounds.size()) throw std::runtime_error("Unexpected motion cue");
        if (changed) first_pass_=true;
        else if (seek) first_pass_=false;
        run_.Frame(sounds);
    }

    void CheckGait(unsigned clip) {
        if (moving_!=std::set<unsigned>{clip})
            throw std::runtime_error("Wrong movement clip for mood");
        moving_.clear();
    }

    void Report(const char* role) const {
        if (run_.output) return;
        std::cout<<"Command cues "<<role<<' '<<model_<<" events="<<events_<<" last="<<last_<<" off_grid="<<between_
                 <<" blend="<<blended_<<" restarts="<<restarts_<<" states="<<hits_<<'\n';
    }
};
} // namespace dokodemo::gameplay
