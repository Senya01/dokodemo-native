// Include after room_shiritori_cues_test.inc in post_profile_tests.cpp.
namespace shiritori_board_checks {
using namespace shiritori_cue_checks;
using Pixels=std::vector<std::uint8_t>;

Pixels Box(const Pixels& image,std::size_t offset,unsigned x,unsigned y,unsigned w,unsigned h) {
    Pixels rgb;
    rgb.reserve(w*h*3);
    for (unsigned j=y;j<y+h;++j) for (unsigned i=x;i<x+w;++i) {
        const auto p=image.data()+offset+4*(512*j+i);
        rgb.insert(rgb.end(),p,p+3);
    }
    return rgb;
}

Pixels Box(const ResumeDayRoom& run,unsigned x,unsigned y,unsigned w,unsigned h) {
    return Box(run.frame,((run.frames-1)%2)*surface,x,y,w,h);
}

// Independently sample the source clips at known seats, with no board
// controller and no network events in the reference image.
struct Reference {
    Cb2aScene scene;
    Pixels base=Pixels(surface);
    std::array<std::uint8_t,8> inks{};
    explicit Reference(const std::filesystem::path& directory) {
        const Cb2aMedia asset{
            "SHIRITORI.CB2A",15831,"347914b6773d4697aa7bc4d47d5ebc153e429e094b2948d5f03cef0aaf458c76",
            "shiritori-textures.bin",147584,"14850f5c945ca16a8deae9419ded3223442a5a42013968ff227f099477427afb"};
        std::string error;
        if (!scene.Load(directory,asset,error)) throw std::runtime_error(error);
        std::ifstream seats(directory/"shiritori-seats.bin",std::ios::binary);
        Require(bool(seats.seekg(10).read(reinterpret_cast<char*>(inks.data()),8)),"Missing participant ink");
        Require(scene.Draw(10,{{10,1}},base,0) && scene.Draw(0,{{0,1}},base,0),"Missing Shiritori backdrop");
    }
    bool Visible(const ResumeDayRoom& run) const {
        return Box(run,359,9,108,32)==Box(base,0,359,9,108,32);
    }
    void Roster(const ResumeDayRoom& run,unsigned local,unsigned selected,unsigned tick,bool out) const {
        auto reference=base;
        const float dx=std::sin(float((tick-1)%30)*3.14159265f/30.f)*6.f-3.f;
        Require(scene.Draw(4,{{4,1}},reference,0) && scene.Draw(5,{{5,int(local+1)}},reference,0) &&
                scene.Draw(6,{{6,int(selected+1)}},reference,0,{dx,0}) &&
                (!out || scene.Draw(8,{{8,1}},reference,0)),"Missing Shiritori seat controls");
        // Includes the unused rows. A third filled row, a moving local
        // marker, a stale turn arrow or a wrong cross all change this box.
        Require(Box(run,149,80,40,181)==Box(reference,0,149,80,40,181),"Wrong Shiritori roster");
    }
    void Panel(const ResumeDayRoom& run,unsigned seat,float y,const MeetingPlayer& player) const {
        auto reference=base;
        constexpr std::array<int,5> seals{5,4,1,2,3}; // BOOT 1466C
        Require(scene.Draw(2,{{2,int(seat+1)},{1,seals.at(player.actor)},{7,int(seat+1)},{9,2}},
                           reference,0,{0,y}),"Missing participant controls");
        // Check the actor seal separately from either string.
        const auto top=unsigned(y)+17;
        Require(Box(run,2,top,40,35)==Box(reference,0,2,top,40,35),"Wrong Shiritori panel or scroll");
        // Check the two name anchors independently of the scene callbacks.
        const auto label=[&](std::string_view text,int line) {
            const auto* rgb=inks.data()+4*seat;
            const float width=MeasureUiText(text,run.font);
            const float scale=width>86 ? 86.f/width : 1.f;
            const int x=90-int(MeasureUiText(text,run.font,scale)*.5f);
            DrawUiText(text,x,int(y)+line,run.font,reference,0,
                       {rgb[0]*255u/128,rgb[1]*255u/128,rgb[2]*255u/128},scale);
        };
        label(player.player,9);
        label(player.nickname,32);
        const auto line=unsigned(y)+9;
        Require(Box(run,47,line,86,39)==Box(reference,0,47,line,86,39),
                "Shiritori swapped the player and Pokepi names or exposed a fictitious identity");
    }
};

void Completion(const std::filesystem::path& install,const std::vector<RoomSound>& sounds,
                unsigned actor,bool expected) {
    std::vector<RoomSound> finish;
    for (const auto& cue:sounds)
        if (cue.group==4 && cue.sequence==5 && !cue.scaled) finish.push_back(cue);
    Require(finish.size()==unsigned(expected),"Missing, early or repeated one-seat sound");
    if (expected) RoomAudioFrameTests::Shiritori(install/"assets/audio",finish,actor);
}

void CheckPhases(const std::filesystem::path& install,AcceptedProfile profile) {
    // Isolate both seat orders and every actor bank. The peer pass is
    // accepted once. Only the display remains after the immediate win.
    const RoomVocabulary empty;
    for (unsigned actor=0;actor<5;++actor) {
        profile.actor=actor;
        Session session(empty,false,actor);
        session.link.incoming=Packet{2};
        session.Tick({1,eliminate,eliminate},State::won);
        const MeetingPlayer own{actor,std::string(profile.player.text()),std::string(profile.nickname.text())};
        ShiritoriBoard board(install/"assets/game/room-talk",session.match.local_seat(),own,{1,"Yuki","Robin"});
        board.Observe(session.match);
        Require(board.eliminated()==0 && board.local()==1 && board.selected()==0 &&
                board.smoke_frame()==1 && board.remaining()==2 && !board.count(),"Wrong first elimination frame");
        for (unsigned tick=1;tick<=90;++tick) {
            std::vector<RoomSound> sounds;
            board.Advance(sounds);
            Completion(install,sounds,actor,tick==55);
            Require(sounds.size()==unsigned(tick==55) && board.smoke_frame()==std::min(tick+1,15u) &&
                    board.remaining()==(tick<55 ? 2u : 1u) && board.selected()==unsigned(tick>=55) &&
                    board.eliminated()==0 && board.local()==1,"Wrong survivor, smoke or sound lifetime");
            if (tick<=15) Require(!board.collapse(),"Moved a seat during smoke");
            if (tick==16) Require(board.collapse()==11.25f,"Wrong first collapse increment");
            if (tick==53) Require(board.collapse()<90,"Early collapse completion");
            if (tick==54) Require(board.collapse()==90,"Collapse failed to snap before the count");
        }
        Require(session.link.attempts==std::vector<Packet>{{3}} && session.link.polls==1,
                "Display animation re-entered the completed meeting");
    }
}

void Connect(ResumeDayRoom& run,Link& link,unsigned& opens,int day,const Reference& reference) {
    link.connection=MeetingConnection::looking;
    EnterVenue(run,link,opens,day);
    for (unsigned i=0;i<1800 && !opens;++i) {
        const bool select=run.room.conversation_snapshot().option_count==5 && i%12==0;
        run.Step(select ? 0x2000 : 0);
    }
    Require(opens==1 && link.polls==1 && !reference.Visible(run) && link.sent.empty(),
            "Shiritori exposed a fictitious partner while waiting");
    link.connection=MeetingConnection::connected;
}

#include "room_shiritori_identity_test.inc"

enum class ExitAction { disconnect, cancel, cancel_on_drain };

void CheckExit(const std::filesystem::path& install,const RetailUtilityContents& saved,int day,
               const Reference& reference,ExitAction action) {
    const bool cancel=action!=ExitAction::disconnect;
    Link link;
    link.first=false;
    unsigned opens=0;
    ResumeDayRoom run(install,saved,saved.profile.SavedAt());
    Connect(run,link,opens,day,reference);
    const MeetingPlayer guest{1,"Yuki","Robin"};
    link.incoming=Greeting(0);
    run.Step();
    Require(!reference.Visible(run),"A version check exposed an empty name plate");
    link.incoming=Identity(guest);
    run.Step();
    run.Step();
    reference.Panel(run,0,90,guest);
    reference.Panel(run,1,0,SavedPlayer(saved));
    link.incoming=Packet{2};
    link.pending=true;
    run.Step();
    Require(reference.Visible(run),"Missing board during an outstanding acknowledgement");
    const std::vector<Packet> sent{Greeting(1),Identity(SavedPlayer(saved)),Packet{3}};
    if (action==ExitAction::cancel_on_drain) {
        const auto polls=link.polls;
        link.pending=false;
        run.Step(0x4000);
        unsigned won=0;
        for (const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            Require(name!="meeting-closed","Cross overtook a delivered acknowledgement");
            if (name=="meeting-shiritori-finished")
                Require(++won==1 && event.values.at(0).second==1 && event.values.at(1).second==0,
                        "Wrong result on acknowledgement delivery");
        }
        Require(won==1 && !run.saves && reference.Visible(run) && link.polls==polls+1 &&
                link.attempts==sent && link.sent==sent,"Missing win or repeated acknowledgement");
        return;
    }
    if (!cancel) link.connection=MeetingConnection::disconnected;
    unsigned closed=0;
    for (unsigned i=0;i<65;++i) {
        run.Step(!i && cancel ? 0x4000 : 0);
        for (const auto& event:run.room.departure_events()) {
            if (std::string_view(event.name)=="meeting-closed")
                Require(!i && ++closed==1 && event.values.at(0).second==int(cancel),"Wrong board close");
        }
        Require(!reference.Visible(run),"Abandoned board persisted");
        Completion(install,run.room.requested_effects(),0,false);
    }
    Require(closed==1 && !run.saves && link.attempts==sent && link.sent==sent,"Exit replayed the pass");
}

// Keep the room alive through a withdrawal, a repeated word and an
// early exit. Only the in-memory channel and guest change on each visit.
void CheckBoardReentry(const std::filesystem::path& install,const RetailUtilityContents& saved,
                       int day,const Reference& reference) {
    std::array<Link,3> links;
    std::array<unsigned,3> opens{};
    ResumeDayRoom run(install,saved,saved.profile.SavedAt());
    const auto own=SavedPlayer(saved);
    const auto center=[&]{ return Box(run,210,119,212,16); };
    const auto rally=[&]{ return Box(run,409,233,51,17); };
    const auto slots=[&]{ return std::array<Pixels,2>{Box(run,10,59,109,16),Box(run,10,149,109,16)}; };
    Pixels blank,zero,opening;
    std::array<Pixels,2> empty_slots;
    for(unsigned round=0;round<3;++round) {
        auto& link=links[round];
        Connect(run,link,opens[round],day,reference);
        const auto activity=run.room.activity_snapshot().serial;
        const MeetingPlayer guest{round+1,"Guest"+std::to_string(round),"Robin"+std::to_string(round)};
        link.incoming=Greeting(1);
        run.Step();
        Require(!reference.Visible(run),"Old board appeared before the new introduction");
        link.incoming=Identity(guest);
        run.Step();
        run.Step(); // first board frame
        Require(reference.Visible(run),"Missing board after the new introduction");
        reference.Roster(run,0,0,1,false);
        reference.Panel(run,0,90,own);
        reference.Panel(run,1,0,guest);
        if(!round) { blank=center(); zero=rally(); empty_slots=slots(); }
        else Require(center()==blank && rally()==zero && slots()==empty_slots,
                     "Reopened board retained a word or count");

        std::vector<Packet> sent{Greeting(0),Identity(own)};
        const auto advance=[&](unsigned input,unsigned turn=0,int closure=-1) {
            run.Step(input);
            unsigned words=0,closed=0;
            for(const auto& event:run.room.departure_events()) {
                const std::string_view name=event.name;
                Require(name!="meeting-shiritori-finished" && name!="meeting-shiritori-incompatible",
                        "An interrupted game scored or rejected a valid introduction");
                if(name=="meeting-shiritori-word") {
                    const auto& text=turn==1 ? first_word : reply_word;
                    Require(turn && ++words==1 && event.values.at(0).second==int(turn) &&
                            event.values.at(1).second==int(turn==1) &&
                            event.text==std::vector<std::string>{text,text},"Wrong word after reentry");
                }
                if(name=="meeting-closed")
                    Require(closure>=0 && ++closed==1 && event.values.at(0).second==closure,
                            "Wrong close reason or repeated close");
            }
            Require(words==unsigned(turn!=0) && closed==unsigned(closure>=0),"Missing word or close");
        };
        if(round<2) {
            for(unsigned tick=2;tick<36;++tick) advance(0);
            advance(0,1);
            sent.push_back(Play(first_word));
            if(!round) opening=center();
            Require(opening!=blank && center()==opening && slots()[1]!=empty_slots[1] && rally()==zero,
                    "The opening word did not start a new rally");
            if(!round) {
                link.incoming=Play(reply_word);
                advance(0,2);
                Require(center()!=opening && center()!=blank && slots()[0]!=empty_slots[0],
                        "Missing valid reply before withdrawal");
                for(unsigned tick=38;tick<=68;++tick) advance(0);
                Require(rally()!=zero,"Withdrawal never exercised a counted word");
                reference.Roster(run,0,1,68,false);
            } else {
                // Momo links to itself by kana. Repeating it still ends this game.
                link.incoming=Play(first_word);
            }
        }
        const bool cancel=round!=1;
        advance(cancel ? 0x4000u : 0u,0,int(cancel));
        Require(!reference.Visible(run),"Abandoned board persisted for a frame");
        for(unsigned tick=0;tick<5500;++tick) {
            const auto view=run.room.activity_snapshot();
            if(view.serial>activity && view.started_command) break;
            advance(0);
            Require(!reference.Visible(run),"Abandoned board returned during the farewell");
        }
        const auto view=run.room.activity_snapshot();
        Require(view.serial>activity && view.started_command && !run.saves && !link.incoming &&
                link.sent==sent && link.attempts==sent,"Exit did not return to activity cleanly");
    }
    Require(run.restored==1 && links[0].polls==3+68 && links[1].polls==3+37 && links[2].polls==3+1,
            "The room restarted or an abandoned channel was polled again");
}

void CheckRooms(const std::filesystem::path& install,const RetailUtilityContents& left,
                const RetailUtilityContents& right,int day,const Reference& reference,bool burst=false) {
    std::array<Link,2> links;
    std::array<unsigned,2> opens{},finished{};
    std::array<std::unique_ptr<ResumeDayRoom>,2> rooms;
    std::array<Pixels,2> people,rally,blank;
    const std::array<MeetingPlayer,2> players{SavedPlayer(left),SavedPlayer(right)};
    Require(players[0].player!=players[1].player && players[0].nickname!=players[1].nickname,
            "The two players need distinguishable labels");
    for (unsigned side=0;side<2;++side) {
        const auto& saved=side ? right : left;
        rooms[side]=std::make_unique<ResumeDayRoom>(install,saved,saved.profile.SavedAt());
        links[side].first=!side;
        links[side].peer=&links[1-side];
        Connect(*rooms[side],links[side],opens[side],day,reference);
    }
    Introduce(rooms,links,left,right);
    std::array<unsigned,2> contact{},activity{},promotions{};
    std::array<bool,2> promoting{},resumed{};
    for (unsigned side=0;side<2;++side) {
        contact[side]=rooms[side]->room.conversation_snapshot().serial;
        activity[side]=rooms[side]->room.activity_snapshot().serial;
    }
    const unsigned limit=burst ? 5500u : 230u;
    for (unsigned tick=1;tick<=limit && !(resumed[0] && resumed[1]);++tick) for (unsigned side=0;side<2;++side) {
        if (resumed[side]) continue;
        auto& run=*rooms[side];
        const unsigned count=side ? 72u : 103u, end=side ? 137u : 138u;
        // The winner committed on 137. Cross on 138 must not discard the
        // losing room's queued acknowledgement and two word points.
        const bool late_exit=burst && !side && tick==end;
        if(late_exit) Require(finished[1]==1 && links[0].incoming==Packet{3},
                              "Partner did not commit before the final Cross");
        const unsigned age=tick>end ? tick-end : 0u;
        const unsigned buttons=burst && age && age<=90 ? (age%2 || age==90 ? 0x2000u : 0x4000u) : 0u;
        run.Step(late_exit ? 0x4000u : buttons);
        if (burst && tick>=end) {
            const auto view=run.room.conversation_snapshot();
            Require(view.serial==contact[side] && !view.boundary_pc && !view.option_count &&
                    !view.word_entry_interactive && !run.room.teaching_snapshot().menu_open &&
                    !run.room.inventory_snapshot().visible,"Result input reopened another action");
            const auto current=run.room.activity_snapshot();
            const bool waiting=current.waiting_control==288u;
            if (waiting && !promoting[side]) ++promotions[side];
            promoting[side]=waiting;
            resumed[side]=tick>=230 && view.completed && current.serial>activity[side] &&
                          current.started_command.has_value() && !waiting;
        }
        for (const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            Require(name!="meeting-closed" && (tick<end || name!="meeting-shiritori-word"),
                    "Shiritori cancelled or played another word after elimination");
            if (name=="meeting-shiritori-finished") {
                Require(tick==end && ++finished[side]==1 && event.values.at(0).second==(side ? 1 : -1) &&
                        event.values.at(1).second==2,"Unexpected Shiritori result update");
                if (burst)
                    Require(event.values.at(2).second==(side ? 20 : 18) &&
                            event.values.at(3).second==(side ? 0 : -1) &&
                            event.values.at(4).second==(side ? 202 : -1),"Wrong first Shiritori award");
            }
        }
        Completion(install,run.room.requested_effects(),0,tick==192);
        Require(reference.Visible(run)==(tick<end+90),"Shiritori board did not follow the 90-update result");
        if (tick>=end+90) continue;
        const auto names=Box(run,409,212,51,17),words=Box(run,409,233,51,17);
        if (tick>1) Require((names!=people[side])==(tick==192) &&
                            (words!=rally[side])==(tick==37 || tick==count),
                            "Participant or rally counter changed on the wrong frame");
        people[side]=names;
        rally[side]=words;
        if (tick==1 || tick==67 || tick==count+30 || tick==137 || tick==192 || tick==end+89) {
            const unsigned active=tick>=192 || (tick>=67 && tick<count+30) ? 1u : 0u;
            reference.Roster(run,side,active,tick,tick>=137);
        }
        if (tick==1) {
            reference.Panel(run,1,0,players[1]);
            reference.Panel(run,0,90,players[0]);
            reference.Panel(run,1,180,players[1]);
            blank[side]=Box(run,10,149,109,16);
        }
        if (tick==36) Require(Box(run,10,149,109,16)!=blank[side],"Accepted word missing from the speaker");
        if (tick==68) reference.Panel(run,0,78.75f,players[0]);
        if (tick==137 && side) {
            auto image=reference.base;
            Require(reference.scene.Draw(3,{{3,1}},image,0) &&
                    Box(run,60,122,34,28)==Box(image,0,60,122,34,28),"Wrong first smoke frame");
        }
        if (tick==192) reference.Panel(run,1,90,players[1]);
    }
    for (unsigned side=0;side<2;++side) {
        const std::vector<Packet> sent{Greeting(side),Identity(players[side]),
                                       Play(side ? reply_word : first_word),Packet{std::uint8_t(side ? 3 : 2)}};
        if (burst) {
            Require(resumed[side] && promotions[side]==side && rooms[side]->restored==1,
                    "Shiritori failed to resume ordinary play with exactly one winner promotion");
            rooms[side]->OpenMenu();
        }
        Require(opens[side]==1 && finished[side]==1 && !rooms[side]->saves && !links[side].incoming &&
                links[side].polls==3+(side ? 138u : 139u) && links[side].attempts==sent && links[side].sent==sent,
                "Board replayed a packet, polled after completion or wrote a slot");
    }
}
} // namespace shiritori_board_checks

