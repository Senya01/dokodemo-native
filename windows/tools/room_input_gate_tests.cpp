#include "gameplay/room_input_gate.h"
#include "gameplay/room_activity_phase.h"
#include "recovered/rng_native.h"
#include "gameplay/room_options.h"
#include "gameplay/room_menu.h"
#include <optional>
#include <iostream>
#include <stdexcept>

using namespace dokodemo::gameplay;
namespace {
constexpr unsigned circle=0x2000, right=0x20;
constexpr RoomInputFrame open{true,true,false};
using E=RoomInputEvent;

void Check(RoomInputGate& gate,unsigned buttons,const RoomInputFrame& frame,E event) {
    if (gate.Step(buttons,frame)!=event) throw std::runtime_error("Unexpected main-flow event");
}

void ColdRoute() {
    RoomInputGate gate;
    gate.SetMenuEnabled(true);
    gate.RequestAction(); // 8DDA3 enters scripted action 6; no player key
    Check(gate,0,open,E::none); // room -> await
    Check(gate,0,open,E::none); // await -> 5/0
    Check(gate,0,open,E::none); // 5/0 -> 5/4
    Check(gate,circle,open,E::during_action);
    Check(gate,circle,open,E::none); // held through the invitation
    constexpr RoomInputFrame prompt_busy{false,false,true,false};
    Check(gate,0,prompt_busy,E::none);
    Check(gate,circle,prompt_busy,E::none); // nested GUI owns the press
    Check(gate,circle,open,E::none); // no re-edge on room return
    gate.FinishAction(); // 8D9B5 follows the returned KSC greeting
    Check(gate,0,open,E::none); // consume 9 -> 5/11
    Check(gate,circle,open,E::none); // latch return phase, no dispatch
    Check(gate,circle,open,E::none);
    Check(gate,0,open,E::none);
    Check(gate,circle,open,E::ordinary);
    gate.RequestAction(); // ordinary room callback accepts: 8DA44 -> GAME0
    Check(gate,circle,open,E::none); // 23CB8 clears both flags -> 5/0
    gate.FinishAction(); // early/stale 9 before the substate 0 clear
    Check(gate,0,open,E::none);
    Check(gate,circle,open,E::during_action);
    Check(gate,0,open,E::none);
    gate.FinishAction();
    Check(gate,circle,open,E::during_action); // edge wins before late 9
    Check(gate,circle,open,E::none); // following held poll consumes 9
    Check(gate,0,open,E::none);
    Check(gate,circle,open,E::ordinary);
}

// An ordinary conversation can finish on the same update as a scheduled scene.
// RequestScheduledAction consumes the earlier finish notification without
// letting it end the incoming scene or post a second action behind it.
void AdjacentActions() {
    unsigned transitions=0, busy_polls=0;
    for(const unsigned delay : {0u,1u,7u,60u}) {
        RoomInputGate gate;
        gate.FinishAction(); // Completed notification predates the new player command.
        Check(gate,circle,open,E::ordinary);
        gate.RequestAction();
        Check(gate,0,open,E::none);
        Check(gate,0,open,E::none);
        Check(gate,circle,open,E::during_action);
        gate.FinishAction();
        for(unsigned i=0;i<delay;++i) {
            Check(gate,0,{true,true,true},E::none);
            ++busy_polls;
        }
        gate.RequestScheduledAction();
        Check(gate,0,open,E::none);
        Check(gate,0,open,E::none);
        Check(gate,circle,open,E::during_action);
        gate.FinishAction();
        Check(gate,0,open,E::none);
        if(gate.room_controls_ready()) throw std::runtime_error("Released before the return phase");
        Check(gate,0,open,E::none);
        if(!gate.room_controls_ready()) throw std::runtime_error("Room did not regain control");
        Check(gate,0,open,E::none);
        Check(gate,circle,open,E::ordinary);
        ++transitions;
    }
    std::cout<<"GAME0/3 scheduled handoffs "<<transitions<<" busy polls "<<busy_polls<<'\n';
}

void ScheduledStart() {
    for (const auto edge : {circle, right, right | circle}) {
        RoomInputGate gate;
        gate.SetMenuEnabled(true);
        gate.RequestScheduledAction();
        Check(gate,edge,open,E::none); // scheduled scene starts before this poll
        Check(gate,edge,open,E::none);
        Check(gate,0,open,E::none);
        Check(gate,circle,open,E::during_action);
        gate.FinishAction();
        Check(gate,0,open,E::none);
        Check(gate,0,open,E::none);
        Check(gate,right,open,E::menu);
    }
}

void Eligibility() {
    RoomInputGate gate;
    gate.SetMenuEnabled(true);
    for (RoomInputFrame blocked: {RoomInputFrame{false,true,false,true},
                                  RoomInputFrame{true,false,false,true},
                                  RoomInputFrame{true,true,true,true}}) {
        Check(gate,0,blocked,E::none);
        Check(gate,circle,blocked,E::none);
        Check(gate,circle,open,E::none);
    }
    Check(gate,0,open,E::none);
    gate.SetMenuEnabled(false);
    Check(gate,right|circle,open,E::ordinary);
    gate.SetMenuEnabled(true);
    gate.FinishAction(); // early event rejects ordinary callback -> GAME3 only
    Check(gate,0,open,E::none);
    Check(gate,right|circle,open,E::menu); // source Right preempts Circle
}

void MenuReturn(int result, E event) {
    RoomInputGate gate;
    gate.SetMenuEnabled(true);
    Check(gate, right | circle, open, E::menu);
    Check(gate, 0, open, E::none);
    Check(gate, circle, open, E::none);
    if (gate.Step(circle, open, result) != E::none) throw std::runtime_error("Menu selected before animation return");
    Check(gate, circle, open, event);
    gate.RequestAction();
    for (unsigned i = 0; i < 5; ++i) Check(gate, circle, open, E::none);
    gate.FinishAction();
    Check(gate, circle, open, E::none);
    Check(gate, circle, open, E::none);
    Check(gate, circle, open, E::none);
    Check(gate, 0, open, E::none);
    Check(gate, right, open, E::menu);
    if (gate.Step(0, open, -1) != E::none) throw std::runtime_error("Menu cancel posted teaching");
    Check(gate, circle, open, E::none);
    Check(gate, circle, open, E::none);
    Check(gate, 0, open, E::none);
    Check(gate, circle, open, E::ordinary);
}

void MenuPermission() {
    RoomInputGate gate, other;
    Check(gate,right,open,E::none);
    gate.SetMenuEnabled(0x80000000u);
    Check(gate,right,open,E::none); // Enabling while held is not a new edge.
    Check(other,right,open,E::none);
    Check(gate,0,open,E::none);
    Check(gate,right|circle,open,E::menu);
    gate.SetMenuEnabled(0);
    if (gate.Step(0,open,3)!=E::notebook)
        throw std::runtime_error("GAME78 revoked a menu already in progress");
    gate.FinishNotebook();
    Check(gate,right,open,E::none);
    Check(gate,0,open,E::none);
    Check(gate,right|circle,open,E::ordinary);
    gate.FinishAction();
    Check(gate,0,open,E::none);
    constexpr RoomInputFrame empty{true,true,false,false};
    Check(gate,right|circle,empty,E::none);
    gate.SetMenuEnabled(1);
    Check(gate,right,empty,E::none);
    Check(gate,0,empty,E::none);
    Check(gate,right|circle,empty,E::menu);
    std::cout << "GAME78 default 0 enabled 1 held 0 independent 1 retained 1 fallthrough 1 empty 1\n";
}

void PendingOrder() {
    RoomInputGate gate;
    gate.SetMenuEnabled(true);
    constexpr RoomInputFrame busy{true,true,true,false};
    gate.RequestAction(); gate.FinishAction();
    Check(gate,circle,busy,E::none); // no input, 23C30 still takes 8
    Check(gate,0,busy,E::none); // 8 first in phase1, both flags cleared
    Check(gate,circle,busy,E::none); // enter substate4
    Check(gate,0,open,E::none);
    Check(gate,circle,open,E::during_action);
    gate.FinishAction();
    Check(gate,0,busy,E::none); // don't consume 9 while extension busy
    Check(gate,circle,open,E::during_action);
    Check(gate,0,open,E::none);
    Check(gate,0,open,E::none);
    Check(gate,circle,open,E::ordinary);
}

// The last MMENU update and 8DE7C can land on the same display. DrawScene
// starts day 13's event before the next manager poll can dispatch travel.
void PenultimateTravelMenu() {
    constexpr unsigned midnight=13u*1440;
    for (const int result : {1,2,-1}) {
        const bool away=result!=2;
        const unsigned close=result<0 ? 0x4000u : circle;
        RoomInputGate gate;
        RoomMenu menu;
        RoomActivityPhase activity;
        dokodemo::recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(168,1,"Day 13 travel menu");
        for (unsigned day=1;day<=12;++day) activity.RegisterDay(day*1440);
        activity.Enter(midnight-1,rng);
        activity.ReturnToRoom(midnight-1,0,rng);
        activity.SetAmbientDeadline(midnight);
        RoomActivityFrame actor{4,true,0,0,1,0,false,{},true};
        if (away) { actor.scene=12; actor.outing_deadline=midnight-1; }
        gate.SetMenuEnabled(true);
        for (unsigned tick=1;tick<=60;++tick) {
            if (tick==60) actor.period=5;
            activity.Advance(tick==60 ? midnight : midnight-1,actor,rng);
            const unsigned keys=tick==20 ? right : tick==40 ? 0x40u : tick>=50 ? close : 0u;
            const auto closed=menu.active() ? menu.Step(keys) : std::optional<int>{};
            const auto event=gate.Step(keys,open,closed);
            if (event!=(tick==20 ? E::menu : E::none) || (tick==60 && closed!=result))
                throw std::runtime_error("Travel menu missed the calendar update");
            if (event==E::menu) menu.Open(keys,away);
        }
        if (menu.active() || activity.state()!=RoomActivityPhase::State::calendar ||
            !activity.RegisterDay(midnight) || activity.day_number()!=13 || activity.ScheduledEvent(1)!=2)
            throw std::runtime_error("Day 13 visit lost priority to the ambient timer or trip");
        activity.FinishDayRegistration(true);
        gate.RequestScheduledAction();
        if (gate.Step(close,open)!=E::none || gate.room_controls_ready())
            throw std::runtime_error("Closed menu displaced the day 13 visit");
        Check(gate,right,open,E::none);
        Check(gate,0,open,E::none);
        Check(gate,circle,open,E::during_action); // The visit's invitation accepts (12,5).
        Check(gate,circle,open,E::none);
        gate.FinishAction();
        Check(gate,0,open,E::none);
        Check(gate,0,open,E::none);
        Check(gate,right,open,E::menu);
    }
}

void ReturnWaitsForScript() {
    RoomInputGate gate;
    gate.SetMenuEnabled(true);
    Check(gate,right,open,E::menu);
    if (gate.Step(circle,open,1)!=E::none) throw std::runtime_error("Return fired at result poll");
    gate.RequestAction();
    gate.FinishAction();
    Check(gate,circle,open,E::return_home); // clears both earlier requests, posts exactly once
    for (unsigned i=0; i<4; ++i) Check(gate,0,open,E::none);
    Check(gate,right,open,E::none);
    Check(gate,0,open,E::none);
    Check(gate,circle,open,E::none);
    gate.FinishAction();
    Check(gate,0,open,E::none);
    Check(gate,right,open,E::menu);
}

void InventoryMenuReturn() {
    RoomInputGate gate;
    gate.SetMenuEnabled(true);
    Check(gate, right, open, E::menu);
    if (gate.Step(circle, open, 5) != E::inventory || !gate.owns_inventory())
        throw std::runtime_error("Inventory result lost its menu owner");
    Check(gate, 0, open, E::none);
    Check(gate, right, open, E::none);
    Check(gate, circle, open, E::none);
    gate.FinishInventory();
    if (gate.owns_inventory()) throw std::runtime_error("Menu retained a closed inventory");
    Check(gate, circle, open, E::none);
    Check(gate, 0, open, E::none);
    Check(gate, right, open, E::menu);
    if (gate.Step(circle, open, 5) != E::inventory)
        throw std::runtime_error("Second inventory request lost");
    gate.FinishInventory();
    Check(gate, 0, open, E::none);
    Check(gate, circle, open, E::ordinary);
}

void OptionsButtonHandoff() {
    constexpr unsigned up=0x10, down=0x40, left=0x80, cross=0x4000;
    constexpr unsigned leftShoulder=0x100, rightShoulder=0x200;
    constexpr unsigned chord=rightShoulder|circle|cross, arrows=up|down;
    constexpr RoomInputFrame covered{false,false,true};
    RoomInputGate gate;
    RoomMenu menu;
    RoomOptions options;
    DirectionRepeats room;
    gate.SetMenuEnabled(true);
    const auto poll=[&](unsigned keys,RoomInputFrame frame=open,E expected=E::none) {
        room.Tick(keys);
        std::optional<int> result;
        if (menu.active()) result=menu.Step(keys);
        if (gate.Step(keys,frame,result)!=expected || gate.camera_requested())
            throw std::runtime_error("A modal button leaked into a room action");
        if (expected==E::menu) menu.Open(keys,false,false,true,false,room.samples());
    };
    poll(right,open,E::menu);
    for (unsigned i=0;i<10;++i) poll(rightShoulder);
    poll(rightShoulder|up); // Wrap to System.
    poll(rightShoulder|circle);
    for (unsigned i=0;i<21;++i) poll(rightShoulder);
    poll(chord); // Circle precedes Cross on the Options row.
    for (unsigned i=0;i<9;++i) poll(chord);
    poll(chord,open,E::options);

    // AdvanceCover starts on the dispatch poll. Hold both arrows for the
    // last four samples before the editor receives the room counters.
    for (unsigned i=0;i<35;++i) poll(i<31 ? chord : chord|arrows,covered);
    options.Open(chord|arrows,room.samples());
    const auto step=[&](unsigned keys,bool ready=true) {
        options.Step(keys,ready);
        poll(keys,covered);
    };
    for (unsigned i=0;i<37;++i) step(chord|arrows,i==36);
    step(chord|arrows); // Age 41. No new face edge or direction due.
    if (!options.interactive() || options.cursor()!=0)
        throw std::runtime_error("Options replayed an opening button");
    step(chord|arrows); // Age 42. Down wins the tie.
    if (options.cursor()!=1) throw std::runtime_error("Opposite arrow priority changed");
    step(chord|up);
    if (options.cursor()!=1) throw std::runtime_error("Releasing Down synthesized an Up edge");
    step(chord|up); // Age 44. Up kept counting while Down had priority.
    if (options.cursor()!=0) throw std::runtime_error("Options discarded the held Up repeat");

    step(rightShoulder);
    step(chord);
    for (unsigned i=0;i<12;++i) step(chord);
    if (!options.prompt().active() || options.prompt().cursor()!=0)
        throw std::runtime_error("Apply dismissed itself with the opening face buttons");
    step(rightShoulder);
    step(chord|left|right); // Horizontal input consumes this confirmation edge.
    step(chord);
    if (!options.prompt().active() || options.prompt().cursor()!=1)
        throw std::runtime_error("Apply accepted a pending press while moving to No");
    step(rightShoulder);
    step(chord);
    for (unsigned i=0;i<12;++i) step(chord);
    step(rightShoulder|cross);
    if (!options.interactive() || options.prompt().result()!=2)
        throw std::runtime_error("Held Cancel escaped from No into the editor");
    step(rightShoulder);
    step(rightShoulder|cross);
    if (!options.closing()) throw std::runtime_error("Fresh Cancel did not close Options");

    // Press Circle and Right under cover and keep R down across the return.
    for (unsigned i=0;i<35;++i) step(chord|right,false);
    gate.FinishOptions();
    for (unsigned i=0;i<36;++i) poll(chord|right,{true,false,false});
    poll(chord|right);
    if (!gate.room_controls_ready()) throw std::runtime_error("Room did not regain control");
    poll(0);
    poll(leftShoulder|rightShoulder); // Simultaneous L masks R. An already held L does not.
    poll(leftShoulder);
    Check(gate,leftShoulder|rightShoulder,open,E::none);
    if (!gate.camera_requested()) throw std::runtime_error("R did not rearm on room return");
    poll(leftShoulder|rightShoulder); // One request per press.
}

void OptionsApplyRepeat() {
    // Right was held for two or three samples before Circle. Include the
    // opening press itself, one prepare tick and ten opening ticks.
    for (unsigned prior : {2u,3u}) {
        RoomOptions options;
        const auto initial=options.values();
        options.Open(0);
        options.Step(0,true);
        options.Step(0x40,true); // Effects volume
        for (unsigned i=0;i<prior;++i) options.Step(right,true);
        options.Step(right|circle,true);
        for (unsigned i=0;i<11;++i) options.Step(right,true);
        if (!options.prompt().active() || options.prompt().cursor()!=0)
            throw std::runtime_error("Options moved before the prompt was ready");

        // Ages 14 and 15 put the first Right repeat on different updates.
        options.Step(right,true);
        if (options.prompt().cursor()!=(prior==2 ? 1u : 0u))
            throw std::runtime_error("Options lost the repeat phase entering Apply");
        if (prior==3) options.Step(right,true);
        if (options.prompt().cursor()!=1)
            throw std::runtime_error("Held Right failed to select No");

        options.Step(circle,true); // Release Right and accept No.
        for (unsigned i=0;i<11;++i) options.Step(circle,true);
        if (!options.interactive() || options.cursor()!=1 ||
            options.values()!=std::array<int,3>{2,4,3})
            throw std::runtime_error("No did not retain the Options preview and focus");
        options.Step(0x4000,true);
        if (!options.closing() || options.values()!=initial)
            throw std::runtime_error("Cross after No failed to restore the entry values");
        std::cout<<"Visible focus options held "<<prior<<" restored "<<options.closing()<<std::endl;
    }
}

void NotebookMenuReturn(int result) {
    RoomInputGate gate;
    gate.SetMenuEnabled(true);
    Check(gate,right,open,E::menu);
    if (gate.Step(circle,open,result)!=E::notebook)
        throw std::runtime_error("Selected notebook resource did not open");
    Check(gate,0,open,E::none);
    Check(gate,circle,open,E::none);
    gate.FinishNotebook();
    Check(gate,circle,open,E::none);
    Check(gate,0,open,E::none);
    Check(gate,right,open,E::menu);
}
}

