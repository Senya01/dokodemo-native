void AwayWord(ContinuousRoom& game,unsigned category,unsigned serial) {
    auto& room=game.room;
    const auto previous=room.activity_snapshot().serial;
    auto tap=[&](unsigned input) { game.Step();game.Step(input);game.Step(); };
    game.OpenMenu(); tap(0x2000);
    game.Until([&]{return room.conversation_snapshot().word_entry_interactive;},"No lesson before departure");
    if(serial==2) tap(0x20);
    tap(0x2000); game.Rest(4);
    Require(room.teaching_snapshot().picking,"Kana group");
    tap(0x2000);
    tap(0x8000); tap(0x8000);
    const auto spelling=room.teaching_snapshot().written;
    Require(spelling.size()==2,"Typed spelling length");
    tap(0x8000);
    bool selected=false;
    for(unsigned i=0;i<6000;++i) {
        auto state=room.conversation_snapshot();
        if(state.boundary_pc) throw std::runtime_error("Word frontier "+std::to_string(state.boundary_pc));
        if(state.option_count==19) {
            Require(!selected,"Repeated category selection");
            selected=true;
            for(unsigned k=1;k<category;++k) tap(0x40);
            tap(0x2000);
        } else if(state.option_count) tap(0x2000);
        else game.Step();
        const auto activity=room.activity_snapshot();
        if(state.completed && activity.serial>previous && activity.started_command) {
            const auto draft=room.teaching_snapshot();
            std::cout<<"Learned "<<draft.learned_row<<" category "<<category<<" serial "<<draft.learned_serial
                     <<" bytes "<<draft.learned_written.size()<<" ASC "<<activity.started_command.value()<<std::endl;
            Require(selected && draft.learned_serial==serial && draft.learned_written==spelling &&
                    draft.learned_reading==spelling && draft.learned_row==162+int(serial),"Wrong learned word");
            return;
        }
    }
    throw std::runtime_error("Lesson did not return");
}

// Look at the same completed surface as the game. With both actors visible,
// Kuro's green panel is to the left of the host's regular yellow panel.
void CheckDeliveryPanel(const ContinuousRoom& game,bool visitor) {
    const auto offset=((game.frames-1)%2)*surface;
    const auto rgb=visitor ? std::array<unsigned,3>{217,229,205} : std::array<unsigned,3>{251,243,187};
    unsigned pixels=0;
    for(unsigned y=0;y<180;++y) for(unsigned x=0;x<180;++x) {
        const auto at=offset+(512*y+(visitor?x:300+x))*4;
        if(std::equal(rgb.begin(),rgb.end(),game.frame.begin()+at)) ++pixels;
    }
    Require(pixels>=7000,visitor?"Missing green delivery panel on the left":
                                 "Missing yellow delivery panel on the right");
}

// The first selection of the visiting actor follows GAME44(2) on
// the same update. Capture all 20 interpolation samples, then six held
// samples. The two characters share a centre 400 units to the left of
// the host throughout the move, including while the host stands still.
struct DeliveryFraming {
    unsigned samples=0,first=0;
    float start=0,previous=0,presented=0;
    bool settled=false;
    void Check(const ContinuousRoom& game) {
        if(samples>=26) return;
        const auto view=game.room.activity_snapshot();
        if(!samples) {
            first=game.frames;
            start=view.tracking_x;
            presented=view.camera_x;
        }
        Require(!view.wide_view && game.frames==first+samples,"Interrupted gift close-up");
        const auto centre=view.subject_x-400.f;
        const auto t=float(samples)/20.f;
        const auto curve=(3.f-2.f*t)*t*t;
        const auto expected=samples<20 ? start+(centre-start)*curve
                                       : std::floor(.95f*previous+.05f*centre);
        // The Windows panel offset belongs to the displayed view for
        // the first 20 samples. The tracking filter starts from the
        // unadjusted camera and both views must then agree exactly.
        const auto display=samples<20 ? presented+(centre-presented)*curve : expected;
        if(std::abs(view.tracking_x-expected)>.005f || std::abs(view.camera_x-display)>.005f ||
           (samples>=20 && view.camera_x!=view.tracking_x)) {
            std::cerr<<"Gift camera sample "<<samples<<" frame "<<game.frames<<" start "<<start
                     <<" centre "<<centre<<" got "<<view.tracking_x<<" expected "<<expected
                     <<" display "<<view.camera_x<<" expected "<<display<<std::endl;
            throw std::runtime_error("Gift camera did not approach the shared centre");
        }
        previous=view.tracking_x;
        settled=samples>=20 && previous==centre && view.camera_x==centre;
        ++samples;
    }
};

