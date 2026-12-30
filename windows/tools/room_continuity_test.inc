// Sample the completed colour surface, excluding the row padding. A message
// can finish revealing before the wipe has uncovered its speech panel.
bool SpeechPanelDrawn(const ResumeDayRoom& game) {
    const auto offset=((game.frames-1)%2)*surface;
    unsigned fill=0,edge=0,ink=0;
    for(unsigned y=0;y<272;++y) for(unsigned x=0;x<480;++x) {
        const auto* px=game.frame.data()+offset+4*(512*y+x);
        const unsigned rgb=unsigned(px[0])<<16|unsigned(px[1])<<8|px[2];
        if(rgb==0xfbf3bb) ++fill;
        if(rgb==0xc79f2f) ++edge;
        if(rgb==0x552f0d) ++ink;
    }
    return fill>=7000 && edge>=1800 && ink>=100;
}

// Start from a real System slot. Drive the normal room state machine, including
// the actor and input gate. Only the cross-check of G59D4 changes an input cell.
struct ContinuousRoom : ResumeDayRoom {
    using ResumeDayRoom::ResumeDayRoom;
    unsigned wake_prompts=0;

    struct ContactResult { unsigned topic, answers, editors; };
    ContactResult Contact(bool lesson=false,bool sleeping=false,std::optional<unsigned> destination={},
             std::vector<std::pair<unsigned,std::string>>* spoken=nullptr,unsigned comparison=0,
             std::function<void(unsigned,const dokodemo::gameplay::RoomConversationSnapshot&)> observe={}) {
        const auto activity=room.activity_snapshot().serial;
        const auto next=room.conversation_snapshot().serial+1;
        if (lesson) OpenMenu();
        const auto confirmations=[&] {
            unsigned hits=0;
            for(const auto& cue:room.requested_effects()) {
                if(cue.bank!=5 || cue.group || cue.sequence!=4 || !cue.scaled) continue;
                Require(cue.volume==128,"Wrong ordinary confirmation volume");
                ++hits;
            }
            return hits;
        };
        Step();
        Step(0x2000);
        Require(!confirmations(),"Circle sounded before room admission");
        unsigned replies=0,messages=0,last_pc=0,editors=0,topic=0;
        bool answered=false,shown=false;
        for (unsigned i=0;i<12000;++i) {
            Step();
            const auto state=room.conversation_snapshot();
            if(observe) observe(i,state);
            if(!i && !sleeping)
                Require(confirmations()==(lesson?0u:1u),"Incorrect confirmation at ordinary contact admission");
            if (state.boundary_pc) {
                std::cerr << "Contact " << next << " boundary " << std::hex << state.boundary_pc
                          << " topic " << state.topic_pc << " child " << state.indirect_topic
                          << " message " << last_pc << std::dec << " frame " << frames << std::endl;
                throw std::runtime_error("Room conversation stopped");
            }
            if (state.serial<next) continue;
            Require(state.serial==next && state.argument==unsigned(lesson),"Contact owner changed");
            // A declined script can select a new topic in this same contact.
            if (state.topic_pc) topic=state.topic_pc;
            if (destination && !shown && state.topic_pc && state.message_revealed &&
                state.message_pc && !state.displayed_lines.empty() && SpeechPanelDrawn(*this)) {
                Require(room.activity_snapshot().inputs.scene==int(*destination),"Conversation moved to another scene");
                shown=true;
            }
            if (state.message_revealed && !state.message.empty() && state.message_pc!=last_pc) {
                ++messages;
                last_pc=state.message_pc;
                if (spoken) spoken->emplace_back(last_pc,state.message);
            }
            if (state.completed) break;
            if (state.word_entry_interactive) {
                ++editors;
                Step(0x8000); Step(); Step(0x8000);
            } else if (state.option_count && !answered) {
                if(comparison && replies==2) {
                    Require(comparison<=2 && state.option_count==2 && state.displayed_options.at(0)=="A" &&
                            state.displayed_options.at(1)=="B","Missing saved comparison choices");
                    if(comparison==2) Key(0x40);
                }
                if (!state.wake_accepted.has_value() && !state.topic_pc && sleeping) {
                    Require(state.option_count==2,"Unexpected wake-up options");
                    ++wake_prompts;
                }
                ++replies;
                answered=true;
                Step(0x2000);
                if(comparison && replies==3)
                    Require(room.conversation_snapshot().chosen_option==int(comparison),"Wrong comparison reply");
            } else if (!state.option_count) answered=false;
        }
        const auto state=room.conversation_snapshot();
        std::cout << "Contact " << next << " topic " << std::hex << topic << " last " << last_pc
                  << std::dec << " messages " << messages << " answers " << replies << " editors " << editors
                  << " completed " << state.completed << " frame " << frames << std::endl;
        Require(state.serial==next && state.completed && !state.running && topic,"Incomplete room conversation");
        Require(lesson ? editors==1 : messages!=0,"Contact did not display the requested content");
        Require(!destination || shown,"No visible dialogue after selecting an away topic");
        Until([&]{
            const auto current=room.activity_snapshot();
            return current.serial>activity && current.started_command.has_value();
        },"Room did not start a new activity after contact");
        std::cout<<"After contact "<<next<<" activity "<<room.activity_snapshot().serial
                 <<" command "<<*room.activity_snapshot().started_command<<std::endl;
        // Some complete multi-clip actions exceed the shorter UI transition limit.
        Until([&]{return room.activity_snapshot().remaining_ticks>3;},"No ambient pause for the next contact",6400);
        return {topic,replies,editors};
    }
};

