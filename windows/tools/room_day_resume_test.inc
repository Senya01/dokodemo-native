struct ResumeDayRoom {
    using Calendar = dokodemo::gameplay::RetailSaveProfile::Calendar;
    Calendar calendar;
    PostProfile room;
    dokodemo::recovered::PackageView font;
    dokodemo::recovered::RngNativeOwner rng;
    std::unique_ptr<dokodemo::gameplay::TitleRenderer> keyboard;
    std::vector<std::uint8_t> frame = std::vector<std::uint8_t>(2*1024*1024);
    unsigned frames=0, saves=0, clears=0, restored=0, scheduled=0;
    int previous=-1, day=-1;
    struct Framing {
        unsigned serial;
        int scene;
        float actor,x;
        bool wide;
    };
    bool watch_framing=false;
    std::vector<Framing> framing;
    using TripEvent = dokodemo::gameplay::RoomDepartureEvent;
    std::optional<TripEvent> destination;
    std::vector<TripEvent> notebook_events, inventory_actions, erased, sleep_events;
    unsigned sleep_serial=0;
    bool sleep_released=false;
    std::vector<std::vector<std::uint8_t>> calendar_diaries;
    // Include the updates that submit an answer. The next neutral
    // update clears the sound list.
    bool trace_pose=false;
    unsigned pose_start=0;
    std::vector<unsigned> pose_sounds;

    ResumeDayRoom(const std::filesystem::path& install, const dokodemo::gameplay::RetailUtilityContents& saved,
                  const Calendar& test_calendar)
        : calendar(test_calendar), font(RoomFont(install)) {
        std::string error;
        rng.ApplyInitializerTimeT32(168,1,"component calendar room");
        if (!room.Load(install,saved,calendar,error)) throw std::runtime_error(error);
    }
    void Step(unsigned buttons=0) {
        if (!room.Draw(frame,(frames++%2)*surface,buttons,&font,&rng,&calendar,keyboard.get()))
            throw std::runtime_error(room.last_error());
        if (watch_framing) {
            const auto view=room.activity_snapshot();
            framing.push_back({view.serial,int(view.inputs.scene),view.subject_x,view.camera_x,view.wide_view});
        }
        if (trace_pose) {
            const auto view=room.conversation_snapshot();
            if (view.topic_pc==0x8506d && view.serial==6) {
                if(view.dialogue_motion==44 && !pose_start) pose_start=frames;
                for(const auto& cue:room.requested_effects()) {
                    if(cue.bank || cue.group!=3 || cue.sequence!=29) continue;
                    Require(cue.scaled && cue.volume==60,"Wrong gain in Toro's first-pass sound");
                    pose_sounds.push_back(frames);
                }
            }
        }
        for (const auto& event:room.departure_events()) {
            const std::string_view name=event.name;
            if(name=="sleep-check") {
                const auto a=room.activity_snapshot();
                sleep_serial=a.serial;
                sleep_released=a.actor_wait_released;
            }
            if(name=="sleep-check" || name=="wake-posture" || name=="sleep-check-return")
                sleep_events.push_back(event);
            if(name=="calendar-diary-staged") {
                const auto& row=event.text.at(0);
                calendar_diaries.emplace_back(row.begin(),row.end());
            }
            if(name=="inventory-action-applied") inventory_actions.push_back(event);
            if(name=="friend-deleted") erased.push_back(event);
            if(name=="selected") destination=event;
            if(name=="notebook-open" || name=="notebook-return") notebook_events.push_back(event);
            if (name=="named-contact-rejected") {
                for (const auto& [key,value]:event.values) if (std::string_view(key)=="topic")
                    std::cout<<"Rejected "<<room.conversation_snapshot().serial<<" topic "
                             <<std::hex<<value<<std::dec<<'\n';
            }
            if (name=="robo-contact-topic" || name=="named-contact-topic") {
                int site=0, row=-1, topic=0;
                for (const auto& [key,value]:event.values) {
                    if (std::string_view(key)=="topic") topic=value;
                    if (std::string_view(key)=="row") row=value;
                    if (std::string_view(key)=="site") site=value;
                }
                std::cout<<"Selection "<<room.conversation_snapshot().serial<<" site "<<std::hex<<site
                         <<" topic "<<topic<<std::dec<<" row "<<row<<'\n';
            }
            if (name=="room-load-restored") {
                ++restored;
                for (const auto& [field,value]:event.values) {
                    if (std::string_view(field)=="day") day=value;
                    if (std::string_view(field)=="previous_day") previous=value;
                }
            }
            if (name=="diary-staging-clear") ++clears;
            if (name=="scheduled-room-event") ++scheduled;
            if (name=="system-save-written") ++saves;
            if (name=="system-save-unavailable")
                throw std::runtime_error(event.text.empty()?"System save failed":event.text.front());
            Require(name!="gift-received" && name!="diary-created","Later room replayed introductory events");
        }
    }
    void Rest(unsigned ticks) { while (ticks--) Step(); }
    void Key(unsigned key) { Step(); Step(key); Rest(16); }
    template<class F> void Until(F predicate,const char* error,unsigned limit=1800) {
        for (unsigned i=0;i<limit && !predicate();++i) Step();
        if (!predicate()) throw std::runtime_error(error);
    }
    void Start(int source_day, int expected_day) {
        Until([&]{return room.first_activity().has_value();},"Restored room never started activity");
        Require(room.introduction_finished() && day==expected_day && previous==source_day && restored==1 &&
                clears==unsigned(source_day!=expected_day),"Room calendar entry or daily reset differs");
    }
    void OpenMenu() {
        for (unsigned i=0;i<80 && !room.teaching_snapshot().menu_open;++i) Key(0x20);
        Require(room.teaching_snapshot().menu_open && room.teaching_snapshot().menu_cursor==0,"Home menu did not open");
        Rest(30);
    }
    void OpenSection(int col,int resource) {
        OpenMenu();
        Key(0x40); Key(0x40);
        Require(room.teaching_snapshot().menu_cursor==3,"Notebook menu row");
        Key(0x2000); Rest(30);
        for (int i=0;i<col;++i) Key(0x40);
        Require(room.notebook_snapshot().menu_column==col,"Notebook submenu row");
        Key(0x2000);
        Until([&]{const auto state=room.notebook_snapshot();return state.resource==resource && state.list_ready;},
              "Notebook did not finish transition");
    }
    void CloseSection() {
        Key(0x4000);
        Until([&]{return !room.notebook_snapshot().visible;},"Notebook did not close");
        Rest(40);
    }
    void CheckTravelMemo(unsigned actor,unsigned scene) {
        const auto field=[](const TripEvent& event,std::string_view key) {
            for(const auto& [name,value]:event.values) if(key==name) return unsigned(value);
            throw std::runtime_error("Missing travel field");
        };
        Require(destination && field(*destination,"kind")==scene && destination->text.size()==4 &&
                !destination->text[1].empty() && !destination->text[2].empty(),"Travel record missing");
        const auto id=field(*destination,"index");
        const std::vector<std::string> names{destination->text[1],destination->text[2]};
        const auto before=room.activity_snapshot();
        Require(scene && before.inputs.scene==scene && before.started_command,"Not in the expected place");
        notebook_events.clear();
        OpenSection(1,8);
        for(unsigned i=0;i<4;++i) Key(0x20);
        const auto check=[&](int tab) {
            const auto row=room.notebook_snapshot();
            Require(row.list_ready && row.tab==tab && row.count==1 && row.selection==0 &&
                    row.row==163 && row.written=="\x82\xc8" && row.reading==row.written,
                    "Wrong memo while away");
        };
        check(5);
        for(unsigned i=0;i<5;++i) Key(0x80);
        check(13);
        // Keep the outing's minute and deadline unchanged while Word Memo owns the screen.
        const auto second=calendar[1];
        calendar[1]=(second+1)%60;
        Step();
        Require(room.activity_snapshot().solar_tick==((calendar[3]*60+calendar[2])*60+calendar[1])*60,
                "Word Memo left the outing's seasonal clock paused");
        calendar[1]=second;
        CloseSection();
        Require(notebook_events.size()==2 && std::string_view(notebook_events[0].name)=="notebook-open" &&
                std::string_view(notebook_events[1].name)=="notebook-return","Missing notebook transitions");
        const auto resource=field(notebook_events[0],"resource");
        for(const auto& event:notebook_events)
            Require(field(event,"scene")==scene && field(event,"kind")==scene &&
                    field(event,"index")==id && event.text==names && resource &&
                    field(event,"resource")==resource,"Opening the notebook changed the destination");
        Until([&]{
            const auto a=room.activity_snapshot();
            return a.serial>before.serial && a.inputs.scene==scene && a.started_command && a.remaining_ticks>3;
        },"No new activity after the local notebook");
        const auto next=room.activity_snapshot();
        std::cout<<"Trip memo actor "<<actor<<" scene "<<scene<<" descriptor "<<id<<" resource "<<resource
                 <<" tabs 5 13 row 163 activity "<<before.serial<<" to "<<next.serial
                 <<" command "<<*next.started_command<<std::endl;
    }
    void CheckWord() {
        OpenSection(1,8);
        for (int tab=2;tab<=5;++tab) {
            Key(0x20);
            Require(room.notebook_snapshot().tab==tab,"Memo tab did not change");
        }
        const auto row=room.notebook_snapshot();
        const std::string natsume="\x82\xc8\x82\xc2\x82\xdf";
        Require(row.row==163 && row.written==natsume && row.reading==natsume,"Restored lesson differs in notebook");
        CloseSection();
    }
    void RevealDiary() {
        OpenSection(2,12);
        auto page=room.notebook_snapshot();
        Require(page.count==2 && page.selection==1 && !page.detail,"Expected today's empty diary candidate");
        Key(0x80);
        Until([&]{const auto p=room.notebook_snapshot();return p.list_ready && p.detail && p.selection==0;},
              "Previous day's diary entry stayed hidden");
        CloseSection();
    }
    void Save() {
        OpenMenu(); Key(0x10);
        Require(room.teaching_snapshot().menu_cursor==6,"System menu row");
        Key(0x2000); Rest(30); Key(0x40); Key(0x2000);
        Until([&]{return saves==1;},"System did not write a slot");
    }
};