void AwayDelivery(ContinuousRoom& game,unsigned choice,const std::filesystem::path& install,unsigned actor) {
    auto& room=game.room;
    Require(dokodemo::audio::Win32Player::UsesNullOutput(),"Outing sound verification needs null PCM");
    dokodemo::gameplay::TitleEffects effects(install/"assets/audio");
    unsigned cues=0,homes=0,topics=0,return_requested=0;
    std::vector<int> commands,host,records;
    DeliveryFraming framing;
    std::vector<unsigned> panels;
    unsigned last=0,previous=room.conversation_snapshot().serial;
    const auto& expected=deliveries.at(actor);
    bool opened=false,answered=false,answered_choice=false;
    game.Step(); game.Step(0x2000);
    for(unsigned i=0;i<18000;++i) {
        game.Step();
        const auto state=room.conversation_snapshot();
        if(state.boundary_pc) throw std::runtime_error("Gift boundary "+std::to_string(state.boundary_pc));
        if(state.serial==previous) continue;
        Require(state.serial==previous+1 && !state.argument,"A second action interrupted delivery");
        if(state.message_revealed && !state.message.empty() && state.message_pc!=last) {
            last=state.message_pc;
            const auto& lines=expected.panels;
            if(auto line=std::find(lines.begin(),lines.end(),last);line!=lines.end()) {
                Require(unsigned(line-lines.begin())==panels.size(),"Incorrect delivery panel order");
                CheckDeliveryPanel(game,(line-lines.begin())%2==0);
                panels.push_back(last);
            }
        }
        for(const auto& sound:room.requested_effects()) {
            if(sound.bank==5 && sound.group==1 && sound.sequence==5) {
                Require(sound.scaled && sound.volume==96 && !cues,"Unexpected two-note cue");
                dokodemo::gameplay::RoomAudioFrameTests::Away(effects,sound);
                ++cues;
            }
        }
        for(const auto& event:room.departure_events()) {
            const std::string_view name=event.name;
            const auto field=[&](std::string_view key) {
                for(const auto& [k,v]:event.values) if(key==k) return int(v);
                throw std::runtime_error("Missing travel event field");
            };
            if(name=="robo-contact-topic" || name=="named-contact-topic") {
                Require(actor && field("site")==int(expected.caller) && field("topic")==int(expected.entry) &&
                        room.activity_snapshot().inputs.scene==int(expected.scene),"Wrong named gift caller");
                ++topics;
            }
            if(name=="contact-topic") {
                Require(!actor && field("kind")==int(expected.scene) && field("location_check")==int(expected.caller) &&
                        field("topic")==int(expected.entry) &&
                        !field("boundary"),"Wrong location or source gift handler");
                ++topics;
            }
            if(name=="requested" && !field("scene")) return_requested=game.frames;
            if(name=="consumed" && !field("scene")) {
                Require(return_requested && return_requested<game.frames,"Missing pending gift return");
                ++homes;
            }
            if(name=="scheduled-actor-selection") records.push_back(field("record"));
            if(name=="scheduled-actor-command")
                (field("record") ? commands : host).push_back(field("command"));
        }
        // Keep Kuro through the resident's lines and the home request.
        // Only adoption of scene zero ends the two-actor visit.
        const auto actors=room.activity_snapshot();
        const bool visiting=!records.empty() && !homes;
        Require(actors.secondary_loaded==visiting && actors.secondary_visible==visiting,
                visiting?"Kuro disappeared during delivery":"Unexpected guest outside delivery");
        if(records.size()==1) framing.Check(game);
        if(state.word_entry_interactive) {
            game.Step(0x8000);game.Step();game.Step(0x8000);
        } else if(state.option_count && !answered) {
            answered=true;
            if(last==expected.prompt) {
                Require(!answered_choice && state.option_count==2,"Unexpected number of present choices");
                if(choice==2) {
                    // The departure was at minute zero. Expire every 5–10
                    // minute trip while the two speakers still own the gift.
                    Require(!homes,"Gift returned before its choice");
                    game.calendar[2]=11;
                    game.Step(0x40);game.Step();
                }
                answered_choice=true;
            }
            game.Step(0x2000);
        } else if(!state.option_count) answered=false;
        if(const auto bag=room.inventory_snapshot();!opened && bag.list_ready) {
            opened=true;
            std::cout<<"Opened slot "<<bag.slot<<" gift "<<bag.id<<" rows "<<bag.count<<std::endl;
            Require(bag.slot==1 && bag.count==2 && EligibleDelivery(actor,choice,bag.id),"Wrong gift slot");
            game.Step(0x4000);
        }
        if(state.completed) {
            const int delta=int(choice)-1;
            const int receipt[]{143,186,190,191};
            Require(std::search(host.begin(),host.end(),std::begin(receipt),std::end(receipt))!=host.end(),
                    "Missing home receipt sequence");
            Require(opened && answered_choice && homes==1 && topics==1 && cues==1 &&
                    records==std::vector<int>{1,0,1,0,1,0} &&
                    panels.size()==expected.panels.size() &&
                    std::count(host.begin(),host.end(),87)==1 &&
                    commands==std::vector<int>{212+int(expected.scene),232+int(expected.scene),39,41,255,256,
                                               257+delta,259+delta,253+delta},
                    "Missing visiting actor, two-note cue or inventory visit");
            Require(framing.samples==26 && framing.settled,"Gift camera did not settle on both actors");
            std::cout<<"Delivery camera actor "<<actor<<" answer "<<choice<<" start "<<framing.start
                     <<" centre "<<framing.previous<<" samples "<<framing.samples<<std::endl;
            std::cout<<(actor?"Trip ":"Roof ")<<std::hex<<expected.caller<<" to "<<expected.entry<<std::dec
                     <<" answer "<<choice<<" switches "<<records.size()
                     <<" panels "<<panels.size()<<" visitor commands "<<commands.size()<<" host reaction 87"
                     <<" cue "<<cues<<" home "<<homes<<std::endl;
            return;
        }
    }
    throw std::runtime_error("Gift did not complete");
}
// A regular Circle while the walk from 993 to 1014 crosses two overlapping
// rectangles. Use the actual attention line, posture and approach owners.
int CheckRoboMovingContact(ContinuousRoom& run) {
    auto& room=run.room;
    run.Until([&]{
        const auto a=room.activity_snapshot();
        return a.inputs.scene==19 && !a.inputs.mood && a.remaining_ticks==1;
    },"Missing neutral Robo outing pause",6400);
    Require(room.options_snapshot().values[0]==2,"Expected ordinary attention text speed");
    // Select from the normal scene-19 list on consecutive turns. The
    // initializer controls only the fixture. No actor state is supplied.
    // Neutral candidates 4 and 25 select 993 and 1014. The intervening
    // pause draw contributes 9 ticks above the minimum of 30.
    run.rng.ApplyInitializerTimeT32(117911,1,"Robo scene 19 contact during walk");
    const auto previous=room.activity_snapshot().serial;
    run.Until([&]{
        const auto a=room.activity_snapshot();
        return a.serial>previous && a.remaining_ticks;
    },"Missing first walk",2400);
    const auto initial=room.activity_snapshot();
    Require(initial.started_command==993 && initial.pause_ticks==39,"Wrong Robo approach setup");
    const auto start=initial.subject_x;
    run.Until([&]{
        const auto a=room.activity_snapshot();
        return a.serial>initial.serial && a.started_command && a.subject_x-start>=100.f;
    },"Missing moving contact position",800);
    const auto walk=room.activity_snapshot();
    Require(walk.started_command==1014 && !walk.actor_wait_released && room.room_controller_free(),
            "Expected an active walk with Circle available");

    unsigned reads=0,commands=0,approaches=0,arrivals=0,zooms=0;
    bool attention=false;
    float stopped=0;
    const auto observe=[&](unsigned tick,const auto& talk) {
        if(talk.message_pc==0x6b2a9 && talk.message_revealed && !talk.displayed_lines.empty())
            attention=true;
        const float dx=room.activity_snapshot().subject_x-start;
        for(const auto& e:room.departure_events()) {
            const std::string_view name=e.name;
            if(name=="contact-region") {
                ++reads;
                Require(!e.values.at(0).second && reads<=2,"Lost the outside contact");
                if(reads==1) Require(!tick && dx>110.f && dx<115.f,"Late walk admission");
                else Require(attention && tick==13 && dx>155.f && dx<160.f,
                             "Robo did not keep walking through the attention message");
            } else if(name=="contact-command") {
                Require(reads==2 && e.values.at(0).second==186,"Wrong approach command");
                ++commands;
                stopped=dx;
                std::cout<<"Robo walk 1014 request 186 tick "<<tick<<" offset "<<dx<<std::endl;
            } else if(name=="contact-approach") {
                Require(commands==1 && e.values.at(0).second==19,"Wrong approach owner");
                ++approaches;
            } else if(name=="contact-arrived") {
                // A fresh region lookup at the exit would select a different centre.
                Require(approaches==1 && std::abs(dx-2400.f)<.01f,"Lost the saved GAME19 centre");
                ++arrivals;
            } else if(name=="contact-zoom") {
                Require(arrivals==1,"Zoom before arrival");
                ++zooms;
            }
        }
    };
    run.Contact(false,false,19,nullptr,0,observe);
    const auto next=room.activity_snapshot();
    Require(reads==2 && commands==1 && stopped>345.f && stopped<350.f &&
            approaches==1 && arrivals==1 && zooms==1 && next.serial>walk.serial &&
            next.inputs.scene==19 && !run.saves,"Robo failed to clear the obstacle and resume activity");
    return 0;
}