int main() try {
    MenuReturn(0, E::teaching);
    MenuReturn(1, E::return_home);
    MenuReturn(2, E::outing);
    for (int result = 8; result <= 11; ++result) MenuReturn(result, E::friends_action);
    ReturnWaitsForScript();
    PenultimateTravelMenu();
    InventoryMenuReturn();
    OptionsApplyRepeat();
    OptionsButtonHandoff();
    RoomInputGate options;
    options.SetMenuEnabled(true);
    Check(options,right,open,E::menu);
    if (options.Step(circle,open,13)!=E::options) throw std::runtime_error("Missing system Options route");
    Check(options,0,open,E::none);
    Check(options,circle,open,E::none);
    options.FinishOptions();
    Check(options,circle,open,E::none);
    Check(options,0,open,E::none);
    Check(options,right,open,E::menu);
    for (const int result : {14,15}) {
        const auto dismiss = result == 14 ? circle : 0x4000u;
        RoomInputGate save;
        save.SetMenuEnabled(true);
        Check(save,right,open,E::menu);
        if (save.Step(circle,open,result)!=E::save_request || !save.shows_save_notice())
            throw std::runtime_error("Missing System save route");
        Check(save,circle,open,E::none);
        Check(save,right,open,E::none);
        Check(save,0,open,E::none);
        Check(save,dismiss,open,E::dismiss_save_notice);
        if (!save.room_controls_ready() || save.shows_save_notice())
            throw std::runtime_error("Missing return from save notice");
        Check(save,dismiss,open,E::none);
        Check(save,0,open,E::none);
        Check(save,right,open,E::menu);
    }
    NotebookMenuReturn(3);
    NotebookMenuReturn(4);
    NotebookMenuReturn(6);
    ColdRoute();
    Eligibility();
    PendingOrder();
    AdjacentActions();
    ScheduledStart();
    MenuPermission();
    std::cout<<"Room event (0,0), (12,5), GAME0/3 ordering, modal edges and Right priority passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