// Start the same real menu outing twice. The small and large delays catch
// two different activities with Toro clear of the home camera limits.
int CheckRoofConversation(const std::filesystem::path& game,const std::filesystem::path& slot,
                          std::string_view side) {
    using namespace dokodemo::gameplay;
    const auto original=ReadRetailSlot(slot);
    auto saved=DecodeRetailUtilityRequest(original,RetailSaveProfile{});
    Require(saved.profile.ReadProfile().actor==0 && (side=="west" || side=="east"),
            "Expected Toro and a roof side");
    auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const auto day=owners.day_words[0].children.at(0).word&0x0fffffff;
    owners.progress_flags[1].children.at(0).word=0x20000000u|(1u<<12);
    saved.actor=owners.ToActorGraph();
    auto clock=saved.profile.SavedAt();
    clock[1]=clock[2]=0;
    clock[3]=12;
    auto run=std::make_unique<ContinuousRoom>(game,saved,clock);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    Require(run->keyboard->LoadSoftkey(game/"assets/game/title",error),"Missing roof keyboard");
    run->Start(day,day);
    run->OpenMenu();
    run->Key(0x40); run->Key(0x2000);
    run->Until([&]{return run->room.conversation_snapshot().option_count>=2;},"Roof unavailable");
    run->Key(0x2000);
    run->Until([&]{
        const auto a=run->room.activity_snapshot();
        return a.inputs.scene==12 && a.started_command;
    },"Missing first roof activity");
    const bool west=side=="west";
    run->Rest(west?520:1650);
    const auto before=run->room.activity_snapshot();
    const float x=west?-1800.f:1800.f;
    Require(before.wide_view && before.subject_x==x && std::abs(before.camera_x-x)<20.f,
            "Toro did not reach the roof edge before the conversation");
    run->watch_framing=true;
    const auto contact=run->Contact(false,false,12);
    run->watch_framing=false;
    const auto after=run->room.activity_snapshot();
    unsigned zoom=0,wide=0,next_serial=0;
    float control=0;
    for(const auto& frame:run->framing) {
        Require(frame.scene==12,"Left the roof during a conversation");
        if(frame.serial!=before.serial) {
            next_serial=frame.serial;
            break;
        }
        if(frame.wide && !zoom) continue;
        if(!frame.wide) {
            Require(!wide,"Conversation zoom restarted after the wide view");
            ++zoom;
        } else ++wide;
        // Continue through the first wide samples before the next activity.
        Require(frame.actor==x && std::abs(frame.x-x)<20.f,"Roof conversation used the home limit");
        if(wide) control=frame.x;
    }
    Require(zoom>25 && wide && control==x && after.wide_view && next_serial>before.serial &&
            after.serial>=next_serial &&
            contact.answers==(west?1u:2u) && contact.editors==unsigned(west),
            "Missing roof dialogue, editor or return to a new activity");
    run->OpenMenu();
    run->Key(0x40);
    Require(run->room.teaching_snapshot().menu_cursor==2,"Missing home command");
    run->Key(0x2000);
    run->Until([&]{
        const auto a=run->room.activity_snapshot();
        return a.inputs.scene==0 && a.serial>after.serial && a.started_command;
    },"No new home activity after the roof conversation");
    Require(ReadRetailSlot(slot)==original && !std::filesystem::exists(game/"savedata"),
            "Roof conversation changed a save");
    std::cout<<"Roof contact "<<side<<" zoom "<<zoom<<" wide "<<wide<<" x "<<int(control)
             <<" answers "<<contact.answers<<" editors "<<contact.editors<<" home "
             <<*run->room.activity_snapshot().started_command<<std::endl;
    return 0;
}