int CheckAwayTimer(const std::filesystem::path& game,const std::filesystem::path& input,unsigned choice,bool controlled,
                   bool moving_contact=false) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    auto& timer=owners.outing_counter.children.at(0).children;
    const unsigned actor=saved->profile.ReadProfile().actor;
    Require(choice<=2 && actor<deliveries.size(),"Unknown answer or companion");
    const auto& expected=deliveries.at(actor);
    if(controlled) {
        // Set only the prior counter and interval in this component copy.
        // Leave the actual start minute from the intro and the slot intact.
        timer.at(0).word=0x20000013u;
        timer.at(2).word=0x20000005u;
        saved->actor=owners.ToActorGraph();
    }
    const auto before=timer.at(0).word&0x0fffffffu;
    std::cout<<(moving_contact?"Walking contact input ":"Input outing count ")<<before<<" clock "<<(timer.at(3).word&0x0fffffffu)
             <<" interval "<<(timer.at(2).word&0x0fffffffu)<<" places "
             <<(owners.progress_flags[1].children.at(0).word&0x0fffffffu)<<std::endl;
    auto clock=saved->profile.SavedAt();
    clock[3]=actor ? 12 : 16; clock[2]=0;
    auto run=std::make_unique<ContinuousRoom>(game,*saved,clock);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    if(!run->keyboard->LoadSoftkey(game/"assets/game/title",error)) throw std::runtime_error(error);
    run->Start(1,1);
    if(choice) {
        AwayWord(*run,expected.first_category,1);
        AwayWord(*run,expected.next_category,2);
    }
    run->OpenMenu();
    run->Key(0x40); run->Key(0x2000);
    run->Until([&]{return run->room.conversation_snapshot().option_count>=2;},"No place for the test");
    const auto old=run->room.activity_snapshot().serial;
    run->Key(0x2000);
    run->Until([&]{const auto a=run->room.activity_snapshot();
        return a.inputs.scene && a.serial>old && a.started_command && a.remaining_ticks>3;
    },"Away activity did not reach an idle pause",6200);
    const auto scene=run->room.activity_snapshot().inputs.scene;
    std::cout<<(moving_contact?"Walking contact scene ":"Away scene ")<<scene<<std::endl;
    if(moving_contact) {
        Require(actor==1 && scene==19 && !controlled && !choice,"Expected an ordinary Robo trip");
        return CheckRoboMovingContact(*run);
    }
    run->calendar[2]=1;
    Require(before==19 && scene==int(expected.scene),"Expected the starting place one contact before the counter threshold");
    if(choice) {
        const auto activity=run->room.activity_snapshot().serial;
        const auto serial=run->room.conversation_snapshot().serial;
        AwayDelivery(*run,choice,game,actor);
        run->Until([&]{
            const auto next=run->room.activity_snapshot();
            return !next.inputs.scene && next.serial>activity && next.started_command;
        },"Missing home activity after delivery",6400);
        Require(run->room.conversation_snapshot().serial==serial+1,
                "The expired trip started a second return after delivery");
    } else {
        // The timer is checked before credit for the next conversation.
        run->Contact();
        Require(run->room.conversation_snapshot().topic_pc!=expected.entry,"Outing gift triggered before 20 contacts");
        run->Contact();
        Require(run->room.conversation_snapshot().topic_pc==expected.entry &&
                run->room.activity_snapshot().inputs.scene==int(expected.scene),"Cancelled lesson did not remain at the destination");
        const auto prev=run->room.activity_snapshot().serial;
        const auto prior=run->room.conversation_snapshot().serial;
        if(controlled) {
            // Contact finishes in an idle pause. Let the trip expire
            // under the menu before choosing or cancelling an action.
            Require(run->room.activity_snapshot().remaining_ticks>3,"No pause after gift cancellation");
            run->Step(0x20);
            run->calendar[2]=11; // All departures here were at minute zero.
            run->Rest(64); // The longest ambient pause is 60 updates.
            Require(run->room.teaching_snapshot().menu_open &&
                    !run->room.activity_snapshot().remaining_ticks &&
                    run->room.conversation_snapshot().serial==prior,"Menu lost the expired trip");
            if(actor) {
                run->Key(0x40);
                Require(run->room.teaching_snapshot().menu_cursor==2,"Missing return row");
                run->Key(0x2000); // Accept the manual action despite the pending timer.
            } else {
                run->Key(0x10);run->Key(0x2000);run->Rest(30);run->Key(0x40);
                const auto menu=run->room.teaching_snapshot();
                Require(menu.menu_cursor==6 && menu.menu_column==1,"Missing System save row");
                run->Key(0x4000);run->Step(0x4000);
                run->Until([&]{return run->room.room_controller_free();},"System did not release controls",24);
                run->Step(0x20); // Fresh Right on the return's first update.
            }
            const auto trip=run->room.conversation_snapshot();
            Require(!run->room.teaching_snapshot().menu_open && trip.serial==prior+1 &&
                    trip.running && trip.argument==4 && !run->saves,
                    "Lost the selected return or reopened the away menu");
        } else {
            run->OpenMenu();run->Key(0x40);run->Key(0x2000);
        }
        run->Until([&]{
            const auto next=run->room.activity_snapshot();
            return !next.inputs.scene && next.serial>prev && next.started_command;
        },"Missing return after cancellation",6400);
        Require(run->room.conversation_snapshot().serial==prior+1,"Duplicate return after cancellation");
    }
    const auto home=run->room.activity_snapshot();
    Require(!home.secondary_loaded && !home.secondary_visible,"Guest survived gift or manual homecoming");
    const auto activity=*home.started_command;
    run->Save();
    const auto after=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto saved_owners=RoomSaveOwners::FromActorGraph(after->actor);
    const auto& result=saved_owners.outing_counter.children.at(0).children;
    const auto count=result.at(0).word&0x0fffffffu,delay=result.at(2).word&0x0fffffffu;
    std::cout<<"After answer "<<choice<<" saved meter "<<count<<" interval "<<delay
             <<" home ASC "<<activity<<std::endl;
    if(choice) Require(count==1 && delay>=30 && delay<=299,"Wrong delivery clock");
    else Require(count==18 && delay==5 &&
                 !saved_owners.inventory.children.at(0).children.at(1).children.at(0).children.at(0).word,
                 "Cancellation recorded a gift or reset the wrong counter");
    Require(ReadRetailSlot(input)==original,"Source slot changed");
    return 0;
}