int CheckNamedContactSlot(const std::filesystem::path& game,const std::filesystem::path& input,
                          unsigned fixture_seed) {
    using namespace dokodemo::gameplay;
    const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(input),RetailSaveProfile{});
    const auto actor=saved.profile.ReadProfile().actor;
    Require(actor>=2 && actor<=4,"Named contact needs an alternate actor slot");
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const auto day=owners.day_words[0].children.at(0).word&0x0fffffff;
    auto clock=saved.profile.SavedAt();
    clock[1]=clock[2]=0;
    clock[3]=12;
    ResumeDayRoom run(game,saved,clock);
    run.Start(day,day);
    run.Until([&]{return run.room.activity_snapshot().actor_wait_released;},"No idle actor state for contact");
    run.rng.ApplyInitializerTimeT32(fixture_seed,1,"Controlled named contact selection");
    run.Step();
    run.Step(0x2000);
    unsigned replies=0,letters=0,last_pc=0;
    bool answered=false,completed=false;
    for (unsigned i=0;i<4400 && !completed;++i) {
        const auto state=run.room.conversation_snapshot();
        if(state.boundary_pc) throw std::runtime_error("Named contact source boundary "+std::to_string(state.boundary_pc));
        if (state.message_pc!=last_pc && !state.message.empty()) {
            ++letters;
            last_pc=state.message_pc;
            std::cout << "Actor " << actor << " message " << std::hex << last_pc
                      << " topic " << state.indirect_topic << std::dec << '\n';
        }
        if(!state.option_count) answered=false;
        const bool press=state.option_count && !answered;
        if(press) { answered=true; ++replies; }
        run.Step(press?0x2000:0);
        completed=run.room.conversation_snapshot().completed;
    }
    const auto final=run.room.conversation_snapshot();
    if (!completed || !final.serial || letters<=1 || (actor==4 && !replies))
        throw std::runtime_error("Named contact incomplete: serial "+std::to_string(final.serial)+
            " messages "+std::to_string(letters)+" answers "+std::to_string(replies)+
            " return "+std::to_string(completed));
    const auto prev=run.room.activity_snapshot().serial;
    run.Until([&]{
        const auto state=run.room.activity_snapshot();
        return state.serial>prev && state.started_command.has_value();
    },"Named actor did not resume his activity");
    std::cout << "Actor " << actor << " day " << day << " messages " << letters << " answers " << replies
              << " home activity " << *run.room.activity_snapshot().started_command << '\n';
    return 0;
}

enum class DestinationFixture { initial, roof, lesson, ineligible };

struct DepartureCover {
    unsigned walk=0, closing=0, pose=0, consumed=0, opening=0, covered=0;
    unsigned pending=0;
    bool television=false, lamp=false;
    std::vector<int> preparation;
    unsigned rising=0,from_posture=0;

    void Observe(const ResumeDayRoom& run) {
        if(opening) return;
        const auto now=run.frames;
        for(const auto& e:run.room.departure_events()) {
            const std::string_view name=e.name;
            auto field=[&](std::string_view key) {
                for(const auto& [k,v]:e.values) if(key==k) return unsigned(v);
                throw std::runtime_error("Incomplete travel event");
            };
            const auto black=[&] { return Visible(run.frame,((now-1)%2)*surface).visible==0; };
            if(name=="task" && !walk && field("command")>=144 && field("command")<=152) {
                // Both switches request standing posture before the control
                // action. INU 6B5FC requests 147 when GAME23 returns 3.
                const auto posture=field("posture");
                const auto expected=posture==3 ? 147u : posture==4 ? 151u : posture==5 ? 152u :
                                    posture==7 ? (field("mood")==5 ? 150u : 146u) : 0u;
                Require(!rising && !pending && expected && field("command")==expected &&
                        (field("television") || field("lamp")),"Unexpected preparation posture");
                from_posture=posture;
                preparation.push_back(int(expected));
                rising=expected;
            } else if(name=="ready" && rising) {
                const auto posture=field("posture");
                std::cout<<"Departure posture "<<from_posture<<" command "<<rising<<" ready "<<posture<<std::endl;
                Require(field("command")==rising && posture!=from_posture && (rising!=147 || posture==1),
                        "Departure posture did not finish");
                rising=0;
            } else if(name=="task" && !walk && (field("command")==156 || field("command")==154)) {
                // The script checks GAME28 before GAME40. Both commands wait
                // for the actor, and neither is unconditional.
                const bool tv=field("command")==156;
                Require(!rising && !pending && !lamp && (!tv || !television) && field(tv?"television":"lamp") &&
                        field("posture")<=1,
                        "Unexpected TV or lamp shutdown before departure");
                pending=field("command");
                preparation.push_back(tv?156:154);
            } else if(name=="ready" && pending && field("command")==pending) {
                Require(!field(pending==156?"television":"lamp"),"Room control did not turn off");
                (pending==156 ? television : lamp)=true;
                pending=0;
            } else if(name=="task" && field("command")==175) {
                Require(!walk && !black(),"Outing walk must begin in the visible room");
                walk=now;
            } else if(name=="wipe" && !field("open")) {
                Require(walk && !closing && !black(),"Unexpected beginning of the departure wipe");
                closing=now;
            } else if(name=="task" && walk && field("command")==273) {
                Require(closing && !pose,"Missing departure wipe or repeated last pose");
                pose=now;
            } else if(name=="consumed" && field("scene")) {
                Require(pose && !consumed,"Premature or repeated scene handoff");
                consumed=now;
            } else if(name=="wipe" && field("open")) {
                Require(consumed && !opening,"Arrival opened without scene handoff");
                opening=now;
            }
        }
        if(pose && !opening) {
            Require(now==pose+covered && !Visible(run.frame,((now-1)%2)*surface).visible,
                    "Missing frame or exposed scene during departure");
            ++covered;
        }
    }

    void Complete(unsigned actor) const {
        constexpr unsigned walking[]{75,60,60,65,75};
        Require(!rising && !pending && walk && closing==walk+walking[actor] && pose==closing+40 &&
                consumed>=pose && opening>consumed && covered==opening-pose,"Incorrect departure pacing");
        if(television || lamp)
            std::cout<<"Departure actor "<<actor<<" switched off TV "<<television<<" lamp "<<lamp<<std::endl;
    }