int CheckRoomInvitation(const std::filesystem::path& game,const std::filesystem::path& slot,
                        bool reply,unsigned option) {
    using namespace dokodemo::gameplay;
    const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{});
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const auto start=saved.profile.SavedAt();
    const auto first=start[3]*60+start[2];
    const auto day=owners.day_words[0].children.at(0).word&0x0fffffffu;
    const auto actor=saved.profile.ReadProfile().actor;
    Require(actor<=4 && first+123<1440 && !std::filesystem::exists(game/"savedata"),
            "An isolated day slot with two hours of daylight is required");
    auto run=std::make_unique<ContinuousRoom>(game,saved,start);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    Require(run->keyboard->LoadSoftkey(game/"assets/game/title",error),"Missing SOFTKEY for room invitation");
    run->Start(day,day);
    run->Until([&]{return run->room.activity_snapshot().remaining_ticks>3;},"No activity before invitation");
    const auto before=run->room.activity_snapshot().serial;
    const auto elapsed=[&](unsigned minutes) {
        run->calendar[3]=(first+minutes)/60;
        run->calendar[2]=(first+minutes)%60;
    };
    unsigned offered=0,hidden=0,returned=0,replies=0,last=0,messages=0;
    const auto step=[&](unsigned buttons=0) {
        run->Step(buttons);
        for(const auto& event:run->room.departure_events()) {
            const std::string_view name=event.name;
            if(name=="room-control-request" || name=="scheduled-room-return")
                std::cout<<name<<" "<<event.values.front().second<<" at "<<run->frames<<std::endl;
            if(name=="scheduled-navigation") {
                for(const auto& [key,value]:event.values)
                    if(std::string_view(key)=="show") ++(value?offered:hidden);
            } else if(name=="scheduled-room-return" || name=="scheduled-room-event") {
                for(const auto& [key,value]:event.values)
                    if(std::string_view(key)=="event") Require(!value,"Expected the ambient event row");
                if(name=="scheduled-room-return") ++returned;
            }
        }
        const auto status=run->room.conversation_snapshot();
        if(status.boundary_pc) throw std::runtime_error("Invitation boundary "+std::to_string(status.boundary_pc));
        if(status.message_revealed && !status.message.empty() && status.message_pc!=last) {
            ++messages; last=status.message_pc;
            std::cout<<"Message "<<std::hex<<last<<std::dec<<" at "<<run->frames<<std::endl;
        }
        return status;
    };
    elapsed(121);
    for(unsigned i=0;i<1800 && !offered;++i) step();
    Require(run->scheduled==1 && offered==1 && !hidden,"Timer stopped before the first room invitation");
    std::cout<<"Actor "<<actor<<" invited after activity "<<before<<" at "<<run->frames<<std::endl;
    elapsed(122);
    for(unsigned i=0;i<80;++i) step();
    Require(!hidden && !returned,"Two-minute invitation timed out early");
    if(reply) step(0x2000);
    else elapsed(123);
    bool answered=false;
    for(unsigned i=0;i<8000 && !returned;++i) {
        const auto status=step();
        if(status.option_count && !answered) {
            Require(reply,"Ignored invitation entered a question");
            if(!replies && option) {
                Require(option<status.option_count,"Missing requested invitation option");
                for(unsigned j=0;j<option;++j) { step(0x40); step(); }
            }
            const auto response=step(0x2000);
            Require(response.chosen_option==int(!replies?option+1:1),"Wrong invitation answer");
            ++replies;
            answered=true;
        } else if(!status.option_count) answered=false;
        if(status.word_entry_interactive) { step(0x8000); step(); step(0x8000); }
    }
    Require(offered==1 && hidden==1 && returned==1 && run->scheduled==1 &&
            (reply?messages>0:!replies),"Invitation did not return through its own handler");
    const auto resumed=[&]{
        const auto state=run->room.activity_snapshot();
        return state.serial>before && state.started_command && state.remaining_ticks>3;
    };
    // Both timed controls can be due after the invitation. ASC162 alone
    // takes over 1400 updates on some actors before ASC168/171 and a new draw.
    for(unsigned i=0;i<6400 && !resumed();++i) {
        step();
        if (run->room.activity_snapshot().boundary_pc) break;
    }
    if(!resumed()) {
        const auto state=run->room.activity_snapshot();
        std::cerr<<"Activity "<<state.serial<<" selected "<<state.selected_command.value_or(0)
                 <<" started "<<state.started_command.value_or(0)<<" pause "<<state.pause_ticks
                 <<" remaining "<<state.remaining_ticks<<" invitations "<<run->scheduled
                 <<" waiting "<<state.waiting_control.value_or(0)<<" boundary "<<std::hex<<state.boundary_pc<<std::dec
                 <<" intro "<<run->room.introduction_finished()<<std::endl;
        throw std::runtime_error("Activity did not resume after invitation");
    }
    std::cout<<"Reply "<<reply<<" messages "<<messages<<" answers "<<replies
             <<" next activity "<<*run->room.activity_snapshot().started_command<<std::endl;
    run->Contact(true);
    run->Save();
    const auto check=DecodeRetailUtilityRequest(ReadRetailSlot(game/"savedata"/"UCJS10002000"),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(check.actor);
    Require(check.profile.SavedAt()==run->calendar && run->scheduled==1 &&
            after.contact_count.children.at(0).word==owners.contact_count.children.at(0).word+reply,
            "Expired invitation counted as a conversation or accepted invitation was lost");
    std::cout<<"Invitation, lesson cancellation and saved contact count verified"<<std::endl;
    return 0;
}