int CheckShiritoriBoard(const std::filesystem::path& install,const std::filesystem::path& source) {
    using namespace shiritori_board_checks;
    Require(dokodemo::audio::Win32Player::UsesNullOutput(),"Shiritori board checks need null output");
    const auto input=ReadRetailSlot(source);
    auto left=DecodeTestSlot(input),right=DecodeTestSlot(input);
    const auto profile=left->profile.ReadProfile();
    Require(profile.actor==0,"Shiritori board checks need a Toro slot");
    const Reference reference(install/"assets/game/room-talk");
    CheckPhases(install,profile);
    auto owners=RoomSaveOwners::FromActorGraph(left->actor);
    const auto day=int(owners.day_words[0].children.at(0).word&0x0fffffffu);
    RoomVocabulary words;
    std::string error;
    if (!words.Load(install/"assets/game/post-profile",profile,error)) throw std::runtime_error(error);
    words.RestoreSaveTables(owners.dictionary,owners.questions);
    CheckIntroduction(words.OwnFriendCard());
    words.SetCalendarMinute(1440u*30+660);
    for (unsigned i=0;i<words.row_count();++i) {
        const auto flags=words.FieldInt(i,0);
        if (flags&0x4000) words.WriteNumber(i,0,flags&~0x4000);
    }
    for (unsigned side=0;side<2;++side) {
        auto local=words;
        Learn(local,side ? reply_word : first_word);
        Learn(local,"\x82\xe8\x82\xb7");
        Learn(local,"\x82\xa2\x82\xca");
        owners.dictionary=local.DictionarySaveTable();
        if (side) {
            // Only the in-memory test copy changes. The incoming labels
            // must differ from the local names on both sides.
            auto& rows=owners.dictionary.children.at(0).children;
            auto& card=rows.at(600).children.at(0).children;
            auto& actor=rows.at(0).children.at(0).children;
            const auto other=SavedPlayer(*left);
            const std::string name=other.player=="SORA" ? "HANA" : "SORA";
            const std::string nick=other.nickname=="Mimi" ? "Tama" : "Mimi";
            auto profile2=profile;
            Require(profile2.player.Assign(name) && profile2.nickname.Assign(nick),"Invalid partner labels");
            right->profile.Adopt(profile2);
            card.at(1)=card.at(2)=KscSaveValue{0x50000000u,name,{}};
            actor.at(1)=actor.at(2)=card.at(21)=KscSaveValue{0x50000000u,nick,{}};
        }
        (side ? right : left)->actor=owners.ToActorGraph();
    }
    CheckRooms(install,*left,*right,day,reference);
    CheckBoardReentry(install,*left,day,reference);
    CheckPeerSeals(install,*left,day,reference);
    for (auto action:{ExitAction::disconnect,ExitAction::cancel,ExitAction::cancel_on_drain})
        CheckExit(install,*right,day,reference,action);
    // With two accepted words only the survivor's bonus reaches 20.
    for (auto* saved:{left.get(),right.get()}) {
        auto seeded=RoomSaveOwners::FromActorGraph(saved->actor);
        RoomExchangeSave score;
        score.Restore(seeded.rank_item,seeded.exchange_points);
        Require(score.item_row()==RoomExchangeSave::Row{},"Expected a board fixture without a trophy");
        seeded.exchange_points.children.at(0).word=0x20000000u+16u;
        saved->actor=seeded.ToActorGraph();
    }
    CheckRooms(install,*left,*right,day,reference,true);
    Require(ReadRetailSlot(source)==input,"Shiritori board changed the source slot");
    std::cout<<"Shiritori identity v1, fields 1/21/22, 5 peer seals, 9 invalid greetings, 20 invalid names, "
                "retry, repeat, cancel and isolation\n";
    std::cout<<"Shiritori board two rooms, local 0/1, GAME77 seat changes 2+2, GAME76 smoke 15, "
                "2 to 1 after 55 updates, actor 4/5 once per room, 5 banks x 5 SE levels, "
                "result 90, cancel and disconnect, null PCM\n";
    return 0;
}