    void Report() const {
        std::cout<<" walk "<<closing-walk<<" wipe "<<pose-closing<<" covered "<<covered<<std::endl;
    }
};

struct StoreGreeting {
    unsigned called=0,greeted=0,ink=0,right=0,answers=0,editors=0,finished=0;
    unsigned reset=0,activity=0,command=0;
    std::vector<unsigned> messages;

    void CheckPanel(const ResumeDayRoom& run) {
        const auto offset=((run.frames-1)%2)*surface;
        unsigned fill=0,edge=0;
        for(unsigned y=0;y<272;++y) for(unsigned x=0;x<480;++x) {
            const auto* p=run.frame.data()+offset+4*(512*y+x);
            const unsigned rgb=(unsigned(p[0])<<16)|(unsigned(p[1])<<8)|p[2];
            if(rgb==0xfbf3bb) ++fill;
            if(rgb==0x552f0d) ++ink;
            if(rgb==0xc79f2f) {
                ++edge;
                right=std::max(right,x);
            }
        }
        Require(fill>3000 && edge>1500 && ink>100 && right<360,"Greeting not visible beside the store walk");
    }

    void Talk(ResumeDayRoom& run,bool follow) {
        const auto before=run.room.activity_snapshot().serial;
        const auto serial=run.room.conversation_snapshot().serial+1;
        auto move=[&](unsigned button=0) {
            run.Step(button);
            Require(run.room.activity_snapshot().inputs.scene==17,"Store contact moved to a different destination");
            for(const auto& event:run.room.departure_events()) if(std::string_view(event.name)=="room-camera") {
                // GAME44 clears the follow toggle at the beginning of
                // the animated return. The wide view comes later.
                bool off=false;
                for(const auto& [key,value]:event.values) if(key=="follow") off=value==0;
                Require(follow && !reset && off && !run.room.activity_snapshot().wide_view,
                        "Unexpected camera change during the store conversation");
                reset=run.frames;
            }
        };
        move(); move(0x2000);
        called=run.frames;
        bool answered=false;
        for(unsigned i=0;i<2800;++i) {
            move();
            const auto state=run.room.conversation_snapshot();
            Require(!state.boundary_pc,"Store conversation reached an unsupported operation");
            if(state.serial<serial) continue;
            Require(state.serial==serial && !state.argument,"Unexpected store contact owner");
            if(state.message_revealed && !state.message.empty() &&
               (messages.empty() || state.message_pc!=messages.back())) {
                if(messages.empty()) {
                    greeted=run.frames;
                    const auto now=run.room.activity_snapshot();
                    Require(now.subject_x==4100.f && now.wide_view!=follow && !state.displayed_lines.empty(),
                            "Greeting did not use the store endpoint");
                    CheckPanel(run);
                }
                messages.push_back(state.message_pc);
            }
            if(state.completed) {
                finished=run.frames;
                break;
            }
            if(state.word_entry_interactive) {
                ++editors;
                move(0x8000); move(); move(0x8000);
            } else if(state.option_count && !answered) {
                Require(state.option_count==3,"Unexpected store question");
                ++answers;
                answered=true;
                move(0x2000);
            } else if(!state.option_count) answered=false;
        }
        Require(messages==std::vector<unsigned>({0x8d3e4,0x3ee8,0x9389,0x3f76,0x7d617}) &&
                called<greeted && greeted<finished && answers==1 && editors==1 &&
                reset==(follow?finished:0),"Incomplete store conversation");
        for(unsigned i=0;i<500;++i) {
            move();
            const auto now=run.room.activity_snapshot();
            if(now.serial>before && now.started_command) {
                Require(now.wide_view,"Store activity did not return to wide");
                activity=run.frames;
                command=*now.started_command;
                return;
            }
        }
        throw std::runtime_error("No activity after the store conversation");
    }
};

// Enter the festival or waterfall through the ordinary outing path.
// These two walks stop far enough to the right for the original
// attention panel to obscure the speaker without triggering framing.
struct OutingGreetingTrial {
    bool follow;
    unsigned arrived=0,activity=0,serial=0,spoken=0,visible=0,ink=0,right=0;
    unsigned replies=0,editors=0,finished=0,resumed=0,next=0;
    std::vector<unsigned> messages;
    void Inspect(const ResumeDayRoom& run) {
        const auto offset=((run.frames-1)%2)*surface;
        unsigned text=0,border=0,edge=0;
        for(unsigned y=0;y<272;++y)for(unsigned x=0;x<480;++x) {
            const auto* p=run.frame.data()+offset+4*(512*y+x);
            const auto rgb=(unsigned(p[0])<<16)|(unsigned(p[1])<<8)|p[2];
            if(rgb==0x552f0d) ++text;
            if(rgb==0xc79f2f) {++border;edge=std::max(edge,x);}
        }
        Require(text==156 && border>1500 && edge>200 && edge<369,
                "The attention panel crossed the speaker or lost its text");
        if(!visible){ink=text;right=edge;spoken=run.frames;}
        else Require(ink==text && right==edge,"The greeting jumped while fully open");
        ++visible;
    }
    void Report(unsigned scene,unsigned model,unsigned home,unsigned last) const {
        Require(arrived<spoken && spoken<finished && finished<resumed && resumed<last &&
                messages.size()>=2 && messages[0]==0x8d3e4 && visible>=2 && replies && next && home,
                "Incomplete outing greeting");
        std::cout<<"Outing greeting "<<scene<<' '<<follow<<' '<<model<<' '<<activity<<' '<<serial<<' '
                 <<arrived<<' '<<spoken<<' '<<visible<<' '<<ink<<' '<<right<<' '<<messages.size()<<' '
                 <<replies<<' '<<editors<<' '<<finished<<' '<<resumed<<' '<<next<<' '<<last<<' '<<home<<'\n';
    }
};

struct StoreCameraTrial {
    StoreGreeting* contact=nullptr;
    bool sender=false;
    unsigned scene_model=0,serial=0,first_frame=0,home_command=0,home_frame=0;
    std::vector<int> modes;
    std::array<std::vector<std::uint8_t>,3> rgb;
    std::array<float,3> camera{};
};

// At Toro's first free scene 11 frame, compare visible grass against both
// possible ground colours. The same full-light foliage belongs over either.
void CheckGrassAfterShadow(const std::filesystem::path& install,const ResumeDayRoom& run,
                           unsigned consumed,unsigned model) {
    using namespace dokodemo::gameplay;
    const auto state=run.room.activity_snapshot();
    Require(model==64 && state.inputs.scene==11 && state.wide_view && consumed && consumed<=run.frames,
            "Missing daytime grass handoff");
    const auto& c=run.calendar;
    const auto season=RoomSolarSeason(c[5],c[4]);
    OutingScene scene;
    std::string error;
    if (!scene.Load(install/"assets/game/post-profile",11,RoomPeriod(season,c[3],c[2]),error))
        throw std::runtime_error(error);
    // Adoption samples the first pose immediately. Advance only completed frames.
    const auto elapsed=run.frames-consumed;
    for (unsigned i=0;i<elapsed;++i) scene.Advance();
    RoomLighting full;
    Require(scene.resource()==model &&
            scene.PrepareFrame(season,c[3]*216000u+c[2]*3600u+c[1]*60u+elapsed,full),
            "No matching grass reference scene");
    auto dim=full;
    const auto end=dim.points.begin()+std::min<std::size_t>(4,dim.points.size());
    const auto sun=std::find_if(dim.points.begin(),end,[](const auto& p){return p.casts_shadow;});
    Require(sun!=end && *std::max_element(sun->color.begin(),sun->color.end())>0,"No active shadow light");
    dim.points.erase(sun);

    using FrameBytes=std::vector<std::uint8_t>;
    const auto page=((run.frames-1)%2)*surface;
    const auto camera=RoomCamera(state.camera_x,980.f,30.f);
    FrameBytes lit(run.frame.size()),bare(lit.size());
    RoomDrawQueue foliage,discard;
    full.queue=&foliage;
    dim.queue=&discard;
    Require(scene.Draw(camera,lit,page,full) && foliage.Draw(lit,page,nullptr,4) &&
            scene.Draw(camera,bare,page,dim) && discard.Draw(bare,page,nullptr,4),
            "Unable to evaluate both ground colours");
    auto shaded=bare;
    auto overShadow=foliage;
    Require(overShadow.Draw(shaded,page,nullptr) && foliage.Draw(lit,page,nullptr),
            "Unable to composite the lit foliage");

    unsigned exposed=0,through=0,covered=0,kept=0,erased=0;
    for (unsigned y=207;y<=232;++y) for (unsigned x=295;x<=359;++x) {
        const std::size_t p=512*y+x,z=2*surface+2*p,k=page+4*p;
        const auto same=[&](const FrameBytes& a,const FrameBytes& b) {
            return std::equal(a.data()+k,a.data()+k+3,b.data()+k);
        };
        // Ignore nearer actors. The ground must have a distinct dark state.
        if (!(bare[z]|bare[z+1]) || bare[z]!=run.frame[z] || bare[z+1]!=run.frame[z+1] ||
            same(bare,lit)) continue;
        if (same(shaded,bare)) {
            exposed+=same(run.frame,bare);
        } else if (316<=x && x<=349 && 215<=y && y<=221) {
            ++covered;
            kept+=same(run.frame,lit) || same(run.frame,shaded);
            through+=!same(lit,shaded) && same(run.frame,shaded);
            erased+=same(run.frame,bare);
        }
    }
    std::cout<<"Grass handoff frame "<<run.frames<<" exposed "<<exposed<<" covered "<<covered
             <<" through "<<through<<" retained "<<kept<<" erased "<<erased<<std::endl;
    Require((exposed || through) && covered && kept==covered && !erased,"Foreground grass lost over the ground shadow");
}