int CheckSecondDiary(const std::filesystem::path& game,const std::filesystem::path& slot) {
    using namespace dokodemo::gameplay;
    const auto request=ReadRetailSlot(slot);
    const auto stored=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    const auto owners=RoomSaveOwners::FromActorGraph(stored.actor);
    const auto actor=stored.profile.ReadProfile().actor;
    const auto& saved=owners.diary_staging.children.at(0).children;
    const auto& flags=owners.used_diaries.children.at(0).children;
    Require(actor<5 && saved.size()==7 && saved[1].word>>28==2 && saved[2].word>>28==6 &&
            !saved[2].text.empty() && flags.size()==5 && stored.profile.MainDiaryCount()==2,
            "The calendar entry did not reach both the script and resident diary");
    const unsigned id=saved[1].word&0x0fffffffu;
    Require(id<140 && id!=12 && (flags.at(id/28).word&(1u<<(id%28))) &&
            (flags.at(0).word&(1u<<12)),"Missing the first or second diary flag");
    auto calendar=stored.profile.SavedAt();
    Require(calendar[3]<19,"The second-day slot must predate the reveal");
    calendar[3]=19;
    calendar[2]=0;
    ResumeDayRoom run(game,stored,calendar);
    run.Start(2,2);
    run.OpenSection(2,12);
    const auto current=run.room.notebook_snapshot();
    Require(current.list_ready && current.detail && current.count==2 && current.selection==1 &&
            current.row==1 && current.archive_photo==int(id) && current.written==saved[2].text,
            "The diary did not reopen on the saved script entry");
    const auto pixels=Visible(run.frame,((run.frames-1)%2)*surface);
    run.Key(0x80);
    run.Until([&]{
        const auto first=run.room.notebook_snapshot();
        return first.list_ready && first.detail && first.selection==0 && first.row==0 &&
               first.archive_photo==12 && !first.written.empty();
    },"The previous page no longer belongs to the first day");
    Require(Visible(run.frame,((run.frames-1)%2)*surface).hash!=pixels.hash,
            "The page turned without updating the frame");
    run.Key(0x20);
    run.Until([&]{
        const auto next=run.room.notebook_snapshot();
        return next.list_ready && next.detail && next.selection==1 && next.written==current.written &&
               next.archive_photo==current.archive_photo;
    },"Could not return to the second day");
    const auto before=run.room.activity_snapshot().serial;
    run.CloseSection();
    run.Until([&]{
        const auto next=run.room.activity_snapshot();
        return next.serial>before && next.started_command.has_value();
    },"The room did not resume after diary inspection");
    Require(!run.saves && !std::filesystem::exists(game/"savedata") && ReadRetailSlot(slot)==request,
            "Opening the second page changed storage");
    std::cout<<"Evening diary actor "<<actor<<" row 1 descriptor "<<id
             <<" bytes "<<current.written.size()<<" pages 2 turns 2 resumed 1 writes 0\n";
    return 0;
}

