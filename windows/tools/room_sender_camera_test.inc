// Run two independent rooms from the same real System slot. Only one
// receives R initially, so animation and the light clock match exactly.
int CheckSenderCamera(const std::filesystem::path& game, const std::filesystem::path& slot,
                      bool expected_sender) {
    using namespace dokodemo::gameplay;
    const auto source=ReadRetailSlot(slot);
    const auto saved=DecodeRetailUtilityRequest(source,RetailSaveProfile{});
    const auto profile=saved.profile.ReadProfile();
    const auto sender=saved.profile.ReadLetterSender();
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const auto day=int(owners.day_words[0].children.at(0).word & 0x0fffffffu);
    Require(sender.has_value()==expected_sender && day>0 && profile.actor<5,
            "The supplied slot has the wrong sender or no resident");
    const auto load=[&] {
        auto run=std::make_unique<ContinuousRoom>(game,saved,saved.profile.SavedAt());
        run->Start(day,day);
        run->Until([&]{return run->room.room_controller_free() &&
                              run->room.activity_snapshot().remaining_ticks>20;},
                   "No ordinary room control before R",6400);
        Require(!run->scheduled && !run->room.activity_snapshot().inputs.scene,
                "Camera comparison requires an ordinary home room");
        return run;
    };
    auto active=load(), other=load();
    const auto difference=[&] {
        Require(active->frames==other->frames,"Camera views lost frame synchronization");
        const auto offset=((active->frames-1)%2)*surface;
        unsigned changed=0;
        for (unsigned y=0;y<272;++y) for (unsigned x=0;x<480;++x) {
            const auto i=offset+4*(512*y+x);
            const auto* a=active->frame.data()+i;
            const auto* b=other->frame.data()+i;
            if (a[0]!=b[0] || a[1]!=b[1] || a[2]!=b[2]) ++changed;
        }
        return changed;
    };
    std::vector<int> modes;
    const auto step=[&](unsigned buttons=0) {
        active->Step(buttons);
        for (const auto& event:active->room.departure_events()) {
            if (std::string_view(event.name)!="room-camera") continue;
            const int follow=event.values.at(0).second;
            Require(!event.values.at(1).second && (follow==0 || follow==1) &&
                    event.values.at(2).second==(follow?18:30) &&
                    event.values.at(4).second==(follow?600:980),
                    "R selected the wrong room camera projection");
            modes.push_back(follow);
        }
    };
    const auto pair=[&](unsigned buttons=0,unsigned control=0) {
        step(buttons);
        other->Step(control);
    };
    constexpr unsigned shoulder=0x0200;
    Require(!difference(),"The two rooms differed before R");
    pair(shoulder);
    Require(!difference() && modes.empty(),"Camera moved before the posted event");
    pair(shoulder);
    const auto first=difference();
    pair(shoulder);
    pair();
    const auto held=difference();
    if (expected_sender)
        Require(first>4800 && held>4800 && modes==std::vector<int>{1},
                "R did not visibly change the view once while held");
    else
        Require(!first && !held && modes.empty(),"R moved the view without a previous resident");

    // Let the control room catch up. The full-weight initial sample
    // removes any accumulated horizontal lag on the next common reset.
    pair(0,shoulder);
    pair();
    pair(shoulder,shoulder);
    pair();
    Require(!difference() && (expected_sender ? modes==std::vector<int>{1,0} : modes.empty()),
            "Releasing and pressing R did not restore the common wide view");
    other.reset();

    const auto count=modes.size();
    active->OpenMenu();
    step(shoulder); step(shoulder);
    Require(active->room.teaching_snapshot().menu_open &&
            active->room.teaching_snapshot().menu_cursor==0,"R took the menu's input");
    step(shoulder|0x4000);
    for (unsigned i=0;i<80;++i) step(shoulder);
    step(); step();
    Require(modes.size()==count && !active->room.teaching_snapshot().menu_open &&
            active->room.room_controller_free(),"A held menu press escaped to the room");

    if (expected_sender) {
        active->Until([&]{return active->room.activity_snapshot().remaining_ticks>8;},
                      "No activity before the camera contact",6400);
        step(shoulder); step();
        Require(modes==std::vector<int>{1,0,1},"R was not rearmed after leaving the menu");
        active->keyboard=std::make_unique<TitleRenderer>();
        std::string error;
        Require(active->keyboard->LoadSoftkey(game/"assets/game/title",error),"Missing contact keyboard");
        // The real approach and farewell use GAME44. Its return clears
        // the script toggle, so the first fresh R must turn following on.
        active->Contact();
        step(shoulder); step();
        Require(modes==std::vector<int>{1,0,1,1},"The ordinary farewell retained the previous camera toggle");
        step(shoulder); step();
        Require(modes.back()==0 && modes.size()==5,"Camera could not be cancelled after an ordinary return");
    }
    Require(!active->saves && ReadRetailSlot(slot)==source,"Camera changes rewrote the System slot");
    std::cout<<"Sender camera actor "<<profile.actor<<" sender "<<(sender?int(sender->actor):-1)
             <<" changed "<<first<<" held "<<held<<" restored 0 menu 0 contacts "<<unsigned(expected_sender)
             <<" manual "<<modes.size()<<" saves 0\n";
    return 0;
}