int CheckDestinationSlot(const std::filesystem::path& install,const std::filesystem::path& input,
                         unsigned scene,DestinationFixture fixture=DestinationFixture::initial,
                         StoreCameraTrial* shop=nullptr,bool walker=false,
                         OutingGreetingTrial* greeting=nullptr) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(input);
    auto saved=DecodeRetailUtilityRequest(original,RetailSaveProfile{});
    const auto actor=saved.profile.ReadProfile().actor;
    Require(actor<=4,"The outing slot has an unknown actor");
    const bool named=actor!=0;
    const bool check_deadline=named || scene==12;
    const bool extra=fixture!=DestinationFixture::initial;
    const bool ineligible=fixture==DestinationFixture::ineligible;
    const bool learned=fixture==DestinationFixture::lesson || ineligible;
    Require(!extra || (named && (learned || scene==12)),"Invalid additional destination");
    Require((scene>=1 && scene<=13) || scene==17 || scene==18 || (named && scene>=14 && scene<=19),
            "The ordinary destination roster does not include this scene");
    Require(!std::filesystem::exists(install/"savedata"),
            "The outing test needs an isolated installation without saves");
    auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const auto day=owners.day_words[0].children.at(0).word&0x0fffffff;
    // Use a private copy of the saved learned word for destinations whose
    // NEKO predicates require an eligible word of a different category.
    auto& word=owners.dictionary.children.at(0).children.at(163).children.at(0).children;
    if (!named && (scene==5 || scene==6 || scene==10 || scene==13)) {
        Require(!word.at(1).text.empty(),"Expected a learned word in the fixture");
        word.at(0).word=0x20000024u;
        word.at(7).word=0x20000008u;
        word.at(8).word=0x20000004u;
        word.at(11).word=0x20000000u;
        word.at(12).word=0x20000006u;
    }
    if (named) {
        constexpr unsigned defaults[]{0,19,3,16,11};
        const unsigned initial_kind=extra?defaults[actor]:scene;
        Require(owners.progress_flags[1].children.at(0).word==(0x20000000u|(1u<<initial_kind)),
                "The new actor's initial destination does not match the expected scene");
        if(extra) {
            // Isolate a previously unlocked destination in the test graph.
            // The input slot on disk is unchanged.
            owners.progress_flags[1].children.at(0).word=0x20000000u|(1u<<scene);
        }
        if(learned) {
            const auto& fields=owners.dictionary.children.at(0).children.at(163).children.at(0).children;
            const bool food=!ineligible && (scene==11 || scene==15 || scene==16 || scene==18);
            Require(!fields.at(1).text.empty() && !fields.at(2).text.empty() &&
                    (fields.at(0).word&0x24)==0x24 && fields.at(3).word==0x20000001u &&
                    fields.at(7).word==0x20000000u+(food?128u:8u) &&
                    fields.at(8).word==0x20000000u+(food?2u:4u) && (fields.at(12).word&6),
                    "Invalid destination lesson word");
            saved.actor=owners.ToActorGraph();
        } else if(extra || actor==2) {
            // The cafe and the additional roofs require learned vocabulary.
            // Give a donor word the relevant classification in the test graph.
            auto& rows=owners.dictionary.children.at(0).children;
            Require(!rows.at(1).children.at(0).children.at(1).text.empty(),"Missing outing word fixture");
            rows.at(163)=rows.at(1);
            auto& fields=rows.at(163).children.at(0).children;
            fields.at(0).word=0x20000024u;
            fields.at(3).word=fields.at(4).word=fields.at(11).word=0x20000000u;
            fields.at(7).word=0x20000008u;
            if(extra) fields.at(12).word=0x20000006u;
            saved.actor=owners.ToActorGraph();
        }
    } else {
        owners.progress_flags[1].children.at(0).word=0x20000000u|(1u<<scene);
        saved.actor=owners.ToActorGraph();
    }
    auto clock=saved.profile.SavedAt();
    clock[1]=clock[2]=0;
    clock[3]=scene==7?23:12;
    if(shop) Require(!named && scene==17 && !extra && !saved.profile.ReadLetterSender(),
                     "Store comparison needs Toro with no previous companion");
    // Make a second component input with the previous Robo recorded through
    // the profile API. Both trials start from independent copies of the slot.
    if(walker)
        Require(!named && !shop && !extra && (scene==4 || scene==10),
                "Unexpected close walk destination");
    if(greeting)
        Require(!named && !shop && !walker && !extra && (scene==13 || scene==18),
                "Unexpected greeting trial");
    if(walker || (shop && shop->sender) || (greeting && greeting->follow)) {
        const auto reader=saved.profile.ReadProfile();
        auto sender=reader;
        sender.actor=1;
        Require(!saved.profile.ReadLetterSender() && reader.actor==0 &&
                sender.nickname.Assign("PreviousActor") && sender.player.Assign("PreviousPlayer"),
                "Unexpected state before previous companion fixture");
        saved.profile.Adopt(sender);
        saved.profile.RememberLetterSender();
        saved.profile.Adopt(reader);
        saved.profile.SetFullMenuMode();
        const auto prior=saved.profile.ReadLetterSender();
        Require(prior && prior->actor==1 && saved.profile.ReadProfile().actor==0,
                "No sender in active profile");
    }
    ResumeDayRoom run(install,saved,clock);
    if(greeting || (shop && shop->contact)) {
        run.keyboard=std::make_unique<TitleRenderer>();
        std::string err;
        Require(run.keyboard->LoadSoftkey(install/"assets/game/title",err),"Store keyboard load");
    }
    run.Start(day,day);
    auto initial_serial=run.room.activity_snapshot().serial;
    auto field=[](const RoomDepartureEvent& event,std::string_view name,int fallback=-1) {
        for (const auto& [key,value]:event.values)
            if (name==key) return value;
        return fallback;
    };
    bool arrived=false,handed_off=false,returned=false,home_control=false;
    unsigned model=0,away=0,away_serial=0,return_serial=0;
    int arrival_minute=-1,deadline=-1,late_overlays=-1;
    std::vector<int> motions,arrival_motions;
    unsigned near_command=0,near_serial=0,near_frame=0;
    std::vector<int> view_heights;
    DepartureCover cover;
    std::string unavailable;
    bool saw_refusal=false,resumed_after_refusal=false;
    auto step=[&](unsigned key=0) {
        run.Step(key);
        cover.Observe(run);
        for (const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            if(walker && name=="room-camera") {
                const bool close=view_heights.empty();
                const int eye=field(event,"view_z");
                Require(view_heights.size()<2 && field(event,"scene")==int(scene) &&
                        field(event,"follow")==int(close) && field(event,"z")== (close?600:980) &&
                        field(event,"fov")== (close?18:30) && field(event,"view_fov")>=field(event,"fov") &&
                        eye>0 && eye<field(event,"z"),"Close walk lost its vertical framing");
                view_heights.push_back(eye);
            }
            if(shop && name=="room-camera") {
                const int follow=field(event,"follow");
                Require(field(event,"scene")==17 && (follow==0 || follow==1) &&
                        field(event,"fov")== (follow?18:30) && field(event,"z")== (follow?600:980),
                        "Unexpected store camera transition");
                shop->modes.push_back(follow);
            }
            if (name=="consumed" && field(event,"scene")==int(scene)) {
                model=unsigned(field(event,"resource",0));
                Require(model>=30+3*scene && model<=32+3*scene,"Wrong adopted scene model");
                arrival_minute=field(event,"minute");
                deadline=field(event,"deadline");
                arrived=true;
            }
            if (name=="view" && field(event,"scene")==int(scene)) late_overlays=field(event,"late_overlays");
            if (name=="control" && field(event,"scene")==int(scene)) handed_off=true;
            if (name=="consumed" && field(event,"scene")==0) {
                returned=true;
                return_serial=run.room.activity_snapshot().serial;
            }
            if (name=="return" && field(event,"scene")==0) home_control=true;
            if (name=="task" && !handed_off)
                (arrived?arrival_motions:motions).push_back(field(event,"command"));
            if (name=="outing-unavailable")
                unavailable="; refused at "+std::to_string(field(event,"site"))+
                    ", activity "+std::to_string(field(event,"activity"))+
                    ", conversation "+std::to_string(field(event,"conversation"));
        }
        const auto status=run.room.conversation_snapshot();
        if (status.boundary_pc)
            throw std::runtime_error("Destination source boundary "+std::to_string(status.boundary_pc));
        const auto activity=run.room.activity_snapshot();
        if(ineligible && status.argument==3) {
            constexpr unsigned refused_at[]{0,0x13bd1,0x1379c,0x1420c,0x13d12};
            Require(!status.option_count && status.chosen_option<0,"Ineligible word enabled a destination");
            if(status.running && status.message_revealed && !status.message.empty() &&
               status.message_pc==refused_at[actor]) saw_refusal=true;
            if(saw_refusal && status.completed && !activity.inputs.scene &&
               activity.started_command && activity.serial>initial_serial) resumed_after_refusal=true;
        }
        if (handed_off && !returned && activity.inputs.scene==scene && activity.started_command &&
            activity.serial>initial_serial) {
            away=*activity.started_command;
            away_serial=activity.serial;
        }
    };
    auto key=[&](unsigned button) {
        step();step(button);
        for(unsigned i=0;i<16;++i) step();
    };
    auto until=[&](auto ready,const char* error) {
        for (unsigned i=0;i<1800 && !ready();++i) step();
        if(!ready()) {
            const auto talk=run.room.conversation_snapshot();
            const auto active=run.room.activity_snapshot();
            throw std::runtime_error(std::string(error)+" (topic "+std::to_string(talk.topic_pc)+
                ", reply "+std::to_string(talk.chosen_option)+", dialogue running "+std::to_string(talk.running)+
                ", active scene "+std::to_string(active.inputs.scene)+", serial "+std::to_string(active.serial)+
                ", arrived "+std::to_string(arrived)+", handoff "+std::to_string(handed_off)+unavailable+")");
        }
    };
    auto open_outing=[&] {
        run.OpenMenu();
        key(0x40);
        Require(run.room.teaching_snapshot().menu_cursor==1,"Missing outing menu entry");
        key(0x2000);
        if(ineligible) {
            until([&]{return resumed_after_refusal;},"No refusal and resumed activity for an ineligible word");
            return;
        }
        until([&]{return run.room.conversation_snapshot().option_count>=2;},"No eligible destination choice");
    };
    if(named) {
        open_outing();
        if(ineligible) {
            Require(!arrived && !handed_off && !returned && motions.empty() && unavailable.empty() &&
                    ReadRetailSlot(input)==original && !std::filesystem::exists(install/"savedata"),
                    "Refused outing changed the scene or a slot");
            std::cout<<"Actor "<<actor<<" destination "<<scene<<" refused occupation and resumed at home\n";
            return 0;
        }
        const auto cancel=run.room.conversation_snapshot().option_count;
        key(0x10);
        key(0x2000);
        until([&]{
            const auto talk=run.room.conversation_snapshot();
            return talk.completed && talk.chosen_option==int(cancel);
        },"The actor's outing did not accept the cancel choice");
        Require(!arrived && !handed_off && !returned && motions.empty(),"Cancelled outing changed scenes");
        initial_serial=run.room.activity_snapshot().serial;
    }
    for(unsigned trip=0;trip<(check_deadline?2u:1u);++trip) {
        arrived=handed_off=returned=home_control=false;
        model=away=away_serial=0;
        arrival_minute=deadline=late_overlays=-1;
        motions.clear();
        arrival_motions.clear();
        cover={};
        unavailable.clear();
        open_outing();
        key(0x2000);
        until([&]{return handed_off && away;},"No active destination handoff and ASC");
        const auto image=Visible(run.frame,((run.frames-1)%2)*surface);
        Require(arrived && image.visible>1000,"Destination was not drawn");
        if (scene==11)
            Require(late_overlays==4,"Destination 11 lost its four +12 overlays before the final pass");
        cover.Complete(actor);
        if (!named && scene==11) CheckGrassAfterShadow(install,run,cover.consumed,model);
        if(named) {
            auto expected=cover.preparation;
            expected.insert(expected.end(),{174,175,273});
            if(motions!=expected) {
                std::string actual;
                for(int command:motions) actual+=' '+std::to_string(command);
                throw std::runtime_error("Wrong actor departure motion order"+actual);
            }
            if(arrival_motions!=std::vector<int>{186,188,190,191,178,79,40,74}) {
                std::string actual;
                for(int command:arrival_motions) actual+=' '+std::to_string(command);
                throw std::runtime_error("Wrong actor arrival motion order"+actual);
            }
        }
        if(check_deadline)
            Require(arrival_minute>=0 && deadline-arrival_minute>=5 && deadline-arrival_minute<=10,
                    "Outing did not arm a return deadline 5 to 10 minutes after departure");
        if(greeting) {
            for(unsigned tick=1;tick<=3200;++tick) {
                step();
                const auto now=run.room.activity_snapshot();
                Require(!returned && now.inputs.scene==scene,"Lost greeting destination");
                if(!now.wide_view || now.subject_x!=(scene==13?3900.f:3850.f)) continue;
                greeting->arrived=run.frames;
                greeting->activity=away;
                greeting->serial=away_serial;
                break;
            }
            Require(greeting->arrived && away==(scene==13?838u:986u),"No right-hand activity stop");
            const auto start=run.room.conversation_snapshot().serial;
            if(greeting->follow){step(0x0200);step();}
            step();step(0x2000);
            bool answering=false;
            for(unsigned tick=1;tick<=2800;++tick) {
                step();
                const auto talk=run.room.conversation_snapshot();
                if(talk.serial<=start) continue;
                Require(talk.serial==start+1 && !talk.argument && !returned,"Lost attention owner");
                if(talk.completed){greeting->finished=run.frames;break;}
                if(talk.message_revealed && !talk.message.empty()) {
                    auto& log=greeting->messages;
                    if(log.empty() || log.back()!=talk.message_pc) log.push_back(talk.message_pc);
                    if(talk.message_pc==0x8d3e4){
                        const auto now=run.room.activity_snapshot();
                        Require(now.wide_view!=greeting->follow && now.serial==greeting->serial &&
                                !talk.displayed_lines.empty(),"Wrong camera during greeting");
                        greeting->Inspect(run);
                    }
                }
                if(talk.word_entry_interactive) {
                    ++greeting->editors;
                    step(0x8000);step();step(0x8000);
                } else if(talk.option_count && !answering) {
                    ++greeting->replies;
                    answering=true;
                    step(0x2000);
                } else if(!talk.option_count) answering=false;
            }
            Require(greeting->finished,"No return from the greeting");
            const auto prior=away_serial;
            until([&]{return returned || away_serial>prior;},"No activity after greeting");
            const auto now=run.room.activity_snapshot();
            Require(!returned && now.inputs.scene==scene && now.wide_view,"Lost activity after greeting");
            greeting->resumed=run.frames;
            greeting->next=away;
        }
        if(shop) {
            for(unsigned tick=0;tick<2800;++tick) {
                step();
                const auto now=run.room.activity_snapshot();
                if(now.wide_view && now.subject_x==4100.f) break;
            }
            shop->scene_model=model;
            shop->serial=away_serial;
            shop->first_frame=run.frames;
            auto sample=[&](unsigned index) {
                const auto now=run.room.activity_snapshot();
                const bool close=shop->sender && index==1;
                Require(!returned && now.inputs.scene==17 && away==956 && now.serial==shop->serial &&
                        now.subject_x==4100.f && now.wide_view!=close,"Lost the walk during the R check");
                Require(now.camera_x>(close?3300.f:2600.f) && now.camera_x<(close?3500.f:2700.f),
                        "Camera stopped short of the store");
                shop->camera[index]=now.camera_x;
                auto& rgb=shop->rgb[index];
                const auto offset=((run.frames-1)%2)*surface;
                rgb.reserve(480*272*3);
                for(unsigned y=0;y<272;++y)for(unsigned x=0;x<480;++x) {
                    const auto* p=run.frame.data()+offset+4*(512*y+x);
                    rgb.insert(rgb.end(),p,p+3);
                }
            };
            sample(0);
            step(0x0200); step();
            sample(1);
            if(shop->contact) shop->contact->Talk(run,shop->sender);
            else {
                for(unsigned i=0;i<8;++i) step();
                step(0x0200); step();
                sample(2);
            }
        }
        if(walker) {
            // The office stops at the front. Scene 10 is still crossing
            // the screen when the player switches to follow and back.
            for(unsigned tick=1;tick<=3600;++tick) {
                step();
                const auto now=run.room.activity_snapshot();
                Require(!returned && now.inputs.scene==scene,"Lost active destination");
                if(!now.wide_view) continue;
                if(scene==4 ? (away==547 && now.subject_x==700.f) :
                              (away==732 && now.subject_x<=-2200.f)) {
                    near_command=away;
                    near_serial=now.serial;
                    near_frame=run.frames;
                    break;
                }
            }
            Require(near_frame!=0,"No near walk on destination");
            for(unsigned i=0;i<2;++i) {
                step(0x0200); step();
                const auto now=run.room.activity_snapshot();
                Require(!returned && now.inputs.scene==scene && now.serial==near_serial &&
                        now.wide_view==bool(i) && view_heights.size()==i+1,
                        "Walk interrupted during camera change");
                if(!i) for(unsigned hold=0;hold<8;++hold) step();
            }
        }
        if (!named && scene==12 && trip==0) {
            // Let the real activities walk to both ends of the roof. A home
            // clamp after the first sample strands the camera at +/-940.
            auto previous=run.room.activity_snapshot();
            unsigned left=0, right=0;
            float west=0, east=0;
            for (unsigned tick=0;tick<1650;++tick) {
                step();
                const auto now=run.room.activity_snapshot();
                Require(!returned && now.inputs.scene==12, "Roof ended while waiting for the camera");
                if (previous.wide_view && now.wide_view && std::abs(now.subject_x)>1000.f) {
                    const auto target=std::clamp(now.subject_x,-2500.f,2500.f);
                    const auto expected=std::floor(.95f*previous.camera_x+.05f*target);
                    Require(now.camera_x==expected, "Wide camera lost the roof bounds");
                    if (target<0) ++left;
                    else ++right;
                    west=std::min(west,now.camera_x);
                    east=std::max(east,now.camera_x);
                }
                previous=now;
            }
            Require(left && right && west<=-1700 && east>=1700, "Wide camera did not reach both roof edges");
            std::cout << "Wide roof travel updates 1650 left " << left << " right " << right
                      << " west " << int(west) << " east " << int(east) << '\n';
        }
        if(trip==1) {
            const unsigned elapsed=unsigned(deadline-arrival_minute);
            for(const unsigned minute:{elapsed-1,elapsed}) {
                const auto previous_serial=away_serial;
                run.calendar[2]=minute;
                until([&]{return returned || away_serial>previous_serial;},
                      "No away activity turn at or before the return deadline");
                Require(!returned && !home_control,"Automatic return occurred before the deadline expired");
            }
            if(scene==12) {
                // Both actor paths must leave the return pending through the
                // last tick of this pause and the next named actor update.
                key(0x20);
                Require(run.room.teaching_snapshot().menu_open,"No menu before roof expiry");
                until([&]{return run.room.activity_snapshot().remaining_ticks!=0;},"No roof pause");
                const auto before=run.room.conversation_snapshot().serial;
                const auto pause=run.room.activity_snapshot();
                run.calendar[2]=elapsed+1;
                for(unsigned i=0;i<pause.remaining_ticks+2;++i) step();
                const auto held=run.room.activity_snapshot();
                Require(!returned && !home_control && run.room.teaching_snapshot().menu_open &&
                        !held.remaining_ticks && held.serial==pause.serial &&
                        run.room.conversation_snapshot().serial==before,
                        "Timed return took control under the away menu");
                key(0x4000);
                const auto resumed=run.room.conversation_snapshot();
                Require(!run.room.teaching_snapshot().menu_open && resumed.serial==before+1 &&
                        resumed.argument==4,"Menu cancellation lost the pending return");
            } else run.calendar[2]=elapsed+1;
        } else {
            for (unsigned i=0;i<80 && !run.room.teaching_snapshot().menu_open;++i) key(0x20);
            Require(run.room.teaching_snapshot().menu_cursor==0,"Away menu did not open");
            for(unsigned i=0;i<30;++i) step();
            key(0x40);
            Require(run.room.teaching_snapshot().menu_cursor==2,"The away menu did not select return home");
            // Keep key()'s neutral, press and 16 releases. Closing takes ten
            // updates, 23A18 posts (0,4) on the next, then the script sees it.
            step();
            const auto prior=run.room.conversation_snapshot().serial;
            for(unsigned tick=0;tick<=16;++tick) {
                step(tick==0 ? 0x2000 : 0);
                if(tick>12) continue;
                const auto menu=run.room.teaching_snapshot();
                const auto flow=run.room.conversation_snapshot();
                Require(menu.menu_open==(tick<10) && menu.menu_result==(tick<10 ? -1 : 1),
                        "Return home closed or published its result on the wrong update");
                Require(!returned && !home_control && (tick<12 ?
                        !flow.running && flow.serial==prior :
                        flow.running && flow.serial==prior+1 && flow.argument==4),
                        "Return home bypassed the posted menu action or failed to start");
            }
        }
        until([&]{return home_control;},"No source return from destination");
        until([&]{
            const auto activity=run.room.activity_snapshot();
            return activity.inputs.scene==0 && activity.started_command.has_value() && activity.serial>away_serial;
        },"Returned room did not resume its own activity");
        Require(returned && ReadRetailSlot(input)==original && !std::filesystem::exists(install/"savedata"),
                "No home scene adoption or the outing modified save data");
        const auto active=run.room.activity_snapshot();
        // 13563 consumes the first-turn flag even for an empty list. A
        // later random location reset must not conceal a failed first pick.
        Require(active.serial==return_serial+1 && active.inputs.first_after_cleanup &&
                active.inputs.actor_field58==0 && active.effective_field58==0 &&
                active.selected_command==active.started_command,
                "First home activity inherited an away location or needed a retry");
        if(greeting) {
            greeting->Report(scene,model,*active.started_command,run.frames);
            return 0;
        }
        if(walker) {
            Require(active.serial>near_serial && run.frames>near_frame+12 &&
                    view_heights.size()==2,"No activity after close walk");
            std::cout<<"Near walk "<<scene<<' '<<model<<' '<<near_command<<' '<<near_serial<<' '
                     <<near_frame<<' '<<view_heights[0]<<' '<<view_heights[1]<<' '
                     <<*active.started_command<<' '<<active.serial<<' '<<run.frames<<std::endl;
            return 0;
        }
        if(shop) {
            shop->home_command=*active.started_command;
            shop->home_frame=run.frames;
            return 0;
        }
        std::cout << "Actor " << actor << " trip " << trip+1 << " destination " << scene << " model " << model
                  << " RGB " << image.visible << " ASC " << away << " then home ASC " << *active.started_command
                  << ", activity serials " << initial_serial << " -> " << away_serial << " -> " << active.serial
                  << " at update " << run.frames;
        if(check_deadline)
            std::cout << ", " << (trip?"automatic":"manual") << " return, deadline "
                      << deadline-arrival_minute << " minutes from departure";
        std::cout << '\n';
        initial_serial=active.serial;
    }
    if(extra) {
        run.Save();
        const auto saved_bytes=ReadRetailSlot(install/"savedata"/"UCJS10002000");
        const auto cold=DecodeRetailUtilityRequest(saved_bytes,RetailSaveProfile{});
        const auto reloaded=RoomSaveOwners::FromActorGraph(cold.actor);
        Require(reloaded.progress_flags[1].children.at(0).word==owners.progress_flags[1].children.at(0).word &&
                cold.profile.ReadProfile().actor==actor,"System save lost the additional destination");
        if(learned) {
            const auto& prior=owners.dictionary.children.at(0).children.at(163).children.at(0).children;
            const auto& after=reloaded.dictionary.children.at(0).children.at(163).children.at(0).children;
            Require(prior.at(1).text==after.at(1).text && prior.at(2).text==after.at(2).text &&
                    prior.at(7).word==after.at(7).word && prior.at(8).word==after.at(8).word,
                    "System save changed the spelling, reading or category");
        }
        ResumeDayRoom independent(install,cold,run.calendar);
        independent.Start(day,day);
        independent.OpenMenu();
        independent.Key(0x40);
        Require(independent.room.teaching_snapshot().menu_cursor==1,"Missing cold outing menu entry");
        independent.Key(0x2000);
        independent.Until([&]{return independent.room.conversation_snapshot().option_count==2;},
                          "Cold room lost the additional destination option");
        Require(ReadRetailSlot(input)==original && ReadRetailSlot(install/"savedata"/"UCJS10002000")==saved_bytes,
                "Donor or output slot changed during cold verification");
        std::cout<<"Actor "<<actor<<" destination "<<scene<<" survived System save and cold menu\n";
    }
    return 0;
}

