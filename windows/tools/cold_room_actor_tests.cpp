#include "gameplay/cold_room_actor.h"
#include "room_actor_commands_test.inc"
#include "gameplay/room_motion_effects.h"
#include "gameplay/room_activity_phase.h"
#include "gameplay/room_camera.h"
#include "gameplay/room_conversation_flow.h"
#include "gameplay/room_talk_renderer.h"
#include "gameplay/pokepi_raster.h"
#include "gameplay/room_activity_selector.h"
#include "gameplay/roof_scene.h"
#include <fstream>
#include "recovered/rng_native.h"
#include <set>
#include <deque>
#include <tuple>
#include <algorithm>

#include <cmath>
#include <iostream>
#include <stdexcept>

using dokodemo::gameplay::ColdRoomActor;

namespace {
void Check(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}

void Step(ColdRoomActor &actor) {
    Check(actor.Advance(), "ASC/DAK update failed");
}

// The three repeating conversation poses each have one type-7 sound.
// The first pass has an eight-update blend. On a same-motion restart,
// B624 seeks to 160 before B63C marks the new pass. Only a key exactly
// at that seek position can fire again in this transition.
void VerifyFirstPassSounds(const std::filesystem::path& dir) {
    unsigned wrong=0, checked=0, heard=0;
    for (unsigned bank=0;bank<5;++bank) {
        ColdRoomActor actor;
        std::string error;
        if (!actor.Load(dir,bank,1,error)) throw std::runtime_error(error);
        for (unsigned round=0;round<2;++round) {
            for (unsigned command:{37u,44u,49u}) {
                const unsigned key=command==37 ? 4 : command==44 ? (bank==1?6:1) : (bank==3?8:4);
                const unsigned duration=command==37 ? 8 : command==44 ? 16 : 12;
                Check(actor.Request(command),"First-pass request refused");
                std::vector<unsigned> frames;
                unsigned release=0;
                for (unsigned update=1;update<=100;++update) {
                    Step(actor);
                    if (!release && actor.command_ready()) release=update;
                    for (const auto& sound:actor.sounds()) {
                        Check(sound.bank==bank && sound.group==3 && sound.scaled && sound.volume,
                              "First-pass voice has the wrong bank or gain");
                        frames.push_back(update);
                    }
                }
                std::vector<unsigned> expected{9+key};
                if (key==1) expected.push_back(10+duration);
                Check(release==10+duration && actor.command_ready() && actor.command()==command,
                      "Unexpected conversation pose release");
                std::cout<<"First-pass actor "<<bank<<" command "<<command<<" round "<<round
                         <<" release "<<release<<" sounds";
                for (auto frame:frames) std::cout<<' '<<frame;
                std::cout<<'\n';
                wrong+=frames!=expected;
                heard+=unsigned(frames.size());
                ++checked;
            }
        }
    }
    std::cout<<"First-pass poses "<<checked<<" events "<<heard<<" wrong "<<wrong<<'\n';
    Check(checked==30 && heard==38 && wrong==0,"Missing or repeating first-pass sound");
}

// Fixed Z-up orthographic camera for an isolated raster check. All activity
// frames here use the same model, placement, viewport and lighting parameters.
uint64_t PosePixels(const ColdRoomActor &actor) {
    const std::array<float,16> camera{
        .0006f,0,0,0, 0,0,.0001f,0, 0,.0012f,0,0, -.36f,-.62f,0,1};
    constexpr size_t pixels = 512*272;
    std::vector<uint8_t> vram(10*pixels);
    Check(actor.Draw(camera,vram,0), "activity mesh render failed");
    uint64_t digest = 1469598103934665603ull;
    unsigned visible = 0;
    for (size_t i=0; i<4*pixels; ++i) {
        visible += vram[i] != 0;
        digest = (digest ^ vram[i]) * 1099511628211ull;
    }
    Check(visible > 0, "activity sample rendered no model");
    return digest;
}

#include "room_motion_effect_test.inc"

void VerifyActivities(const std::filesystem::path &dir, const ColdRoomActor &after_farewell) {
    using namespace dokodemo::gameplay;
    RoomActivitySelector selector;
    std::string error;
    if (!selector.Load(dir / "assets/game/post-profile", error)) throw std::runtime_error(error);
    Check(after_farewell.source_field50() == 1 && after_farewell.source_field58() == 0,
          "B194 actor posture or KSC location after farewell");
    ColdRoomActor quiet = after_farewell;
    quiet.SetMood(3);
    Check(!quiet.RequestActivity(13), "logical motion must not become a script activity");
    for (unsigned t = 0; t < 180; ++t)
        Step(quiet);  // Earlier ASC keeps evolving through the genuine quiet standing variant.
    std::set<unsigned> tested;
    std::set<uint64_t> stationary_poses;
    for (int period = 0; period < 6; ++period) for (int mood : {0,1}) {
        const RoomActivityInputs inputs{true,0,int(after_farewell.source_field58()),
                                       int(after_farewell.source_field50()),period,mood,false};
        dokodemo::recovered::RngNativeOwner rng;
        rng.ImportCurrentState64(1, 1, "cold room ASC selector test");
        for (unsigned trial = 0; trial < 500; ++trial) {
            const auto choice = selector.Select(inputs,rng);
            if (!choice.command || !tested.insert(*choice.command).second) continue;
            const auto id = *choice.command;
            ColdRoomActor actor = after_farewell;
            actor.SetMood(mood);
            Check(actor.Request(id), "selected job missing from actor bundle");
            unsigned tv_requests = 0, flag_writes = 0, samples = 0;
            bool released = false;
            for (unsigned tick = 0; tick < 8000 && actor.command(); ++tick) {
                if (!actor.Advance())
                    throw std::runtime_error("Room activity " + std::to_string(id) + " " + actor.error());
                released |= actor.command_ready();
                if (tick == 27 && (id == 341 || id == 344 || id == 346))
                    stationary_poses.insert(PosePixels(actor));
                if (actor.game28_write() == 1) ++flag_writes;
                if (actor.scene_pair_requested() == 0) ++tv_requests;
                if (tick % 13 == 0) {
                    std::array<float,3> node;
                    if (!actor.SpeechAnchor(node))
                        throw std::runtime_error("Room joint/DAK sampling failed in ASC " + std::to_string(id));
                    ++samples;
                }
            }
            Check(released && samples && actor.command() == 0, "selected finite ASC did not complete");
            const auto xy = actor.position();
            if (id == 444 || id == 445)
                Check(xy[0] == -1200 && xy[1] == -100 && flag_writes == 1 && tv_requests == 1,
                      "television walk or source scene effects");
            else if (id == 424)
                Check(xy[0] == -500 && xy[1] == -500, "ASC424 source coordinate");
        }
    }
    Check(stationary_poses.size() == 3, "stationary activities must render their distinct source poses");
    Check(tested.size() == 43 && tested.count(344) && tested.count(346),
          "cold first activity corpus changed");
}
void VerifyWait23(const ColdRoomActor &after_farewell) {
    auto actor = after_farewell;
    {
        auto seated = actor;
        Check(seated.RequestActivity(445), "Start the source posture-three activity");
        Step(seated);
        for (unsigned t = 0; t < 2000 && !seated.command_ready(); ++t) Step(seated);
        Check(seated.command_ready() && seated.source_field50() == 3,
              "Activity 445 did not leave the actor in posture three");
        Check(seated.RequestConversationControl(147), "Posture-three conversation action refused");
        Step(seated);
        Check(seated.started_activity() == 147, "Actor did not start the requested stand-up action");
        for (unsigned t = 0; t < 2000 && !seated.command_ready(); ++t) Step(seated);
        Check(seated.command_ready() && seated.source_field50() == 1 && !seated.source_flag25a(),
              "Conversation action did not release the actor in standing posture");
    }
    {
        auto event_actor = actor;
        Check(event_actor.RequestActivity(409), "neutral activity before an ordinary talk");
        Step(event_actor);
        Check(event_actor.started_activity() == 409 && !event_actor.command_ready() &&
              !event_actor.RequestActivity(374) && !event_actor.RequestRoomControl(157),
              "neutral VM must retain a busy motion");
        Check(!event_actor.RequestConversationControl(409) &&
              event_actor.RequestConversationControl(178) && event_actor.command() == 409,
              "ordinary VM request must use its own admitted command domain");
        Step(event_actor);
        Check(event_actor.started_activity() == 178, "conversation turn was not admitted");
        for (unsigned t=0;t<120;++t) {
            Check(!event_actor.zoom_requested() && !event_actor.talk_ready(),
                  "ordinary turn replayed the first-introduction script");
            Step(event_actor);
        }
        Check(event_actor.RequestConversationControl(156), "conversation TV-off request");
        bool tv_off = false;
        for (unsigned t=0;t<2000 && !event_actor.command_ready();++t) {
            Step(event_actor);
            tv_off |= event_actor.scene_pair_requested() == 1;
        }
        Check(event_actor.command_ready() && tv_off, "conversation TV-off did not own its scene effect");
    }
    {
        auto lamp = actor;
        Check(!lamp.RequestActivity(153) && !lamp.RequestRoomControl(344),
              "room lighting and activity domains must stay distinct");
        for (const unsigned command : {153u,153u,157u,154u}) {
            Check(lamp.RequestRoomControl(command) && !lamp.command_ready(), "lamp control request");
            unsigned writes = 0;
            for (unsigned t=0;t<2000 && !lamp.command_ready();++t) {
                Step(lamp);
                if (lamp.lamp_write()) {
                    ++writes;
                    Check(*lamp.lamp_write()==(command==153), "ASC8030 light argument");
                }
            }
            Check(lamp.command_ready() && writes==(command!=157),"fresh light write per admitted ASC");
        }
    }
    unsigned prior_ticks = 0;
    for (const unsigned command : {336u,409u,409u}) {
        Check(actor.RequestActivity(command) && !actor.command_ready(), "new wait23 registration");
        unsigned ticks = 0;
        for (; ticks < 500; ++ticks) {
            Step(actor);
            Check((ticks == 0) == actor.started_activity().has_value(), "B774 entry occurrence");
            if (actor.command_ready()) break;
        }
        // ASC409 has another 8010 and a four-pass loop AFTER the first
        // finite loop of three. That loop pop cannot wake 13848.
        Check(command == 336 ? ticks >= 80 && ticks < 100 : ticks >= 300 && ticks < 325,
              "wait23 resumed at an intermediate loop or missed the owning return");
        if (command == 409 && prior_ticks >= 300)
            Check(ticks == prior_ticks, "same ASC request did not restart its whole record");
        std::cout << "ASC " << command << " resumed after " << ticks << " actor updates from entry\n";
        prior_ticks = ticks;
        for (unsigned delay=0; delay<33; ++delay) Step(actor);
    }
}
void VerifyInterrupt(const ColdRoomActor& after_farewell) {
    auto actor = after_farewell;
    Check(actor.RequestActivity(395), "ASC395 admission");
    for (unsigned t=0;t<30 && !actor.source_field5c();++t) Step(actor);
    Check(actor.command()==395 && actor.source_field5c()==1 && actor.source_flag25a() &&
          actor.source_field50()==1 && !actor.command_ready(), "ASC395 source interrupt gate");
    auto normal = actor;
    Check(actor.InterruptCommand() && !actor.command_ready() &&
          actor.source_field5c()==1 && actor.command()==395, "GAME26 lookahead must preserve active 395");
    Step(actor);
    Check(actor.source_field50()==2 && actor.source_flag25a(), "locked ASC395 prefix skipped");
    bool cleanup = false;
    for (unsigned t=0;t<1500 && !actor.command_ready();++t) {
        Step(actor);
        cleanup |= !actor.source_flag25a() && actor.source_field5c()==1 && actor.source_field50()==2;
    }
    Check(cleanup && actor.command_ready() && !actor.command() && actor.source_field50()==1 &&
          !actor.source_field5c(), "8043 cleanup/owning 8000 return");

    // The normal record has seven loop passes. Interrupt once inside one
    // of those frames, then independently interrupt the final locked section.
    bool loop_interrupt = false;
    unsigned locked_pairs = 0, previous_posture = normal.source_field50();
    for (unsigned t=0;t<2000 && !normal.command_ready();++t) {
        Step(normal);
        if (!loop_interrupt && normal.source_field5c() && !normal.source_flag25a()) {
            auto loop = normal;
            Check(loop.InterruptCommand() && !loop.command_ready(), "interrupt in a live loop");
            Step(loop);
            Check(loop.source_field50()==2 && !loop.source_flag25a(), "interrupt skipped its own cleanup");
            for (unsigned n=0;n<600 && !loop.command_ready();++n) Step(loop);
            Check(loop.command_ready() && !loop.command() && !loop.source_field5c(), "interrupted loop leaked its frame");
            loop_interrupt = true;
        }
        if (normal.source_field50()==2 && previous_posture!=2 && normal.source_flag25a()) {
            if (++locked_pairs == 2) {
                auto locked = normal;
                Check(locked.InterruptCommand() && !locked.command_ready(), "late locked 395 interruption");
                for (unsigned n=0;n<600 && !locked.command_ready();++n) Step(locked);
                Check(locked.command_ready() && locked.command()==395 && locked.source_flag25a() &&
                      !locked.source_field5c() && locked.source_field50()==1, "8041 release before root return");
            }
        }
        previous_posture = normal.source_field50();
    }
    Check(loop_interrupt && locked_pairs==2 && normal.command_ready() && normal.command()==395 &&
          !normal.source_flag25a(), "normal 395 owns its 8031 rather than the interrupted exit");

    // Separate lookahead case: 336 has no 8043. Direct component call,
    // independent of KSC applicability, distinguishes immediate 25E from stop.
    auto simple = after_farewell;
    Check(simple.RequestActivity(336), "ASC336 admission");
    Step(simple);
    Check(!simple.command_ready() && simple.InterruptCommand() && simple.command_ready() &&
          simple.command()==336, "8000 lookahead without 8043");
}
void VerifyRepeated(const std::filesystem::path &dir, const ColdRoomActor &after_farewell) {
    using namespace dokodemo::gameplay;
    RoomActivitySelector selector;
    std::string error;
    if (!selector.Load(dir / "assets/game/post-profile", error)) throw std::runtime_error(error);
    using State = std::tuple<unsigned,unsigned,bool>;
    std::deque<std::pair<ColdRoomActor,bool>> pending{{after_farewell,false}};
    std::set<State> retained{{after_farewell.source_field58(), after_farewell.source_field50(), false}};
    std::set<unsigned> jobs;
    bool repeated = false, early_blocked = false, tv_off = false;
    while (!pending.empty()) {
        const auto [source, source_flag] = std::move(pending.front());
        pending.pop_front();
        std::set<unsigned> sampled;
        for (int mood : {0,1,3}) for (int period=0; period<6; ++period) {
            const RoomActivityInputs inputs{false,0,int(source.source_field58()),int(source.source_field50()),
                                            period,mood,source_flag};
            dokodemo::recovered::RngNativeOwner rng;
            rng.ImportCurrentState64(747,1,"Repeated room activity choices");
            for (unsigned trial=0; trial<180; ++trial) {
                const auto selection = selector.Select(inputs,rng);
                if (!selection.command || !sampled.insert(*selection.command).second) continue;
                const unsigned id = *selection.command;
                auto actor = source;
                bool flag = source_flag;
                actor.SetMood(mood);
                const auto before = actor.command();
                Check(actor.RequestActivity(id) && actor.command()==before && !actor.command_ready(),
                      "activity reservation must not enter or inherit readiness");
                Check(!actor.RequestActivity(id),"duplicate pending activity");
                unsigned delay = 0;
                bool awake = false;
                for (unsigned tick=0; tick<8000; ++tick) {
                    Step(actor);
                    Check((tick==0 && actor.started_activity()==id) || (tick>0 && !actor.started_activity()),
                          "activity start occurrence");
                    if (actor.game28_write()) flag = *actor.game28_write()!=0;
                    if (actor.scene_pair_requested() == 1) tv_off = true;
                    if (!awake && actor.command_ready()) {
                        awake = true;
                        delay = 30 + rng.NextC3234()%31;
                    } else if (awake && --delay==0) break;
                    else if (!awake) {
                        Check(!actor.RequestActivity(id),"wait23 was not ready for replacement");
                        early_blocked = true;
                    }
                }
                Check(awake && delay==0,"13848 wait and following delay did not finish");
                jobs.insert(id);
                const State state{actor.source_field58(),actor.source_field50(),flag};
                if (retained.insert(state).second)
                    pending.emplace_back(actor,flag);
                if (!repeated && id==344) {
                    // The same id is a new B1D4 request, even from a still
                    // resident record whose earlier 258 pulse released KSC.
                    Check(actor.RequestActivity(id) && !actor.command_ready(),"same-id new wait");
                    Step(actor);
                    repeated = actor.started_activity()==id && actor.command()==id && !actor.command_ready();
                }
            }
        }
    }
    if (!(early_blocked && repeated && tv_off)) {
        throw std::runtime_error("Incomplete repeated activity results: " + std::to_string(jobs.size()) +
                                 " records, blocked " + std::to_string(early_blocked) +
                                 ", replay " + std::to_string(repeated) + ", TV-off " + std::to_string(tv_off));
    }
    std::cout << "Repeated selector: " << jobs.size() << " command records, " << retained.size()
              << " distinct (location, posture, flag) tuples\n";
    if (jobs.size()!=70) throw std::runtime_error("Repeated activity records seen " + std::to_string(jobs.size()));
}
void VerifyHallCamera(const std::filesystem::path& dir) {
    using namespace dokodemo::gameplay;
    using Point = std::array<float,2>;
    const auto sample=[](RoomCameraState& shot,float subject,bool away=false) {
        shot.Move(Point{subject,0.f},false,false,false,away);
        return shot.x;
    };
    // 82A8 compares the actor, not the eye, and the comparison is strict.
    for(const auto& [subject,expected]:std::array<Point,6>{{
            {2500.f,950.f},{2500.25f,3700.f},{3699.f,3700.f},
            {3700.f,3700.f},{4100.f,4100.f},{5100.f,4500.f}}}) {
        RoomCameraState home,away;
        home.first_sample=away.first_sample=true;
        Check(sample(home,subject)==expected,"Wrong home camera interval");
        Check(sample(away,subject,true)==2500.f,"Hall limit applied outside");
    }
    RoomCameraState held;
    held.x=3700.f;
    Check(sample(held,4200.f)==3700.f && sample(held,4500.f)==3700.f &&
          sample(held,2500.f)==3562.f && sample(held,4400.f)==3603.f,
          "Hall stop did not engage, clear and re-arm");
    held.SetFollow(true);
    Check(sample(held,4250.f)==4250.f && sample(held,4250.f)==4250.f,
          "Wide-view stop leaked into following");
    Check(sample(held,2800.f)>4177.f,"Following chose the main room for the hall");
    // On a return from a pair it is possible for the actor to have
    // crossed the doorway while the conversation camera is still behind.
    RoomCameraState pair;
    pair.mode=RoomCameraState::Mode::close;
    pair.x=2350.f;
    pair.Move(Point{2750.f,0.f},false,true,false,false);
    Check(pair.wide_target_x==3700.f,"A dialogue offset selected the wrong home interval");

    for(unsigned species=0;species<5;++species) {
        ColdRoomActor actor;
        std::string error;
        if(!actor.Load(dir,species,2,error)) throw std::runtime_error(error);
        actor.EnterWithoutInvitation();
        for(unsigned t=0;t<512 && !actor.entrance_finished();++t) Step(actor);
        Check(actor.entrance_finished(),"No entrance before the hall test");
        RoomCameraState room;
        room.Move(actor.position(),false,false,false,false);
        Check(actor.RequestRoomControl(162),"Missing long household action");
        unsigned frames=0,controls=0,invocations=0,entered=0,stopped=0,returned=0,panels=0;
        bool locked=false;
        for(;frames<3600 && !actor.command_ready();++frames) {
            Step(actor);
            invocations+=actor.started_activity()==162;
            const auto code=actor.command();
            if(code>=162 && code<=167) controls|=1u<<(code-162);
            const int panel=actor.scene_pair_requested();
            if(panel>=2 && panel<=7) panels|=1u<<panel;
            const auto point=actor.position();
            const auto prior=room.x;
            const bool hall=point[0]>2500.f;
            if(hall && !entered) entered=frames+1;
            if(hall && prior>=3700.f) locked=true;
            if(!hall && locked) {
                returned=frames+1;
                locked=false;
            }
            const auto lo=hall?3700.f:-950.f,hi=hall?4500.f:950.f;
            const auto clamped=std::min(hi,std::max(lo,point[0]));
            const float expected=locked?3700.f:std::floor(prior*.95f+clamped*.05f);
            room.Move(point,false,false,false,false);
            Check(actor.FrameCamera(room),"Cannot place the current hall pose");
            Check(room.mode==RoomCameraState::Mode::wide && room.x==expected &&
                  std::isfinite(room.ViewX()),"Bad hall tracking during the live command");
            stopped+=locked;
        }
        std::cout<<"Hall actor "<<species<<" samples "<<frames<<" commands "<<controls
                 <<" doors "<<panels<<" entry "<<entered<<" held "<<stopped
                 <<" release "<<returned<<" requests "<<invocations<<std::endl;
        Check(actor.command_ready() && invocations==1 && controls==63 && panels==204 &&
              entered && stopped && returned>entered && returned<=frames && !locked,
              "Incomplete hall round trip");
    }
}

void VerifyBlockedApproach(const std::filesystem::path& dir, bool next_activity) {
    // At midday Kaeru's 533 and 538 activities end next to a selector-2 obstacle.
    ColdRoomActor actor;
    std::string error;
    dokodemo::gameplay::RoomMesh room;
    if(!room.Load(dir/"assets/game/post-profile/destination-40.bin",error,true)) throw std::runtime_error(error);
    if(!actor.Load(dir,4,2,error)) throw std::runtime_error(error);
    actor.EnterWithoutInvitation();
    for(unsigned i=0;i<512 && !actor.entrance_finished();++i) Step(actor);
    Check(actor.entrance_finished(),"Kaeru did not enter the room");
    for(unsigned command:{533u,538u}) {
        Check(actor.RequestActivity(command),"Kaeru corner activity");
        for(unsigned i=0;i<2500 && !actor.command_ready();++i) Step(actor);
        Check(actor.command_ready() && actor.command()==command,"Corner activity never completed");
        std::cout<<"Command "<<command<<" stopped at "<<actor.position()[0]<<","<<actor.position()[1]<<std::endl;
    }
    if (next_activity) {
        Check(actor.RequestActivity(539),"Kaeru corner follow-up");
        for(unsigned i=0;i<2500 && !actor.command_ready();++i) Step(actor);
        Check(actor.command_ready() && actor.command()==539,"Missing follow-up before the approach");
        std::cout<<"Command 539 stopped at "<<actor.position()[0]<<","<<actor.position()[1]<<std::endl;
    }
    const auto origin=actor.position();
    const auto saved=room.QueryActorRegion(origin);
    std::cout<<"Requested "<<saved.target[0]<<","<<saved.target[1]<<std::endl;
    Check(!saved.inside && !room.DirectActorRoute(origin,saved.target),"Test needs an obstructed route");
    const auto path=room.ActorRoute(origin,saved.target);
    Check(origin==std::array<float,2>{2600,2300} && path.size()==2 &&
          path[0]==std::array<float,2>{1125,1384.375f} && path[1]==saved.target &&
          room.DirectActorRoute(origin,path.front()) && room.DirectActorRoute(path.front(),saved.target),
          "Unexpected selector-0 grid route in destination 3");
    // A call after 539 must stand Kaeru up before 186. Keep the region
    // selected by the real contact flow through both commands and both legs.
    dokodemo::gameplay::RoomConversationFlow flow;
    dokodemo::gameplay::RoomActorRegion selected{};
    unsigned queries=0, polls=0;
    const auto advance_contact=[&] {
        flow.Advance({actor.light_on(),actor.source_flag25a(),actor.source_field50(),actor.source_field5c(),
                      2,0,actor.started_activity(),actor.command_ready(),3},[&] {
            ++queries;
            selected=room.QueryActorRegion(actor.position());
            return selected.inside;
        },[&] { ++polls; return actor.ConversationApproachDone(); });
    };
    Check(actor.source_field50()==(next_activity?4u:1u) && flow.BeginNamedContact(4,0),
          "Unexpected corner posture or unavailable Kaeru contact");
    advance_contact();
    Check(flow.wants_attention() && queries==1,"Outside contact skipped attention");
    flow.FinishAttention(); // Isolate the message return, as in ConversationWithTelevision.
    std::vector<unsigned> requested,started;
    for(unsigned i=0;i<512 && !flow.start_approach();++i) {
        Step(actor);
        if(auto command=actor.started_activity()) started.push_back(*command);
        advance_contact();
        Check(!flow.interrupt_requested() && !flow.close_camera() && !polls && actor.position()==origin,
              "Kaeru moved or polled the route before preparation returned");
        if(auto command=flow.actor_request()) {
            requested.push_back(*command);
            Check(actor.RequestConversationControl(*command),"Corner preparation refused");
        }
    }
    const auto expected=next_activity?std::vector<unsigned>{151,186}:std::vector<unsigned>{186};
    Check(flow.start_approach() && requested==expected && started==expected && actor.command_ready() &&
          actor.source_field50()==1 && actor.source_field58()==0 && queries==2 && !selected.inside &&
          selected.target==saved.target,"Corner preparation lost the posture, receipt or saved center");
    if(!actor.BeginConversationApproach(room,selected)) throw std::runtime_error(actor.error());
    Check(!actor.ConversationApproachDone() && actor.position()==origin,"Actor skipped approach");
    unsigned steps=0;
    bool passed_corner=false;
    for(unsigned i=0;i<2500 && !actor.ConversationApproachDone();++i) {
        const auto before=actor.position();
        Step(actor);
        const auto previous_polls=polls;
        advance_contact();
        Check(polls==previous_polls+1 && queries==2 && !flow.actor_request() && !flow.start_approach() &&
              flow.close_camera()==actor.ConversationApproachDone() && !flow.wants_topic(),
              "Contact missed a GAME18 poll, changed the route or resumed early");
        if(actor.position()==path.front()) {
            Check(!actor.ConversationApproachDone(),"GAME18 released before the second leg");
            passed_corner=true;
        }
        Check(room.DirectActorRoute(before,actor.position()),"Approach crossed the blocking geometry");
        if(actor.position()!=before) ++steps;
    }
    Check(steps>1 && passed_corner && actor.ConversationApproachDone() && actor.position()==saved.target &&
          room.ContainsActor(actor.position()) && actor.source_field50()==1,"Kaeru never reached the saved center");
    for(unsigned tick=1;tick<=15;++tick) {
        Step(actor);
        advance_contact();
        Check(flow.wants_topic()==(tick==15) && actor.position()==saved.target && queries==2,
              "Kaeru contact did not reach topic selection after the arrival delay");
    }
    std::cout<<"Kaeru approach completed in "<<steps<<" moving updates\n";
}

void VerifyOutsideConversation(const std::filesystem::path &dir, ColdRoomActor actor) {
    using namespace dokodemo::gameplay;
    RoomMesh room;
    std::string error;
    Check(room.Load(dir/"assets/game/post-profile/bg_room.bin",error,true),"room geometry for GAME17");
    Check(!room.DirectActorRoute({-1800,750},{-500,750}),"source route crossed the node 62 circle");
    Check(actor.RequestActivity(444),"television activity");
    do { Step(actor); } while (!actor.command_ready());
    const auto before=actor.position();
    const auto source=room.QueryActorRegion(before);
    Check(!source.inside && before==std::array<float,2>{-1200,-100} &&
          room.ContainsActor(source.target),"outside GAME19 captured an eligible center");
    Check(actor.RequestConversationControl(186),"outside preparation command");
    do { Step(actor); } while (!actor.command_ready());
    Check(actor.source_field58()==0 && actor.position()==before,"ASC186 only clears the location");
    Check(actor.BeginConversationApproach(room,source) && actor.position()==before &&
          !actor.ConversationApproachDone(),"GAME17 begins an actual route from the current pose");
    unsigned moved=0;
    for(unsigned i=0;i<2000 && !actor.ConversationApproachDone();++i) {
        const auto previous=actor.position();
        Step(actor);
        moved += actor.position()!=previous;
    }
    Check(moved>1 && actor.ConversationApproachDone() && actor.position()==source.target &&
          room.ContainsActor(actor.position()) && actor.source_field50()==1,
          "GAME18 returns true at the end of the source-selected route");
    std::cout<<"GAME17 ("<<before[0]<<","<<before[1]<<") -> nearest center ("
             <<source.target[0]<<","<<source.target[1]<<"), "<<moved<<" moving updates\n";
}
#include "room_departure_test.inc"

void Verify(const std::filesystem::path &dir, unsigned species, int period) {
    ColdRoomActor actor;
    std::string error;
    if (!actor.Load(dir, species, period, error)) throw std::runtime_error(error);
    unsigned doors = 0, zooms = 0;
    for (unsigned tick = 0; tick < 1600 && !actor.talk_ready(); ++tick) {
        Check(actor.Advance(100), "entrance update failed");
        doors += actor.door_close_requested();
        zooms += actor.zoom_requested();
    }
    Check(doors == 1 && zooms == 1 && actor.talk_ready(), "entrance, camera or greeting order");
    Check(actor.command() == (species ? 85u : 60u) && !actor.command_ready(), "first invitation row");
    const auto pos = actor.position();
    Check(pos[0] == 600 && pos[1] == -300 && actor.light_on() == (period == 0), "cold room endpoint");
    std::array<float,3> anchor;
    Check(actor.SpeechAnchor(anchor) && std::isfinite(anchor[2]), "character joint");
    if (species == 0)
        Check(std::abs(anchor[0]-600)<0.5 && std::abs(anchor[1]+300)<0.5 && std::abs(anchor[2]-400)<0.5,
              "Toro dialogue attachment");
    std::vector<unsigned> voice;
    for (unsigned tick = 0; tick < 1500 && !actor.command_ready(); ++tick) {
        Step(actor);
        if (!species)
            for (const auto &sound : actor.sounds()) {
                Check(sound.bank == 0 && sound.group == 3 && sound.sequence == 7 && sound.scaled,
                      "invitation DAK type-6 routing");
                voice.push_back(sound.volume);
            }
    }
    Check(actor.command_ready() && actor.talk_ready(), "builtin 23 must release on the appropriate ASC repeat");
    if (species) return;
    if (period == 0) {
        for (unsigned ticks = 0; ticks < 160 && actor.talk_ready(); ++ticks) {
            Check(actor.Advance(105), "invitation deadline update failed");
            if (actor.invitation_expired()) break;
        }
        Check(actor.invitation_expired() && !actor.talk_ready(), "1A56 calendar expiration");
        Step(actor);
        Check(!actor.invitation_expired(), "expired pulse must be consumed");
    }
    Check(voice == std::vector<unsigned>({50,30}), "natural Toro invitation keys");
    for (unsigned cmd : {42u,60u,39u,38u,43u,35u,74u,20u,48u,29u,36u,87u}) {
        Check(actor.Request(cmd) && !actor.talk_ready() && !actor.command_ready(), "new ASC owns readiness");
        for (unsigned tick = 0; tick < 2000 && !actor.command_ready(); ++tick) {
            Step(actor);
            Check(!actor.door_close_requested(), "unexpected conversation door operation");
        }
        Check(actor.command_ready(), "dialogue motion never released");
    }
    if (period == 2) {
        // The second line of 2E36E requests ASC 46. DAK 73 contains
        // the type-6 key 06046402 at source time 1600 of 1920.
        ColdRoomActor phone = actor;
        Check(phone.Request(46), "Missing nuisance-call animation");
        unsigned keys = 0;
        uint64_t first_pose = 0;
        bool pose_changed = false;
        for (unsigned tick=0; tick<160 && !phone.command_ready(); ++tick) {
            Step(phone);
            if (tick==2) first_pose=PosePixels(phone);
            for (const auto& sound : phone.sounds()) {
                Check(sound.bank==0 && sound.group==4 && sound.sequence==2 &&
                      sound.volume==100 && sound.scaled, "Wrong nuisance-call motion sound");
                ++keys;
                pose_changed = first_pose && first_pose!=PosePixels(phone);
            }
        }
        Check(phone.command_ready() && keys==1 && pose_changed, "Nuisance-call pose, sound or first ASC repeat missing");
        VerifyActivities(dir,actor); VerifyWait23(actor); VerifyRepeated(dir,actor);
        VerifyOutsideConversation(dir,actor); VerifyInterrupt(actor);
        VerifyDepartureActor(actor);
    }
    // Ordinary cold topics include the two answers to 8528B,
    // the 94D1 wait and the refusal/repeat teaching reactions.
    for (const unsigned id : {60u,42u,66u,43u,41u,26u,54u,49u,48u,31u,
                              51u,24u,38u,61u,52u,44u,40u,45u,30u,37u,50u,53u,
                              58u,63u,67u,69u,70u,79u,82u,89u,90u,99u}) {
        Check(actor.Request(id) && !actor.command_ready(), "conversation ASC replacement");
        for (unsigned tick=0; tick<1600 && !actor.command_ready(); ++tick) Step(actor);
        Check(actor.command_ready(), "conversation motion never allowed KSC to continue");
    }
    Check(!actor.Request(0xffff), "unknown ASC request");
}
}
#include "room_scene_jobs_test.inc"

