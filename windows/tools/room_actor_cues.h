#pragma once
#include "gameplay/cold_room_actor.h"
#include <iostream>
#include <stdexcept>

namespace dokodemo::gameplay {

// Compare an update with a separate read of the motion file. A script can
// change the clip, or even request the same clip again, after sampling it.
// Only the cursor at entry identifies the sounds due on this update.
class ActorCueTest {
    struct Key { unsigned tick, word, index; };
    struct Clip { unsigned length; std::vector<Key> keys; };
    unsigned model_;
    std::vector<Clip> clips_;
    std::string hits_;
    std::set<unsigned> moving_;
    unsigned events_ = 0, last_ = 0, between_ = 0, blended_ = 0, restarts_ = 0;

  public:
    ActorCueTest(const std::filesystem::path& dir, unsigned model) : model_(model) {
        RoomMesh mesh;
        std::string error;
        if (!mesh.Load(dir/"assets/game/post-profile"/("actor-"+std::to_string(model)+".bin"),error))
            throw std::runtime_error(error);
        for (unsigned i=0;mesh.Duration(i);++i) {
            Clip clip{mesh.Duration(i),{}};
            for (auto [at,word]:mesh.SoundKeys(i)) {
                clip.keys.push_back({at,word,unsigned(hits_.size())});
                hits_+=at>clip.length?'X':'.';
            }
            clips_.push_back(std::move(clip));
        }
    }

    void Step(ColdRoomActor& actor) {
        const auto& clip=clips_.at(actor.clip_);
        if (!actor.command_ready() && actor.source_field50()==0)
            moving_.insert(actor.clip_);
        const unsigned tick=actor.time_;
        const bool blend=actor.blend_elapsed_<actor.blend_ticks_;
        const bool restart=tick==clip.length && !actor.wait_clip_;
        const bool start=actor.first_sample_ || restart;
        if (tick>clip.length || (tick<clip.length && tick%160))
            throw std::runtime_error("Invalid motion cursor");
        if (!actor.Advance()) throw std::runtime_error("Actor update failed: "+actor.error());
        const auto& sounds=actor.sounds();
        if (blend) ++blended_;
        else if (restart) ++restarts_;
        size_t used=0;
        for (const auto& k:clip.keys) {
            // Positive ticks belong to 1..160, 161..320, etc. A final key
            // counts on the last advancing update, never on a held tail.
            if (blend || k.tick>clip.length) continue;
            const bool due=k.tick ? tick<clip.length && (k.tick-1)/160==tick/160 : start;
            if (!due) continue;
            if (used==sounds.size()) throw std::runtime_error("Motion skipped a scheduled cue");
            const auto& actual=sounds[used++];
            if (actual.bank!=model_ || actual.group!=((k.word>>16)&255) ||
                actual.sequence!=(k.word&255) || actual.volume!=((k.word>>8)&255) || !actual.scaled)
                throw std::runtime_error("Motion cue order, bank or gain changed");
            auto& hit=hits_.at(k.index);
            hit=hit=='.'?'1':'R';
            ++events_;
            last_+=k.tick==clip.length;
            between_+=k.tick%160!=0;
        }
        if (used!=sounds.size()) throw std::runtime_error("Unexpected motion cue");
    }

    void CheckGait(unsigned clip) {
        if (moving_!=std::set<unsigned>{clip})
            throw std::runtime_error("Wrong movement clip for mood");
        moving_.clear();
    }

    void Report(const char* role) const {
        std::cout<<"Command cues "<<role<<' '<<model_<<" events="<<events_<<" last="<<last_<<" off_grid="<<between_
                 <<" blend="<<blended_<<" restarts="<<restarts_<<" states="<<hits_<<'\n';
    }
};
} // namespace dokodemo::gameplay