int CheckStoreCamera(const std::filesystem::path& install,const std::filesystem::path& input) {
    StoreCameraTrial first,second;
    second.sender=true;
    for(auto* trial:{&first,&second}) {
        CheckDestinationSlot(install,input,17,DestinationFixture::initial,trial);
        Require(trial->home_command && trial->home_frame>trial->first_frame+12,
                "Store walk did not resume at home");
    }
    Require(first.scene_model==second.scene_model && first.serial==second.serial &&
            first.first_frame==second.first_frame && first.home_frame==second.home_frame &&
            first.home_command==second.home_command,"Store trials took different paths");
    Require(first.modes.empty() && second.modes==std::vector<int>({1,0}),
            "R requires a previous companion and must toggle exactly twice");
    Require(first.rgb[0]==second.rgb[0] && first.rgb[2]==second.rgb[2] &&
            first.rgb[0].size()==480*272*3 && first.rgb[2].size()==480*272*3 &&
            first.rgb[1].size()==480*272*3 && first.rgb[1].size()==second.rgb[1].size(),
            "Store comparison lost a complete matching wide frame");
    unsigned changed=0;
    for(std::size_t p=0;p<first.rgb[1].size();p+=3) {
        const auto* left=first.rgb[1].data()+p;
        if(!std::equal(left,left+3,second.rgb[1].data()+p)) ++changed;
    }
    Require(changed>100000,"The follow camera did not reach the screen");
    std::cout<<"Store camera model "<<first.scene_model<<" serial "<<first.serial
             <<" frame "<<first.first_frame<<" wide "<<int(first.camera[0])<<" follow "<<int(second.camera[1])
             <<" back "<<int(second.camera[2])<<" RGB "<<changed<<" home "<<first.home_command
             <<" update "<<first.home_frame<<'\n';
    return 0;
}