int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[2])=="--scene-jobs") {
        scene_jobs::Verify(argv[1],std::stoul(argv[3]));
        return 0;
    }
    if (argc==3 && std::string_view(argv[2])=="--commands") {
        dokodemo::gameplay::actor_test::VerifyAllCommands(argv[1]);
        return 0;
    }
    if (argc==4 && std::string_view(argv[2])=="--motion-effects") {
        VerifyMotionEffects(argv[1],argv[3]);
        return 0;
    }
    if (argc != 2) return 2;
    dokodemo::gameplay::RoomMesh room;
    std::string error;
    const auto path = std::filesystem::path(argv[1]) / "assets/game/post-profile/bg_room.bin";
    if (!room.Load(path,error,true)) throw std::runtime_error(error);
    Check(room.ContainsActor({600,-300}) && !room.ContainsActor({9000,9000}),"GAME19 DVS region query");
    dokodemo::gameplay::ActorCueTest::CheckSeats(argv[1]);
    dokodemo::gameplay::ActorCueTest::CheckWeightedSound(argv[1]);
    dokodemo::gameplay::ActorCueTest::CheckTurns(argv[1]);
    VerifyFirstPassSounds(argv[1]);
    VerifyHallCamera(argv[1]);
    VerifyBlockedApproach(argv[1],false);
    VerifyBlockedApproach(argv[1],true);
    for (unsigned species = 0; species < 5; ++species)
        for (int period : {0,2}) Verify(argv[1], species, period);
    std::cout << "Cold-room entrance, invitation and Toro conversation motions verified\n";
    return 0;
} catch(const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