// Compare the ring stored by the resident script. The digest covers the write
// cursor and all 100 words, including unused entries.
unsigned ReportSessionHistory(const dokodemo::gameplay::RoomSaveOwners& state, unsigned actor, const char* phase) {
    const auto& ring=state.fallback_history.children.at(0);
    const auto cursor=(ring.word>>14)&0x3fffu;
    Require(cursor<100 && ring.word==(0x90000064u|(cursor<<14)) && ring.children.size()==100,
            "Unexpected resident history size or cursor");
    std::vector<unsigned> topics;
    for(const auto& item:ring.children) {
        if(!item.word) continue;
        Require(item.word>>28==7 && std::find(topics.begin(),topics.end(),item.word)==topics.end(),
                "Repeated or invalid resident topic in the save");
        topics.push_back(item.word);
    }
    const auto bytes=EncodeKscSaveGraph(ring);
    Require(bytes.size()==404,"Incomplete conversation history");
    std::cout<<"Conversation history "<<phase<<" actor "<<actor<<" topics "<<topics.size()
             <<" cursor "<<cursor<<" digest "<<dokodemo::core::sha256_hex(bytes.data(),bytes.size())<<std::endl;
    return cursor;
}

int CheckRoomSequence(const std::filesystem::path& game,const std::filesystem::path& slot,
                      unsigned attempts,int override_count,int elapsed,bool next_day,bool live_day,bool sustained=false) {
    using namespace dokodemo::gameplay;
    const auto request=ReadRetailSlot(slot);
    auto saved=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    const auto actor=saved.profile.ReadProfile().actor;
    Require(actor<=4 && attempts && (attempts<=30 || (sustained && attempts==180)) && elapsed>=0 && elapsed<240 &&
            override_count>=-1 && (!next_day || override_count<0),"Invalid sequence");
    Require(!std::filesystem::exists(game/"savedata"),"Expected a dedicated test installation");
    auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    auto& word=owners.contact_count.children.at(0).word;
    unsigned input_cursor=0;
    if(sustained) {
        const unsigned prior=(actor?2u:1u)+(attempts==1?180u:0u);
        Require((attempts==180 || attempts==1) && override_count<0 && elapsed==int(attempts) &&
                !next_day && !live_day && word==0x20000000u+prior,"Unexpected sustained session input");
        input_cursor=ReportSessionHistory(owners,actor,"input");
    }
    if (override_count>=0) {
        Require(actor==1 && word>>28==2 && override_count<=100,"Invalid Robo contact fixture");
        word=0x20000000u|unsigned(override_count);
        saved.actor=owners.ToActorGraph();
    }
    constexpr unsigned mask=0x0fffffffu;
    const auto day=owners.day_words[0].children.at(0).word&mask;
    const auto midnight=owners.day_words[1].children.at(0).word+1440u*next_day;
    auto clock=saved.profile.SavedAt();
    if (next_day) {
        if (++clock[4]>unsigned(ProfileMonthDays(clock[6],clock[5]))) {
            clock[4]=1;
            if (++clock[5]>12) { clock[5]=1; ++clock[6]; }
        }
    }
    std::cout<<"Actor "<<actor<<" day "<<day<<" contacts "<<(word&0x0fffffffu)<<" hour "<<clock[3]
             <<" minute "<<clock[2]<<std::endl;
    auto starting=clock;
    if (live_day) {
        starting=saved.profile.SavedAt();
        starting[3]=23;
        starting[2]=59;
        clock[3]=clock[2]=0;
    }
    auto run=std::make_unique<ContinuousRoom>(game,saved,starting);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    Require(run->keyboard->LoadSoftkey(game/"assets/game/title",error),"Missing SOFTKEY for conversation test");
    run->Start(day,day+(next_day && !live_day));
    run->Until([&]{return run->room.activity_snapshot().remaining_ticks>3;},"Missing first ambient pause");
    if (live_day) {
        const auto activity=run->room.activity_snapshot().serial;
        run->calendar=clock;
        run->Until([&]{
            const auto state=run->room.activity_snapshot();
            return run->clears && state.serial>activity && state.started_command && state.remaining_ticks>3;
        },"Room did not start a new activity after midnight");
        Require(run->clears==1 && run->restored==1,"Calendar transition repeated on a live day change");
        std::cout << "Live 23:59 to 00:00 activity " << *run->room.activity_snapshot().started_command << std::endl;
    }
    const unsigned start=clock[3]*60+clock[2];
    const auto& timer=owners.message_counter.children.at(0).children;
    unsigned diary_count=next_day ? 0u : (timer.at(0).word&mask);
    unsigned since=next_day ? midnight+start : timer.at(3).word;
    Require(timer.at(1).word==0x2000000a && timer.at(2).word==0x2000000a && since>>28==3,
            "Expected the ten-contact diary timer");
    unsigned resets=0;
    for (unsigned i=0;i<attempts;++i) {
        const auto minute=start+(i+1)*elapsed/attempts;
        Require(minute<1440,"Unexpected calendar rollover");
        run->calendar[3]=minute/60;
        run->calendar[2]=minute%60;
        const auto initial=run->room.conversation_snapshot().serial;
        if (elapsed) {
            const auto prior=run->room.activity_snapshot();
            const auto ready=[&] {
                const auto state=run->room.activity_snapshot();
                return state.serial>prior.serial && state.remaining_ticks>3;
            };
            if(!sustained) {
                run->Rest(prior.remaining_ticks+1);
                run->Until(ready,"Timer stopped the room");
            } else {
                // Use the same budget as the two timed controls after an
                // invitation. Record what still owns the old 1800-frame limit.
                const auto skip=prior.remaining_ticks+1;
                unsigned ticks=0;
                for(;ticks<skip+6400 && (ticks<skip || !ready());++ticks) {
                    run->Step();
                    const auto state=run->room.activity_snapshot();
                    const auto speech=run->room.conversation_snapshot();
                    for(const auto& event:run->room.departure_events()) {
                        const std::string_view name=event.name;
                        if(name=="room-control-request" || name=="scheduled-navigation")
                            std::cout<<"Timed "<<name<<" minute "<<minute<<" step "<<ticks+1
                                     <<" value "<<event.values.front().second<<std::endl;
                    }
                    if(state.boundary_pc || speech.boundary_pc || (ticks+1==skip+1800 && !ready())) {
                        std::cout<<"Timed pause minute "<<minute<<" activity "<<prior.serial<<" current "<<state.serial
                                 <<" waiting "<<state.waiting_control.value_or(0)
                                 <<" selected "<<state.selected_command.value_or(0)
                                 <<" started "<<state.started_command.value_or(0)
                                 <<" released "<<state.actor_wait_released<<" remaining "<<state.remaining_ticks
                                 <<" conversation "<<speech.serial<<" active "<<speech.running
                                 <<" topic "<<speech.topic_pc<<" boundary "<<state.boundary_pc
                                 <<" script "<<speech.boundary_pc<<std::endl;
                        Require(!state.boundary_pc && !speech.boundary_pc,"Room timer reached an unsupported action");
                    }
                }
                Require(ready(),"No fresh activity and pause after the timed controls");
                if(ticks>skip+1800)
                    std::cout<<"Timed resume minute "<<minute<<" frames "<<ticks-skip<<" activity "
                             <<run->room.activity_snapshot().serial<<std::endl;
            }
        }
        if(attempts==30 || sustained) {
            const auto state=run->room.activity_snapshot();
            Require(state.remaining_ticks>3,"No pause before contact");
            // 13563 also starts the pause when no activity matches.
            if(state.selected_command)
                Require(state.eligible_rows && state.selected_row && state.started_command==state.selected_command &&
                        state.actor_wait_released,"Activity was not ready before contact");
            else
                Require(!state.eligible_rows && !state.selected_row && !state.started_command &&
                        !state.actor_wait_released,"Missing command after a non-empty selection");
            const auto prior=run->room.conversation_snapshot();
            if(prior.serial!=initial) {
                Require(prior.serial==initial+1 && prior.argument==4 && prior.completed && !prior.running &&
                        state.inputs.scene==0,"Unexpected conversation before player input");
                std::cout<<"Automatic return "<<prior.serial<<" before input "<<i+1<<std::endl;
            }
            std::cout<<"Play minute "<<minute<<" scene "<<state.inputs.scene<<" activity "<<state.serial
                     <<" command "<<(state.selected_command?std::to_string(*state.selected_command):"none")
                     <<" request "<<prior.serial+1<<std::endl;
        }
        run->Contact();
        // The script's ten-minute deadline falls to eight at 11 contacts
        // and to seven from 12 on. Earlier contacts never trigger this timer.
        ++diary_count;
        const unsigned delay=diary_count==10 ? 10 : diary_count==11 ? 8 : 7;
        if (diary_count>=10 && midnight+minute>=since+delay) {
            diary_count=0;
            since=midnight+minute;
            ++resets;
        }
    }
    run->Contact(true);
    run->Save();
    const auto written=ReadRetailSlot(game/"savedata"/"UCJS10002000");
    const auto stored=DecodeRetailUtilityRequest(written,RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(stored.actor);
    if(sustained) {
        const auto cursor=ReportSessionHistory(after,actor,"output");
        if(attempts==1) {
            const auto writes=(cursor+100-input_cursor)%100;
            const auto& old=owners.fallback_history.children.at(0).children;
            const auto& current=after.fallback_history.children.at(0).children;
            for(unsigned i=0;i<100;++i) {
                const auto index=(input_cursor+i)%100;
                if(i<writes)
                    Require(current[index].word && old[index].word!=current[index].word,
                            "Missing a newly selected procedure in the cold session");
                else
                    Require(old[index].word==current[index].word,"Cold load lost the preceding history");
            }
            std::cout<<"Cold session actor "<<actor<<" changed "<<writes<<" retained "<<100-writes<<std::endl;
        }
    }
    const auto total=after.contact_count.children.at(0).word;
    const auto& saved_timer=after.message_counter.children.at(0).children;
    if(next_day && attempts==10 && elapsed==10) {
        const auto row=EncodeKscSaveGraph(after.diary_staging.children.at(0));
        Require(resets==1 && stored.profile.MainDiaryCount()==2 &&
                run->calendar_diaries.size()==1 && run->calendar_diaries.front()==row &&
                after.diary_staging.children.at(0).children.at(1).word>>28==2,
                "The contact timer did not stage a unique second-day entry");
        std::cout<<"Timed diary actor "<<actor<<" day 2 contacts 10 elapsed 10 rows 2 staged 1\n";
    }
    std::cout<<"After save day "<<(after.day_words[0].children.at(0).word&mask)<<" contacts "<<(total&mask)
             <<" diary "<<(saved_timer.at(0).word&mask)<<" expected "<<diary_count
             <<" resets "<<resets<<std::endl;
    Require(stored.profile.ReadProfile().actor==actor && stored.profile.SavedAt()==run->calendar &&
            after.day_words[0].children.at(0).word==0x20000000u+day+next_day &&
            after.day_words[1].children.at(0).word==midnight,"System saved a different room or clock");
    Require(total==word+attempts && saved_timer.at(0).word==0x20000000u+diary_count &&
            saved_timer.at(3).word==since,"Cumulative contacts, cancelled lesson or diary timer changed");
    for (auto member:{&RoomSaveOwners::home_counter,&RoomSaveOwners::outing_counter}) {
        const auto count=(owners.*member).children.at(0).children.at(0).word;
        if ((count&mask)+attempts<20)
            Require((after.*member).children.at(0).children.at(0).word==count+attempts,
                    "Premature reset of a separate twenty-contact timer");
    }
    if (actor!=0) {
        const auto& before=owners.dictionary.children.at(0).children.at(163).children.at(0).children;
        const auto& current=after.dictionary.children.at(0).children.at(163).children.at(0).children;
        for (auto index:{1,2})
            Require(!before.at(index).text.empty() && current.at(index).text==before.at(index).text,
                    "Missing learned word after conversations and System save");
    }
    Require(ReadRetailSlot(slot)==request,"The source slot changed");
    return 0;
}