int CheckStoreGreeting(const std::filesystem::path& install,const std::filesystem::path& input) {
    StoreGreeting wide,follow;
    StoreCameraTrial a,b;
    a.contact=&wide;
    b.contact=&follow;
    b.sender=true;
    for(auto* trial:{&a,&b}) CheckDestinationSlot(install,input,17,DestinationFixture::initial,trial);
    Require(a.scene_model==b.scene_model && a.serial==b.serial && a.first_frame==b.first_frame &&
            a.modes.empty() && b.modes==std::vector<int>({1}) &&
            a.rgb[0]==b.rgb[0] && a.rgb[1]!=b.rgb[1] && a.first_frame+4==wide.called &&
            wide.called==follow.called && wide.greeted==follow.greeted && wide.ink==follow.ink &&
            wide.right>follow.right && wide.finished==follow.finished &&
            wide.activity==follow.activity && wide.command==follow.command &&
            a.home_frame==b.home_frame && a.home_command==b.home_command,
            "The two views did not complete the same store visit");
    std::cout<<"Store greeting call "<<wide.called<<" shown "<<wide.greeted<<" ink "<<wide.ink
             <<" wide "<<wide.right<<" follow "<<follow.right<<" messages "<<wide.messages.size()
             <<" answers "<<wide.answers<<" editors "<<wide.editors<<" reset "<<follow.reset
             <<" finish "<<wide.finished<<" activity "<<wide.command<<" at "<<wide.activity
             <<" home "<<a.home_command<<" at "<<a.home_frame<<'\n';
    return 0;
}