// Start from the six files produced by the outing story. The first
// installation places the actual second item. A fresh copy of the result
// starts with the model attached and returns the item to storage.
// Item 61 sits beyond the left edge of the wide shot while Usagi is
// standing at the right. Keep that real frame as a negative control.
// Reload the same two inventories into a second pair of model managers
// and pan an identical camera across a fixed, depth-tested room.
unsigned CompareCurtain(const std::filesystem::path& game,
                        const dokodemo::gameplay::RoomSaveOwners& before,
                        const dokodemo::gameplay::RoomSaveOwners& after,
                        const ResumeDayRoom::Calendar& when,unsigned birthday,
                        std::vector<std::uint8_t> (&rgb)[2]) {
    using namespace dokodemo::gameplay;
    const auto assets=game/"assets/game",media=assets/"post-profile";
    const auto minute=dokodemo::recovered::CalendarScalar7C660(
        dokodemo::recovered::CalendarRecord689B8({int(when[6]),int(when[5]),int(when[4]),int(when[3]),int(when[2])}));
    const auto date=dokodemo::recovered::CalendarBcdDate68FE0(int(minute));
    struct Setup {
        RoomCalendarItems calendar;
        RoomSceneRows scene;
        RoomInventory inventory;
        RoomSceneModels models;
    };
    auto rooms=std::make_unique<Setup[]>(2);
    std::string error;
    for(unsigned i=0;i<2;++i) {
        const auto& owners=i?after:before;
        auto& state=rooms[i];
        if(!state.calendar.Load(media,error) || !state.inventory.Load(assets,error))
            throw std::runtime_error(error);
        state.calendar.Update(date,date,birthday);
        state.scene.Load(media);
        state.scene.RestoreSaveTable(owners.scene_rows);
        state.scene.exchange().Restore(owners.rank_item,owners.exchange_points);
        state.inventory.RestoreSaveTable(owners.inventory);
        if(!state.models.Bind(media,state.calendar,state.scene,state.inventory,error))
            throw std::runtime_error(error);
    }
    RoomMesh mesh;
    if(!mesh.Load(media/"bg_room.bin",error)) throw std::runtime_error(error);
    constexpr float y=3.7320508f,x=y*272/480,z=10500.f/10300.f;
    constexpr std::array<float,16> world{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    const std::vector<std::pair<unsigned,std::uint32_t>> clips{{5,11*216000+32*3600},{21,0},{19,0}};
    const auto light=mesh.Lighting(clips);
    unsigned visible=0;
    for(int position:{600,-950}) {
        const std::array<float,16> view{x,0,0,0,0,0,z,1,0,y,0,0,
                                       -position*x,-980*y,4400*z-2080000.f/10300.f,4400};
        std::vector<std::uint8_t> backing(2*1024*1024);
        Require(rooms[0].models.Draw(mesh,clips,view,backing,0,&light) &&
                mesh.Draw(clips,world,view,backing,0,&light),"Cannot draw room for curtain check");
        for(unsigned i=0;i<2;++i) {
            auto frame=backing;
            Require(rooms[i].models.DrawGifts(mesh,clips,view,frame,0,&light),"Cannot draw curtain");
            rgb[i].clear();
            for(unsigned row=0;row<272;++row) for(unsigned col=0;col<480;++col) {
                const auto p=(row*512+col)*4;
                rgb[i].insert(rgb[i].end(),frame.data()+p,frame.data()+p+3);
            }
        }
        for(unsigned row=0;row<272;++row) for(unsigned col=0;col<480;++col) {
            const auto p=(row*480+col)*3;
            if(!std::memcmp(rgb[0].data()+p,rgb[1].data()+p,3)) continue;
            Require(position==-950 && col>=108 && col<=130 && row>=50 && row<=176,
                    "Unexpected changes outside the window curtain");
            ++visible;
        }
    }
    Require(visible>0,"Panning to the left never revealed the curtain");
    return visible;
}

int CheckSouvenir(const std::filesystem::path& game,const std::filesystem::path& input,
                  unsigned choice,bool put_away) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    const auto before=RoomSaveOwners::FromActorGraph(saved->actor);
    const auto& item=before.inventory.children.at(0).children.at(1).children.at(0).children;
    const auto actor=saved->profile.ReadProfile().actor;
    const unsigned id=item.at(0).word&0x0fffffffu;
    Require(choice>=1 && choice<=2 && EligibleDelivery(actor,choice,id) &&
            (item.at(6).word!=0)==put_away && (item.at(7).word!=0)==put_away,
            "Expected the original delivered item in the requested state");
    const auto initial=saved->profile.SavedAt();
    auto run=std::make_unique<ResumeDayRoom>(game,*saved,initial);
    run->Start(1,1);
    const auto baseline=run->room.activity_snapshot();
    Require(!baseline.inputs.scene && baseline.started_command,"No home activity before placement");
    run->OpenMenu();run->Key(0x10);run->Key(0x10);
    Require(run->room.teaching_snapshot().menu_cursor==5,"Wrong home bag row");
    run->Key(0x2000);
    run->Until([&]{return run->room.inventory_snapshot().list_ready;},"No bag before placement");
    run->Key(0x40);
    auto bag=run->room.inventory_snapshot();
    Require(bag.count==2 && bag.slot==1 && bag.id==int(id) && bag.category==int(!put_away),
            "Wrong item before the menu command");
    run->Key(0x2000);
    run->Until([&]{return run->room.inventory_snapshot().actions_ready;},"Missing item action panel");
    if (put_away) run->Key(0x40);
    Require(run->room.inventory_snapshot().action_cursor==unsigned(put_away),"Wrong souvenir command");
    run->Key(0x2000);
    run->Until([&]{return run->room.inventory_snapshot().list_ready && !run->inventory_actions.empty();},
               "No item action receipt");
    bag=run->room.inventory_snapshot();
    Require(bag.slot==1 && bag.id==int(id) && bag.category==int(put_away) && run->inventory_actions.size()==1,
            "Souvenir command did not update one row");
    const auto& event=run->inventory_actions.front();
    const auto command=put_away?14:13;
    Require(event.values.size()==3 && event.values[0].second==1 && event.values[1].second==int(id) &&
            event.values[2].second==command && event.text.size()==1,"Wrong applied inventory event");
    const auto& receipt=event.text.front();
    run->Key(0x4000);
    run->Until([&]{
        const auto activity=run->room.activity_snapshot();
        return !run->room.inventory_snapshot().visible && activity.serial>baseline.serial &&
                activity.started_command && !activity.inputs.scene;
    },"No new home activity after changing the item",6400);
    Require(!run->saves && run->inventory_actions.size()==1,"Premature save or repeated item action");
    run->Save();
    const auto mounted=ReadRetailSlot(game/"savedata"/"UCJS10002000");
    auto restored=DecodeTestSlot(mounted);
    const auto updated=RoomSaveOwners::FromActorGraph(restored->actor);
    auto& table=updated.inventory.children.at(0).children;
    const auto& row=table.at(1).children.at(0);
    const auto& fields=row.children;
    const auto bytes=EncodeKscSaveGraph(row);
    Require(ReadRetailSlot(input)==original && mounted!=original && restored->profile.SavedAt()==initial &&
            bytes.size()==receipt.size() && !std::memcmp(bytes.data(),receipt.data(),bytes.size()),
            "System save changed the item action or its input");
    Require(fields.size()==10 && fields[0].word==item[0].word && fields[1].text==item[1].text &&
            fields[2].text==item[2].text && fields[3].word==item[3].word && fields[4].word==item[4].word &&
            fields[5].word==0x10000000,"Item identity, name, date or status changed");
    const auto& placed=put_away?item:fields;
    Require(placed[6].word>=0x20000000 && placed[6].word<0x20000064 && placed[7].word>=0x20000000 &&
            placed[7].word<0x20000014 && placed[9].word>>28==2,"Missing home item state");
    if(put_away)
        Require(!fields[6].word && !fields[7].word && fields[8].word==item[8].word &&
                fields[9].word==0x20000000,"Storing the souvenir did not release its model");
    const auto spot=placed[7].word&0xffff;
    if(id==112 || id==117) {
        const auto x=int((placed[9].word&0x0fffffffu)^0x08000000u)-0x08000000;
        Require(id==112?(spot==17 && placed[8].word==0x20000005 && x>=-310 && x<=310):
                        (spot==6 && !placed[8].word && x>=-5 && x<=5),
                "UFO or wallpaper did not use its source location");
    }

    // Render both authenticated states at the same clock, activity and
    // display update. Only the RGB channels in the visible area count.
    const auto run_saves=run->saves;
    run.reset();
    auto first=std::make_unique<ResumeDayRoom>(game,*saved,initial);
    auto second=std::make_unique<ResumeDayRoom>(game,*restored,initial);
    first->Start(1,1); second->Start(1,1);
    first->Rest(12); second->Rest(12);
    Require(first->frames==second->frames && first->room.activity_snapshot().started_command==
            second->room.activity_snapshot().started_command,"Unpaired souvenir frames");
    const auto base=((first->frames-1)%2)*surface;
    std::vector<std::uint8_t> rgb[2];
    for(auto& image:rgb) image.reserve(480*272*3);
    unsigned different=0;
    for(unsigned y=0;y<272;++y) for(unsigned x=0;x<480;++x) {
        const auto p=base+(y*512+x)*4;
        different+=std::memcmp(first->frame.data()+p,second->frame.data()+p,3)!=0;
        rgb[0].insert(rgb[0].end(),first->frame.data()+p,first->frame.data()+p+3);
        rgb[1].insert(rgb[1].end(),second->frame.data()+p,second->frame.data()+p+3);
    }
    const auto digest=[](const auto& pixels) {
        return dokodemo::core::sha256_hex(pixels.data(),pixels.size());
    };
    if(id==61) {
        Require(actor==2 && !different && rgb[0]==rgb[1],"Unexpected right-side curtain view");
        const auto wide=digest(rgb[0]);
        different=CompareCurtain(game,before,updated,initial,saved->profile.ReadProfile().packed_birthday,rgb);
        std::cout<<"Curtain actor 2 action "<<command<<" live 0 view "<<wide
                 <<" right 0 left "<<different<<std::endl;
    }
    Require(run_saves==1,"Expected a single souvenir save");
    std::cout<<"Souvenir actor "<<actor<<" answer "<<choice<<" item "<<id<<" action "<<command
             <<" slot 1 spot "<<spot<<" changed "<<different<<" saves "<<run_saves
             <<" before "<<digest(rgb[0])<<" after "<<digest(rgb[1])<<std::endl;
    Require(different && ReadRetailSlot(input)==original &&
            ReadRetailSlot(game/"savedata"/"UCJS10002000")==mounted,"No visible decoration or unexpected disk write");
    return 0;
}

