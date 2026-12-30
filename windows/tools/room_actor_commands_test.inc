#pragma once
#include "room_actor_cues.h"
#include <algorithm>
#include <cmath>

namespace dokodemo::gameplay::actor_test {
inline void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Distinguish an actor that finished from one that released the caller but
// kept playing. Do not equate admission of an ASC with either outcome.
inline char ExerciseCommand(ColdRoomActor& actor, unsigned original, unsigned& steps, ActorCueTest& cues) {
    Check(actor.command()==original && !actor.command_ready(),"Command was not admitted cleanly");
    bool transferred=false;
    auto advance=[&] {
        Check(++steps<=20000,"Command did not release its caller");
        cues.Step(actor);
        Check(!actor.activity_mood_write(),"Direct ASC request wrote the ambient activity mood");
        for (auto v:actor.position()) Check(std::isfinite(v),"Invalid actor position");
        if (actor.command() && actor.command()!=original) transferred=true;
    };
    do advance(); while (!actor.command_ready());
    // A normal 8031 yields one frame before 8000 or 8043. A repeating
    // motion may release at 8021 or enter a new loop after that yield.
    if (actor.command()) advance();
    if (!actor.command()) {
        Check(actor.command_ready(),"Finite command did not leave the actor released");
        return transferred ? 'T' : 'D';
    }
    for (unsigned i=0;i<120;++i) {
        advance();
        Check(actor.command()==original && actor.command_ready(),"Unexpected state after a repeat release");
    }
    Check(!transferred && actor.Request(39) && !actor.command_ready(),"Failed to hand off a running loop");
    do advance(); while (!actor.command_ready());
    Check(actor.command()==39,"Follow-up command failed after a repeat");
    return 'R';
}

// SetMood is the same input as GAME21. The door path and the walk to
// point 16 are ordinary commands. Do not select a DAK directly.
inline void VerifyCueGaits(const std::filesystem::path& dir, unsigned model, const ColdRoomActor& initial,
                           ActorSoundRun& run) {
    ActorCueTest gait(dir,model,run);
    for (unsigned cmd:{157u,175u}) {
        for (int mood:{0,1,2,3,4,5}) {
            auto actor=initial;
            gait.Begin(cmd,1+mood);
            actor.SetMood(mood);
            const auto prior=actor.position();
            unsigned steps=0;
            Check(actor.Request(cmd),"Missing movement command");
            Check(ExerciseCommand(actor,cmd,steps,gait)=='D' && actor.position()!=prior &&
                  actor.source_field50()==1 && actor.command_ready(),"Movement did not retire");
            // First eight source DAKs are walk 0..3, then run 0..3.
            constexpr unsigned variant[]{0,1,2,3,3,2};
            gait.CheckGait((cmd==157?0u:4u)+variant[mood]);
        }
    }
    gait.Report("gait");
}

// The normal 169/172 transfers skip the close motion after 8043.
// GAME26 while the door is open returns through that motion instead.
inline void VerifyCueTails(const std::filesystem::path& dir, unsigned model, const ColdRoomActor& initial,
                           ActorSoundRun& run) {
    ActorCueTest tail(dir,model,run);
    for (unsigned cmd:{168u,171u}) {
        for (bool early:{false,true}) {
            auto actor=initial;
            tail.Begin(cmd,7+early);
            Check(actor.RequestRoomControl(cmd),"Missing refrigerator activity");
            bool interrupted=false;
            unsigned opened=0,closed=0,ticks=0;
            while (!actor.command_ready()) {
                Check(++ticks<=2000,"Interrupted motion did not return");
                tail.Step(actor);
                if (actor.scene_pair_requested()==4) {
                    Check(actor.command()==cmd+1 && actor.source_flag25a() && actor.source_field5c()==1,
                          "Wrong opening command or lock");
                    ++opened;
                }
                if (!interrupted && opened && (early || !actor.source_flag25a())) {
                    Check(actor.InterruptCommand() && !actor.command_ready(),
                          "Interrupt bypassed the closing motion");
                    interrupted=true;
                }
                if (actor.scene_pair_requested()==5) {
                    Check(interrupted && actor.command()==cmd+1 && !actor.source_flag25a(),
                          "Interrupted activity transferred to the normal finish");
                    ++closed;
                }
            }
            Check(interrupted && opened==1 && closed==1 && !actor.command() && !actor.source_field5c(),
                  "Missing refrigerator cleanup");
        }
    }
    tail.Report("tail");
}

// The guest's normal room entries use a run. Exercise the shorter
// approach independently at the actor API, with an explicit target.
// This does not claim that a guest conversation requests GAME17.
inline void VerifyGuestWalk(const std::filesystem::path& dir, ColdRoomActor actor, ActorSoundRun& run) {
    dokodemo::gameplay::RoomMesh room;
    std::string error;
    if (!room.Load(dir/"assets/game/post-profile/bg_room.bin",error,true)) throw std::runtime_error(error);
    Check(actor.Request(234),"Missing guest approach");
    for (unsigned i=0;i<512 && actor.command();++i) Check(actor.Advance(),"Guest setup failed");
    const std::array<float,2> goal{0,0};
    Check(!actor.command() && actor.position()==std::array<float,2>{-400,0} &&
          room.DirectActorRoute(actor.position(),goal) && room.ContainsActor(goal),
          "Guest setup did not give a short clear route");
    ActorCueTest walk(dir,5,run);
    walk.Begin(234,9);
    Check(actor.BeginConversationApproach(room,{false,goal}),"Guest walk refused");
    unsigned steps=0;
    while (!actor.ConversationApproachDone()) {
        Check(++steps<=64,"Guest walk did not finish");
        walk.Step(actor);
    }
    Check(actor.position()==goal && actor.source_field50()==1 && !actor.command(),
          "Guest missed the approach center");
    walk.Report("approach");
}

inline void VerifyAllCommands(const std::filesystem::path& dir, ActorSoundRun::Output* output=nullptr) {
    ActorSoundRun run{output};
    for (unsigned model=0;model<6;++model) {
        ColdRoomActor initial;
        std::string error;
        if (!initial.Load(dir,model,1,error)) throw std::runtime_error(error);
        ActorCueTest::CheckSelectors(initial);
        ActorCueTest cues(dir,model,run);
        auto actor=initial;
        std::string states;
        unsigned total=0,longest=0;
        for (unsigned cmd=1;cmd<=1294;++cmd) {
            const bool placeholder=model==5 ? (cmd==261 || cmd==262) :
                                                (cmd==256 || cmd==259 || cmd==260);
            if (placeholder) {
                ActorCueTest::CheckRefused(initial,cmd);
                states+='G';
                continue;
            }
            Check(actor.Request(cmd),"Missing ASC request in the complete bank");
            unsigned steps=0;
            try {
                cues.Begin(cmd);
                states+=ExerciseCommand(actor,cmd,steps,cues);
            } catch (const std::exception& e) {
                throw std::runtime_error("Actor "+std::to_string(model)+" ASC "+std::to_string(cmd)+
                                         " update "+std::to_string(steps)+" "+e.what());
            }
            total+=steps;
            longest=std::max(longest,steps);
            actor=initial;
        }
        ActorCueTest::CheckRefused(initial,0);
        ActorCueTest::CheckRefused(initial,1295);
        cues.Report("base");
        if (model<5) {
            VerifyCueGaits(dir,model,initial,run);
            VerifyCueTails(dir,model,initial,run);
        } else VerifyGuestWalk(dir,initial,run);
        if (output) continue;
        std::cout<<"Command run "<<model<<" steps="<<total<<" longest="<<longest<<" states="<<states<<'\n';
    }
    run.Report();
}
} // namespace dokodemo::gameplay::actor_test