int CheckNextDaySlot(const std::filesystem::path& install,const std::filesystem::path& original) {
    using namespace dokodemo::gameplay;
    namespace fs=std::filesystem;
    const auto input=fs::canonical(original);
    const auto directory=fs::canonical(install);
    const auto out=directory/"savedata"/"UCJS10002000";
    Require(input.filename()=="UCJS10002000" && !fs::exists(out.parent_path()) &&
            !fs::is_symlink(fs::symlink_status(out.parent_path())),"Supply a fresh separate installation without savedata");
    const auto original_bytes=ReadRetailSlot(input);
    const auto first=DecodeRetailUtilityRequest(original_bytes,RetailSaveProfile{});
    const auto date=first.profile.SavedAt();
    const auto before=RoomSaveOwners::FromActorGraph(first.actor);
    const auto day_word=before.day_words[0].children.at(0).word;
    const auto original_page=first.profile.FirstDayDiary();
    Require(date[5]==11 && date[6]==2026 && original_page &&
            ((date[4]==19 && day_word==0x20000001 && !original_page->revealed) ||
             (date[4]==20 && day_word==0x20000002 && original_page->revealed)),
            "Expected the private Nov 19 or 20 lesson slot");
    const int source_day=int(day_word & 0x0fffffff);
    const int next_day=source_day+1;
    const ResumeDayRoom::Calendar clock{0,22,53,14,date[4]+1,date[5],date[6]};
    Require(fs::create_directory(out.parent_path()) && fs::create_directory(out),"Cannot create exclusive test slot");
    for (const char* name:{"PARAM.SFO","DATA.BIN","ICON0.PNG","ICON1.PMF","PIC1.PNG","SND0.AT3"})
        fs::copy_file(input/name,out/name);
    const auto first_private=DecodeRetailUtilityRequest(ReadRetailSlot(out),RetailSaveProfile{});
    {
        ResumeDayRoom room(directory,first_private,clock);
        room.Start(source_day,next_day); room.CheckWord(); room.RevealDiary(); room.Save();
    }
    const auto restored=DecodeRetailUtilityRequest(ReadRetailSlot(out),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(restored.actor);
    const auto page=restored.profile.FirstDayDiary();
    Require(after.day_words[0].children.at(0).word==0x20000000u+unsigned(next_day) &&
            after.day_words[1].children.at(0).word==before.day_words[1].children.at(0).word+1440,
            "System did not persist the updated day counter and midnight");
    Require(page && page->revealed && page->date==original_page->date && page->text==original_page->text,
            "System did not preserve the revealed original diary entry");
    const auto& staging=after.diary_staging.children.at(0).children;
    const auto& counter=after.message_counter.children.at(0).children;
    Require(staging.size()==7 && std::all_of(staging.begin(),staging.end(),[](const auto& v){return v.word==0;}) &&
            counter.at(0).word==0x20000000 &&
            counter.at(3).word==after.day_words[1].children.at(0).word+clock[3]*60+clock[2],
            "System save lost the daily message reset or its actual minute");
    Require(EncodeKscSaveGraph(after.dictionary.children.at(0))==EncodeKscSaveGraph(before.dictionary.children.at(0)),
            "Day transition changed the saved dictionary");
    ResumeDayRoom independent(directory,restored,clock);
    Require(restored.profile.SavedAt()==independent.calendar,"Second slot did not contain component save time");
    independent.Start(next_day,next_day); independent.CheckWord(); independent.RevealDiary();
    Require(ReadRetailSlot(input)==original_bytes,"Source private slot changed");
    std::cout<<"component calendar Nov "<<date[4]<<"->"<<clock[4]<<", day "<<source_day<<"->"<<next_day
             <<", notebook row 163 and both strings, diary empty then revealed, System save, "
             <<"fresh room from protected bytes day "<<next_day<<"->"<<next_day<<", activity ASC "
             <<*independent.room.first_activity()<<"\n";
    return 0;
}

void RequirePenultimateInput(const dokodemo::gameplay::RoomSaveOwners& owners) {
    Require(owners.day_words[0].children.at(0).word==0x20000002 &&
            owners.progression_words[0].children.at(0).word==0x2000000e &&
            !(owners.progress_flags[0].children.at(0).word&2),"Expected the private day-two slot before the farewell");
}

int MakePenultimateWindowSlot(const std::filesystem::path& install, const std::filesystem::path& original) {
    using namespace dokodemo::gameplay;
    const auto output=std::filesystem::canonical(install)/"savedata"/"UCJS10002000";
    Require(original.filename()=="UCJS10002000" && !std::filesystem::exists(output.parent_path()) &&
            !std::filesystem::is_symlink(std::filesystem::symlink_status(output.parent_path())),
            "Supply a fresh separate installation without savedata");
    const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(original),RetailSaveProfile{});
    auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    RequirePenultimateInput(owners);
    // Keep the authenticated slot's real calendar and start the window at its event boundary.
    owners.day_words[0].children.at(0).word=0x2000000d;
    WriteRetailSlot(output,install,BuildRetailUtilityRequest(saved.profile,owners.ToActorGraph()));
    return 0;
}