int CheckAwayLoad(const std::filesystem::path& game,const std::filesystem::path& input,unsigned choice) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    const auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    const auto& rows=owners.inventory.children.at(0).children;
    const auto& gift=rows.at(1).children.at(0).children;
    const auto& timer=owners.outing_counter.children.at(0).children;
    Require(choice==1 || choice==2,"Unknown outing answer");
    const auto actor=saved->profile.ReadProfile().actor;
    const auto expected=gift.at(0).word&0x0fffffffu;
    Require(EligibleDelivery(actor,choice,expected),"Wrong saved gift for the selected answer");
    std::cout<<"After reward "<<expected<<" meter "<<(timer.at(0).word&0x0fffffffu)
             <<" gift date "<<std::hex<<gift.at(4).word<<std::dec
             <<" text lengths "<<gift.at(1).text.size()<<"/"<<gift.at(2).text.size()<<std::endl;
    Require(timer.at(0).word==0x20000001 && (timer.at(2).word&0x0fffffffu)>=30 &&
            (timer.at(2).word&0x0fffffffu)<=299,"Successful gift lost the next interval");
    Require(gift.size()==10 && gift.at(0).word==(0x20000000u|expected) &&
            !gift[1].text.empty() && !gift[2].text.empty() && gift[3].word==0x20000000u &&
            gift[4].word>0x20000000u && gift[5].word==0x20000000u && !gift[6].word &&
            !gift[7].word && !gift[8].word && gift[9].word==0x20000000u,
            "The saved item lost its identity, date or default storage state");
    for(unsigned index:{163,164}) {
        const auto& word=owners.dictionary.children.at(0).children.at(index).children.at(0).children;
        Require(word.at(1).text.size()==2 && word[1].text==word.at(2).text,"Lost a lesson during delivery");
    }
    auto run=std::make_unique<ResumeDayRoom>(game,*saved,saved->profile.SavedAt());
    run->Start(1,1);
    Require(!run->room.activity_snapshot().inputs.scene,"Outing gift resumed away from home");
    const auto old=run->room.activity_snapshot().serial;
    run->OpenMenu();run->Key(0x10);run->Key(0x10);
    Require(run->room.teaching_snapshot().menu_cursor==5,"Wrong inventory row");
    run->Key(0x2000);
    run->Until([&]{return run->room.inventory_snapshot().list_ready;},"No bag after restore");
    auto bag=run->room.inventory_snapshot();
    std::cout<<"Bag "<<bag.count<<" row "<<bag.slot<<" gift "<<bag.id<<" category "<<bag.category<<std::endl;
    Require(bag.count==2 && bag.slot==0 && bag.id>=0 && bag.id!=int(expected),
            "Original gift missing when restoring inventory");
    run->Key(0x40);
    bag=run->room.inventory_snapshot();
    std::cout<<"Bag "<<bag.count<<" row "<<bag.slot<<" gift "<<bag.id<<" category "<<bag.category<<std::endl;
    Require(bag.slot==1 && bag.id==int(expected) && bag.category==1,"Missing delivered item on reload");
    run->Key(0x4000);
    run->Until([&]{
        const auto a=run->room.activity_snapshot();
        return !run->room.inventory_snapshot().visible && a.serial>old && a.started_command && !a.inputs.scene;
    },"Restored inventory did not resume activity",6400);
    Require(ReadRetailSlot(input)==original && !run->saves,"Cold inventory altered the slot");
    std::cout<<"Restored gift "<<bag.id<<" in slot 1 home ASC "
             <<run->room.activity_snapshot().started_command.value()<<std::endl;
    return 0;
}