int CheckPenultimateSlot(const std::filesystem::path& install, const std::filesystem::path& original,
                         bool press_circle, bool linked=false,ending_program::Visits* visits=nullptr) {
    using namespace dokodemo::gameplay;
    namespace fs=std::filesystem;
    const auto input=fs::canonical(original);
    const auto directory=fs::canonical(install);
    const auto output=directory/"savedata"/"UCJS10002000";
    if (linked) Require(input==fs::canonical(output),"Linked stay must resume its own saved slot");
    else Require(input.filename()=="UCJS10002000" && !fs::exists(output.parent_path()) &&
                 !fs::is_symlink(fs::symlink_status(output.parent_path())),
                 "Supply a fresh separate installation without savedata");
    const auto original_bytes=ReadRetailSlot(input);
    auto saved=DecodeRetailUtilityRequest(original_bytes,RetailSaveProfile{});
    auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    if (linked) {
        Require(owners.day_words[0].children.at(0).word==0x2000000cu &&
                owners.progression_words[0].children.at(0).word==0x2000000eu &&
                (owners.progress_flags[0].children.at(0).word&7)==1,"Expected a completed linked day 12");
    } else {
        RequirePenultimateInput(owners);
        owners.day_words[0].children.at(0).word=0x2000000c;
        saved.actor=owners.ToActorGraph();
    }
    const auto original_page=saved.profile.FirstDayDiary();
    const auto date=saved.profile.SavedAt();
    const auto choice=0x2000u;
    ResumeDayRoom run(directory,saved,{0,0,53,14,date[4]+1,date[5],date[6]});
    if(visits) visits->Start(run.room,ending_program::Visits::before);
    unsigned navigation_on=0, navigation_off=0, offers=0, answers=0;
    unsigned event_cues=0, circle_cues=0, returns=0;
    std::vector<int> selected, primary, secondary;
    unsigned buttons=0;
    for (unsigned update=0;update<4200 && !(returns && run.room.first_activity());++update) {
        run.Step(buttons);
        buttons=0;
        for (const auto& cue:run.room.requested_effects()) {
            if (cue.bank!=5 || !cue.scaled) continue;
            if (cue.group==1 && cue.sequence==8 && cue.volume==96) ++event_cues;
            if (!answers && cue.group==0 && cue.sequence==4 && cue.volume==128) ++circle_cues;
        }
        for (const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            if (name=="scheduled-room-event" || name=="scheduled-room-return") {
                Require(event.values[0].second==2 && event.values[1].second==13,"Wrong scheduled event");
                if (name=="scheduled-room-return") ++returns;
            } else if (name=="scheduled-navigation") {
                if (event.values[0].second) ++navigation_on;
                else ++navigation_off;
            } else if (name=="scheduled-actor-command") {
                const auto command=event.values[0].second;
                (event.values[1].second?secondary:primary).push_back(command);
                if (command==79 && !navigation_off && ++offers==1 && !press_circle) run.calendar[2]=59;
            } else if (name=="scheduled-actor-selection") {
                selected.push_back(event.values[0].second);
            } else if (name=="scheduled-room-choice") {
                Require(event.values[0].second==2,"Scheduled question did not have two options");
                ++answers;
                buttons=choice;
            }
        }
        if (press_circle && offers && !navigation_off && !circle_cues && update%4==0) buttons=choice;
    }
    std::cout<<"event "<<run.scheduled<<", day "<<run.previous<<"->"<<run.day<<", "
             <<(press_circle?"Circle request":"deadline")<<", navigation "<<navigation_on<<"/"<<navigation_off
             <<", offers "<<offers<<", choices "<<answers<<", returns "<<returns<<", event cues "<<event_cues
             <<", Circle cues "<<circle_cues<<", actor switches";
    for (const auto record:selected) std::cout<<" "<<record;
    std::cout<<", primary ASC";
    for (const auto command:primary) std::cout<<" "<<command;
    std::cout<<", secondary ASC";
    for (const auto command:secondary) std::cout<<" "<<command;
    std::cout<<", room ASC "<<run.room.first_activity().value_or(0)<<", update "<<run.frames<<std::endl;
    Require(run.day==13 && run.previous==12 && run.clears==1 && run.scheduled==1 &&
            navigation_on==1 && navigation_off==1 && offers==1 && answers==4 && returns==1 &&
            event_cues==1 && circle_cues==unsigned(press_circle) &&
            run.room.introduction_finished() && run.room.first_activity().has_value() &&
            selected==std::vector<int>{1,0,1,0,1,0,1,0} && secondary==std::vector<int>{280,39,281,282} &&
            !primary.empty() && primary.back()==74,"Incomplete scheduled event, actor commands, or room return");

    if (!linked) run.CheckWord();
    run.Save();
    Require(std::distance(fs::directory_iterator(output),fs::directory_iterator{})==6,
            "System did not produce the six expected slot members");
    const auto saved_again=DecodeRetailUtilityRequest(ReadRetailSlot(output),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(saved_again.actor);
    Require(after.day_words[0].children.at(0).word==0x2000000d &&
            after.progress_flags[0].children.at(0).word==(owners.progress_flags[0].children.at(0).word|2u) &&
            saved_again.profile.SavedAt()==run.calendar,"System save lost the event outcome");
    const auto page=saved_again.profile.FirstDayDiary();
    Require(original_page && page && page->revealed && page->date==original_page->date &&
            page->text==original_page->text,"System save lost the first diary page");
    ResumeDayRoom independent(directory,saved_again,run.calendar);
    independent.Start(13,13);
    if (!linked) independent.CheckWord();
    Require(independent.scheduled==0 && (linked || ReadRetailSlot(input)==original_bytes),
            "Completed event started again or input slot changed");
    std::cout<<"System save bit 2, six protected slot files, reload 13->13 and ASC "
             <<*independent.room.first_activity()<<", no event replay\n";
    return 0;
}
