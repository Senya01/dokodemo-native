void PrepareExtendedStayFixture(dokodemo::gameplay::RetailUtilityContents& saved) {
    using namespace dokodemo::gameplay;
    auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    owners.contact_count.children.at(0).word=0x20000000u|581u;
    auto& table=owners.dictionary.children.at(0).children;
    for (auto& reference : table) {
        auto& flags=reference.children.at(0).children.at(0).word;
        if ((flags>>28)==2) flags&=~0x20u;
    }
    constexpr unsigned count=100;
    const auto& first_lesson=table.at(163);
    const auto lesson=first_lesson.children.at(0).children.at(1).text.empty()?table.at(1):first_lesson;
    for (unsigned i=0;i<count;++i) {
        auto row=lesson;
        auto& fields=row.children.at(0).children;
        fields[0].word=0x20000020;
        if (i) fields[1].text+=std::to_string(i);
        table.at(163+i)=std::move(row);
    }
    saved.actor=owners.ToActorGraph();

    const auto clock=saved.profile.SavedAt();
    Require(clock[4]>14,"Need a controlled adoption date earlier in the fixture month");
    auto profile=saved.profile.ReadProfile();
    profile.adopted_at=clock;
    profile.adopted_at[4]-=14;
    saved.profile.Adopt(profile);
    auto request=BuildRetailUtilityRequest(saved.profile,saved.actor);
    // 3A314 considers a row occupied when its illustration differs from -1.
    // Keep one real diary row from the input and provide three occupied rows.
    constexpr unsigned diary_base=0x114, row_size=0xdc;
    Require(saved.profile.MainDiaryCount()==1,"Expected a single real diary row in the input");
    for (unsigned row=1;row<=3;++row)
        std::copy_n(request.begin()+diary_base,row_size,request.begin()+diary_base+row_size*row);
    const auto extended=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    Require(extended.profile.MainDiaryCount()==4,"Extended fixture diary bank projection failed");
    saved=extended;
}

// Count only displays after the script has actually closed the room and
// finished its save. A direct jump to the title used to pass these tests.
// Hash the visible part only. The five references come from an independent
// linear GIM reader run against the corresponding CG archive members.
void CheckEndCardImage(const std::vector<std::uint8_t>& frame, std::size_t offset, unsigned actor) {
    constexpr std::string_view expected[]{
        "c7a6ccd7bbe29dc3e5aac08e1282c3910f5037b66804dffa25b430ff8a94d73e",
        "67d075bd6877f4c38d8bbfc28d67d4440af21cbf0f6f5047cf0bf775efc8f7ae",
        "c4a337f6b1011b3ac4aab5dea6737d88276bec32746555353bae03cb8240242a",
        "4ad1c726ab3218da274821cf5b93f02bf459e66dcc2b82ab4f57e4d13ae5a6d2",
        "190c41a956dde7b0b70b54a39f42c3584476e462374152549495efeacb8d026e",
    };
    std::vector<std::uint8_t> image(480*272*4);
    for(unsigned y=0;y<272;++y)
        std::copy_n(frame.data()+offset+512*y*4,480*4,image.data()+480*y*4);
    Require(actor<std::size(expected) &&
            dokodemo::core::sha256_hex(image.data(),image.size())==expected[actor],
            "Unexpected companion or pixels on the extended ending screen");
}

struct EndCardPlayback {
    unsigned tick=0, events=0;
    unsigned Buttons() const {
        // Hold Circle across reveal, release, try Cross, then confirm anew.
        const auto frame=tick+1;
        if(frame<=48 || frame==52) return 0x2000;
        return frame==50 ? 0x4000 : 0;
    }
    void Inspect(const ResumeDayRoom& run, unsigned actor) {
        ++tick;
        const auto& room=run.room;
        const auto& fx=room.requested_effects();
        const auto cue=tick==1?13u:tick==52?14u:0u;
        Require(!room.music_requested() && !room.fade_scene_music() && !room.new_scene_music(),
                "Room music interrupted the extended ending");
        Require(fx.size()==(cue?1u:0u) && (!cue || (fx[0].bank==5 && fx[0].group==0 &&
                fx[0].sequence==cue && fx[0].volume==128 && !fx[0].scaled)), "Wrong ENDCG cue");
        const auto& log=room.departure_events();
        constexpr std::string_view names[]{"endcard-open","endcard-ready","endcard-accept","endcard-complete"};
        constexpr unsigned at[]{1,36,52,87};
        const bool milestone=events<std::size(at) && tick==at[events];
        Require(log.size()==(milestone?1u:0u),"Unexpected room activity during ENDCG");
        if(milestone) {
            Require(log[0].name==names[events] && unsigned(log[0].values.at(0).second)==(events?tick:actor),
                    "Unexpected illustrated ending event");
            ++events;
        }
        const auto off=((run.frames-1)%2)*surface;
        if(tick==36 || tick==48 || tick==50 || tick==51) CheckEndCardImage(run.frame,off,actor);
        if(tick==87) Require(Visible(run.frame,off).visible==0,"Ending card was still visible at return");
        Require(room.return_to_title_requested()==(tick==87),"Unexpected illustration handoff time");
    }

    void Complete(unsigned actor) const {
        Require(tick==87 && events==4,"Missing illustrated ending");
        std::cout<<"Endcard actor "<<actor<<" cues 13 14 reveal 36 held 48 cross 50 confirm 52 closed 87 "
                   "images 4 title 1\n";
    }
};

struct StaffPlayback {
    unsigned ticks=0, fades=0, starts=0, screen_checks=0;
    unsigned fade_frame=0, fade_lead=0;
    bool closed=false, saved=false, started=false, finished=false;
    void Inspect(const ResumeDayRoom& run, unsigned mode=0) {
        const auto& room=run.room;
        for(const auto& evt:room.departure_events()) {
            const std::string_view name=evt.name;
            if(name=="farewell-cover-closed") {
                Require(!closed,"Repeated farewell cover");
                closed=true;
            } else if(name=="scheduled-farewell-complete") {
                Require(closed && !saved,"Unexpected farewell completion");
                saved=true;
            } else if(name=="staff-start") {
                Require(saved && !started && evt.values.at(0).second==4 && room.music_requested(),
                        "Credits started outside the farewell handoff");
                started=true;
            } else if(name=="staff-complete") {
                Require(started && !finished && ticks==6725 && evt.values.at(0).second==6726 &&
                        evt.values.at(1).second==165 && evt.values.at(2).second==6597 &&
                        (mode || room.return_to_title_requested()),"Staff roll did not finish on the closing wipe");
                if(mode==2) Require(!room.return_to_title_requested(),"Title skipped the extended ending illustration");
                if(mode==1) Require(!room.return_to_title_requested(),"Title interrupted the ongoing extended stay");
                finished=true;
            }
        }
        if(room.fade_scene_music()) {
            Require(!fades && !started,"Repeated or late music fade");
            ++fades;
            fade_frame=run.frames;
        }
        if(!closed) return;
        if(room.new_scene_music()==4) {
            Require(started && room.music_requested() && fades==1 && !starts,"Ending music did not follow one fade");
            fade_lead=run.frames-fade_frame;
            if(fade_lead<32) throw std::runtime_error("Closing song replaced a live fade after "+
                                                     std::to_string(fade_lead)+" updates");
            ++starts;
        } else Require(!room.music_requested(),"Unexpected music during the credits");
        if(!starts) return;
        ++ticks;
        if(ticks==18 || ticks==800 || ticks==1900 || ticks==3400 || ticks==4600 || ticks==6690) {
            const auto off=((run.frames-1)%2)*surface;
            unsigned light=0;
            for(unsigned y=0;y<272;++y) for(unsigned x=0;x<480;++x)
                if(run.frame[off+(y*512+x)*4]>32) ++light;
            Require(light>16 && light<30000,"No visible credit glyphs");
            ++screen_checks;
        }
    }

    void Complete(unsigned who,unsigned mode) const {
        Require(closed && saved && started && finished && fades==1 && starts==1 && ticks==6726 && screen_checks==6,
                "The title returned before the staff roll");
        std::cout<<"Staff actor "<<who<<" mode "<<mode<<" music 4 rows 166 ticks 6690 samples "
                 <<screen_checks<<" last 165 hold 6597 wipe 36 title "<<int(mode==0)
                 <<" fade_lead "<<fade_lead<<"\n";
    }
};

void AdvanceTestDate(ResumeDayRoom::Calendar& calendar);

enum class StayBranch { ordinary, extend, extend_and_save, earned_and_save };

int CheckFinalDaySlot(const std::filesystem::path& install, const std::filesystem::path& source,
                      StayBranch branch=StayBranch::ordinary,ending_program::Visits* visits=nullptr) {
    const bool extended=branch!=StayBranch::ordinary;
    using namespace dokodemo::gameplay;
    const auto slot=install/"savedata"/"UCJS10002000";
    Require(!std::filesystem::equivalent(slot,source),
            "Install must contain a private copy of the penultimate slot");
    const auto original=ReadRetailSlot(source);
    Require(ReadRetailSlot(slot)==original,"Private slot does not match the fixture");
    auto saved=DecodeRetailUtilityRequest(original,RetailSaveProfile{});
    const auto species=saved.profile.ReadProfile().actor;
    const bool robo=species==1, named=species>=2;
    struct FarewellScene {
        unsigned first, last, alternate_last, choices, game75, game46;
    };
    constexpr FarewellScene named_scenes[]{
        {0x605de,0x60851,0x6082b,1,0x67779,0x67128},
        {0x63fbc,0x6459e,0x6458a,1,0x6b94e,0x6b2ff},
        {0x62f96,0x63250,0x63225,0,0x6b761,0x6b110},
    };
    const auto scene=named?named_scenes[species-2]:FarewellScene{0x5b447,0x5b6a8,0,2,0x6b896,0x6b247};
    const auto original_owners=RoomSaveOwners::FromActorGraph(saved.actor);
    Require(original_owners.day_words[0].children.at(0).word==0x2000000d &&
            original_owners.progression_words[0].children.at(0).word==0x2000000e &&
            (original_owners.progress_flags[0].children.at(0).word&7)==3,
            "Expected a completed 13th-day slot");
    if (extended && branch!=StayBranch::earned_and_save) PrepareExtendedStayFixture(saved);
    auto calendar=saved.profile.SavedAt();
    Require(calendar[4]<28,"Use a fixture with the following day in the same month");
    if (!extended && species==2) {
        // Usagi's last ambient pause expires under Teach. The closed menu
        // posts the choice only after the daily check has removed the actor.
        ResumeDayRoom live(install,saved,calendar);
        live.Start(13,13);
        live.OpenMenu();
        live.Until([&]{return live.room.activity_snapshot().remaining_ticks==1;},
                   "Missing last pause update under the menu");
        AdvanceTestDate(live.calendar);
        AdvanceTestDate(live.calendar);
        live.Step(0x2000);
        live.Rest(10);
        const auto choice=live.room.teaching_snapshot();
        Require(!choice.menu_open && choice.menu_result==0 && !live.clears,
                "Teach did not close before the expired stay was registered");
        live.Rest(4);
        Require(live.clears==1 && !live.scheduled && live.room.room_controller_free() &&
                !live.room.teaching_snapshot().word_open && !live.room.conversation_snapshot().running,
                "Expired stay left the room waiting for a teaching callback");
        live.OpenMenu();
        live.Key(0x10);
        Require(live.room.teaching_snapshot().menu_cursor==3 && !live.saves,
                "Restricted System menu unavailable after the interrupted lesson");
    }
    ++calendar[4];
    calendar[3]=14;
    calendar[2]=53;
    ResumeDayRoom run(install,saved,calendar);
    if(visits) visits->Start(run.room,extended?ending_program::Visits::extension:ending_program::Visits::departure);
    const std::array<std::string_view,4> sequence{
        "farewell-cover-closed","farewell-save-written",
        "farewell-save-acknowledged","scheduled-farewell-complete"};
    unsigned buttons=0, choices=0, effects=0, effects_finished=0, stage=0;
    bool first_message=false, last_message=false, farewell_pose=false, departure_pose=false;
    bool invitation=false, last_day_cleared=false;
    unsigned restrictions=0;
    unsigned return_day=0, extended_limit=0;
    std::vector<std::uint8_t> staged_diary;
    StaffPlayback credits;
    for (unsigned update=0;update<(named?14000u:4800u)+6800u && !credits.finished && !run.room.return_to_title_requested();++update) {
        run.Step(buttons);
        credits.Inspect(run,extended?1:0);
        buttons=0;
        if (robo || named) {
            const auto talk=run.room.conversation_snapshot();
            first_message |= talk.message_pc==scene.first && talk.message_revealed;
            last_message |= (talk.message_pc==scene.last || (scene.alternate_last && talk.message_pc==scene.alternate_last))
                            && talk.message_revealed;
        }
        for (const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            if (name=="scheduled-room-event") {
                Require(event.values.at(0).second==3 && event.values.at(1).second==14,
                        "Expected the farewell event on day 14");
            } else if (name=="scheduled-menu-restriction") {
                Require(event.values.at(0).second==3 && !event.values.at(2).second,
                        "Unexpected menu mode change in the day 14 scene");
                std::cout<<"Departure menu write event "<<event.values.at(0).second
                         <<" stage "<<stage<<" old "<<event.values.at(1).second
                         <<" new "<<event.values.at(2).second<<std::endl;
                ++restrictions;
            } else if (name=="scheduled-room-choice") {
                Require(event.values.at(0).second==2,"Expected two source replies");
                ++choices;
                buttons=0x2000;
            } else if (name=="scheduled-actor-command") {
                const auto command=event.values.at(0).second;
                farewell_pose |= command==283;
                departure_pose |= command==284;
                if (command==48 && !invitation) {
                    run.calendar[2]=59;
                    invitation=true;
                }
            } else if (name=="room-motion-effect") {
                Require(event.values.at(0).second==9,"Unexpected motion effect");
                ++effects;
            } else if (name=="room-motion-effect-finished") {
                Require(event.values.at(0).second==9,"Unexpected motion effect completion");
                ++effects_finished;
            } else if (name=="scheduled-stay-written") {
                const auto last=event.values.at(0).second, next=event.values.at(1).second;
                last_day_cleared |= last==0;
                if (next>=3 && next<=10) return_day=unsigned(next);
                if (last>14) extended_limit=unsigned(last);
            } else if (name=="farewell-diary-staged") {
                Require(staged_diary.empty(),"Repeated farewell diary staging");
                const auto& row=event.text.at(0);
                staged_diary.assign(row.begin(),row.end());
            } else if (std::find(sequence.begin(),sequence.end(),name)!=sequence.end()) {
                Require(stage<sequence.size() && name==sequence[stage],"Farewell host actions out of order");
                ++stage;
                std::cout<<name<<" at update "<<update<<'\n';
                if (stage==1) {
                    Require(event.values.at(2).second==int(extended),"Unexpected GAME75 mode");
                    Require(ReadRetailSlot(slot)==original,"Save changed before the closing transition");
                    Require(Visible(run.frame,((run.frames-1)%2)*surface).visible==0,
                            "Closing transition did not cover the room");
                }
                if ((robo || named) && stage<3)
                    Require(event.values.at(1).second==int(stage==1?scene.game75:scene.game46),
                            "Unexpected GAME75 or GAME46 call site");
            }
        }
    }
    std::cout<<"Farewell choices "<<choices<<", effects "<<effects<<"/"<<effects_finished
             <<", stages "<<stage<<", first/last messages "<<first_message<<"/"<<last_message
             <<", poses "<<farewell_pose<<"/"<<departure_pose<<std::endl;
    Require(run.previous==13 && run.day==14 && run.scheduled==1 && run.restored==1 &&
            ((robo || named) ? choices==scene.choices && first_message && last_message && farewell_pose && departure_pose :
                                choices==7 && effects==2 && effects_finished==2) &&
            (extended ? extended_limit==24 && !last_day_cleared && !return_day && staged_diary.empty() :
                        last_day_cleared && return_day && !staged_diary.empty()) &&
            stage==sequence.size() && credits.finished && run.room.return_to_title_requested()!=extended,
            "The farewell scene did not finish");
    std::cout<<"Departure menu actor "<<species<<" event 3 mode "<<int(extended)
             <<" restrictions "<<restrictions<<std::endl;
    credits.Complete(species,extended?1:0);
    const auto request=ReadRetailSlot(slot);
    Require(request!=original && ReadRetailSlot(source)==original,"Incorrect save replacement");
    const auto finished=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    const auto owners=RoomSaveOwners::FromActorGraph(finished.actor);
    Require(finished.profile.FarewellFlag()==1,"GAME75 flag absent in the GAME46 save");
    if (extended) {
        Require(finished.profile.SavedAt()==run.calendar && finished.profile.MainDiaryCount()==4 &&
                owners.day_words[0].children.at(0).word==0x2000000e &&
                (owners.progress_flags[0].children.at(0).word&7)==7 &&
                owners.progression_words[0].children.at(0).word==(0x20000000|extended_limit) &&
                owners.progression_words[1].children.at(0).word==original_owners.progression_words[1].children.at(0).word &&
                SelectLoadedBootRoute(finished.profile,run.calendar)==LoadedBootRoute::resume_15,
                "Extended slot did not preserve the new limit and room continuation");
        const auto old_clears=run.clears;
        constexpr unsigned answers[]{4,2,6,1,2};
        int bank=-1;
        unsigned reentered=0, starts=0, reply=0, accepted=0, scheduled=0, diaries=0, callbacks=0;
        bool deadline=false;
        std::vector<std::uint8_t> live_diary;
        for (unsigned tick=0;tick<(species>=2?8500u:3300u);++tick) {
            run.Step(reply);
            reply=0;
            for(const auto& evt:run.room.departure_events()) {
                const std::string_view name=evt.name;
                Require(name!="staff-start" && name!="endcard-open" && name!="farewell-cover-closed",
                        "The extension repeated a departure");
                if(name=="extension-resumed") {
                    Require(!tick && !reentered && unsigned(evt.values.at(0).second)==species,
                            "Incorrect day 14 continuation");
                    bank=evt.values.at(1).second;
                    Require(bank>=9 && bank<=13 && run.room.new_scene_music()==bank,
                            "The extended stay did not preload an afternoon bank");
                    ++reentered;
                } else if(name=="scheduled-room-event") {
                    Require(evt.values.at(0).second==6 && evt.values.at(1).second==14,
                            "Wrong live extended event");
                    ++scheduled;
                } else if(name=="scheduled-actor-command" && evt.values.at(0).second==85 && !deadline) {
                    // Event 3 already advanced the clock from 14:53 to 14:59.
                    Require(run.calendar[3]==14 && run.calendar[2]==59,"Unexpected extension start time");
                    ++run.calendar[3];
                    run.calendar[2]=5;
                    deadline=true;
                } else if(name=="scheduled-room-choice") {
                    const auto count=evt.values.at(0).second;
                    Require(count==2 || (species==2 && count==4),"Unexpected extension answer menu");
                    ++accepted;
                    reply=0x2000;
                } else if(name=="return-diary-staged") {
                    Require(!evt.text.at(0).empty(),"Empty return diary");
                    live_diary.assign(evt.text.at(0).begin(),evt.text.at(0).end());
                    ++diaries;
                } else if(name=="scheduled-room-return") {
                    Require(evt.values.at(0).second==6 && evt.values.at(1).second==14,
                            "Wrong extension callback returned");
                    ++callbacks;
                }
            }
            if(run.room.music_requested()) ++starts;
            Require(!run.room.return_to_title_requested() && !run.room.fade_scene_music(),
                    "Extension returned to the title");
            if(callbacks && run.room.activity_snapshot().started_command) break;
        }
        const auto activity=run.room.activity_snapshot();
        std::cout<<"Live stay events "<<scheduled<<" answers "<<accepted<<" callbacks "<<callbacks
                 <<" diaries "<<diaries<<" music "<<starts<<" activity "<<activity.started_command.value_or(0)<<'\n';
        Require(reentered==1 && starts==1 && run.day==14 && run.previous==14 && run.clears==old_clears &&
                run.restored==2 && run.scheduled==2 && scheduled==1 && accepted==answers[species] &&
                callbacks==1 && diaries==1 && run.room.introduction_finished() &&
                activity.inputs.scene==0 && activity.started_command,
                "The extended room was not active on the same day");
        run.OpenMenu();
        run.Key(0x4000);
        run.Until([&]{return !run.room.teaching_snapshot().menu_open &&
            run.room.activity_snapshot().serial>activity.serial &&
            run.room.activity_snapshot().started_command.has_value();},"No room activity after extension menu");
        Require(ReadRetailSlot(slot)==request && run.saves==0,"Extension rewrote the day 14 save");
        std::cout<<"Extended actor "<<species<<" day 14 limit 24 restores 2 event 6 answers "<<accepted
                 <<" diary 1 bank "<<bank<<" start "<<*activity.started_command<<" menu 1 return "
                 <<*run.room.activity_snapshot().started_command<<" title 0\n";
        if (branch==StayBranch::extend_and_save || branch==StayBranch::earned_and_save) {
            // Keep the unplayed copy for a separate, cold entry to event 6.
            namespace fs=std::filesystem;
            const auto cold=install/"cold-extension";
            Require(fs::create_directory(cold) && fs::create_directory(cold/"savedata"),
                    "Expected a new cold extension directory");
            fs::copy(install/"assets",cold/"assets",
                     fs::copy_options::recursive | fs::copy_options::create_hard_links);
            const auto prior=cold/"savedata"/"UCJS10002000";
            fs::copy(slot,prior,fs::copy_options::recursive);
            Require(ReadRetailSlot(prior)==request,"Cold extension did not copy the pending scene");

            run.Save();
            const auto manual=ReadRetailSlot(slot);
            const auto resumed=DecodeRetailUtilityRequest(manual,RetailSaveProfile{});
            const auto result=RoomSaveOwners::FromActorGraph(resumed.actor);
            const auto& diary=result.diary_staging.children.at(0);
            Require(run.saves==1 && manual!=request && resumed.profile.SavedAt()==run.calendar &&
                    (result.progress_flags[0].children.at(0).word&15)==15 &&
                    result.progression_words[0].children.at(0).word==0x20000018 &&
                    diary.children.at(1).word==0x20000007 && diary.children.at(3).word==0x20900000 &&
                    EncodeKscSaveGraph(diary)==live_diary && ReadRetailSlot(prior)==request,
                    "Live event 6 did not persist its diary or overwrote the pending copy");

            ResumeDayRoom restart(install,resumed,run.calendar);
            restart.Start(14,14);
            Require(!restart.scheduled && restart.restored==1 && !restart.clears &&
                    ReadRetailSlot(slot)==manual,"Live event 6 repeated on cold load");
            std::cout<<"Live save actor "<<species<<" day 14 limit 24 flags 15 diary 7"
                     <<" manual 1 cold 1 replay 0 pending 1\n";
        }
        std::cout<<"GAME75 mode 1 wrote day 14 with a 24-day limit and cold room continuation\n";
        return 0;
    }
    const auto diary=owners.diary_staging.children.at(0);
    const auto player=saved.profile.ReadProfile();
    Require(finished.profile.SavedAt()==run.calendar &&
            owners.day_words[0].children.at(0).word==0x2000000e &&
            (owners.progress_flags[0].children.at(0).word&7)==7 &&
            owners.progression_words[0].children.at(0).word==0x20000000 &&
            owners.progression_words[1].children.at(0).word==(0x20000000|return_day) &&
            diary.children.size()==7 && diary.children.at(1).word==0x20000008 &&
            diary.children.at(3).word==0x20700000 &&
            (species==4 || diary.children.at(2).text.find(player.player.text())!=std::string::npos) &&
            ((species!=1 && species!=2) || diary.children.at(2).text.find(player.nickname.text())!=std::string::npos) &&
            EncodeKscSaveGraph(diary)==staged_diary,"Protected farewell state differs from the live scene");

    auto next_boot=run.calendar;
    next_boot[3]=15;
    next_boot[2]=0;
    Require(SelectLoadedBootRoute(finished.profile,next_boot)==LoadedBootRoute::title_11,
            "Farewell save was routed to automatic room continuation");
    std::array<std::uint8_t,16> date{};
    for (unsigned i=0;i<6;++i) {
        date[2*i]=static_cast<std::uint8_t>(next_boot[6-i]);
        date[2*i+1]=static_cast<std::uint8_t>(next_boot[6-i]>>8);
    }
    BootToDisplay cold;
    Require(cold.Initialize() && cold.InitializeClock(date,168) &&
            cold.MountDataArchive(install/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP") &&
            cold.PrepareTitle(),"Could not cold boot the protected farewell slot");
    for (unsigned frame=0;frame<670 && !(cold.Title().interactive() && cold.Title().menu_variant()==2);++frame)
        if (!cold.AdvanceTitle())
            throw std::runtime_error(cold.SaveReadBoundary()?cold.SaveReadBoundary():"Cold title update failed");
    Require(cold.Title().panel()==0 && cold.Title().interactive() && cold.Title().menu_variant()==2 &&
            !cold.Title().title_complete() && ReadRetailSlot(slot)==request,
            "Cold boot did not open the title with the farewell slot intact");
    std::cout<<"Verified day 13 -> 14, "<<choices<<" choices, "<<effects<<" EF9 effects, a protected farewell save"
             <<" with return day "<<return_day<<", and a cold boot to the title\n";
    return 0;
}


#include "room_departed_check.inc"

int CheckExpiredStay(const std::filesystem::path& game, const std::filesystem::path& source) {
    using namespace dokodemo::gameplay;
    const auto slot=game/"savedata"/"UCJS10002000";
    const auto before=ReadRetailSlot(source);
    Require(!std::filesystem::equivalent(source,slot) && ReadRetailSlot(slot)==before,
            "Expired-stay test requires a private copy of the input slot");
    const auto input=DecodeRetailUtilityRequest(before,RetailSaveProfile{});
    const auto species=input.profile.ReadProfile().actor;
    const auto owners=RoomSaveOwners::FromActorGraph(input.actor);
    Require(owners.day_words[0].children.at(0).word==0x2000000d &&
            owners.progression_words[0].children.at(0).word==0x2000000e &&
            (owners.progress_flags[0].children.at(0).word&7)==3,"Expected a completed day 13 with one day left");
    auto now=input.profile.SavedAt();
    Require(now[4]+2<=unsigned(ProfileMonthDays(now[6],now[5])),"Expected a same-month expiration fixture");
    now[4]+=2;
    ResumeDayRoom run(game,input,now);
    run.Step();
    bool expired=false;
    std::vector<std::uint8_t> staged;
    for (const auto& e:run.room.departure_events()) {
        if (std::string_view(e.name)=="expired-stay-closed") {
            constexpr std::array sites{0x8e158,0x6c019,0x67efc,0x6c0d1,0x6bee4};
            Require(e.values.at(0).second==sites.at(species),"Wrong expiration branch");
            expired=true;
        } else if (std::string_view(e.name)=="expired-stay-diary") {
            const auto& text=e.text.at(0);
            staged.assign(text.begin(),text.end());
        }
    }
    Require(expired && !staged.empty() && !run.scheduled &&
            !run.room.first_activity() && ReadRetailSlot(slot)==before,"Expiration did not stage the restricted empty room");
    run.OpenMenu();
    run.Key(0x10);
    Require(run.room.teaching_snapshot().menu_cursor==3,"Expired room did not open the restricted System menu");
    run.Key(0x2000);
    run.Rest(30);
    run.Key(0x40);
    run.Key(0x2000);
    run.Until([&]{return run.saves==1;},"Expired room could not write the slot");
    const auto after=DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{});
    const auto retained=RoomSaveOwners::FromActorGraph(after.actor);
    const auto& record=retained.diary_staging.children.at(0);
    Require(retained.day_words[0].children.at(0).word==0x2fffffffu &&
            retained.progression_words[0].children.at(0).word==0x20000000u &&
            retained.progress_flags[0].children.at(0).word==owners.progress_flags[0].children.at(0).word &&
            record.children.at(1).word==0x20000009u && record.children.at(3).word==0x20a00000u &&
            EncodeKscSaveGraph(record)==staged && ReadRetailSlot(source)==before,
            "Expired stay did not save its own diary and unchanged prior scene flags");
    return CheckDepartedRoom(game,true);
}

int CheckExtendedReturn(const std::filesystem::path& install,ending_program::Visits* visits=nullptr) {
    using namespace dokodemo::gameplay;
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto request=ReadRetailSlot(slot);
    const auto saved=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    const auto species=saved.profile.ReadProfile().actor;
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    Require(owners.progression_words[0].children.at(0).word==0x20000018 &&
            (owners.progress_flags[0].children.at(0).word&15)==7,"Expected the extended farewell slot");
    auto now=saved.profile.SavedAt();
    now[3]=15;
    now[2]=1;
    std::array<std::uint8_t,16> date{};
    for (unsigned i=0;i<6;++i) {
        date[2*i]=static_cast<std::uint8_t>(now[6-i]);
        date[2*i+1]=static_cast<std::uint8_t>(now[6-i]>>8);
    }
    BootToDisplay boot;
    Require(boot.Initialize() && boot.InitializeClock(date,168) &&
            boot.MountDataArchive(install/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP") &&
            boot.PrepareTitle() && boot.Title().title_complete(),
            "Extended stay did not select cold room entry");
    const auto step=[&](unsigned buttons=0) {
        if (!boot.AdvanceTitle(buttons))
            throw std::runtime_error(boot.SaveReadBoundary()?boot.SaveReadBoundary():"Extended room update failed");
    };
    unsigned next=0, events=0, choices=0;
    bool deadline=false, returned=false, saved_again=false;
    std::vector<std::uint8_t> diary;
    for (unsigned i=0;i<(species>=2?8500u:3300u) && !(returned && boot.RoomActivity().started_command);++i) {
        step(next);
        if (!i && visits) {
            // AdvanceTitle mounted the saved room. The script starts only
            // after its actor has finished entering on a later update.
            for(const auto& event:boot.DepartureEvents())
                Require(std::string_view(event.name)!="scheduled-room-event","Missed start of the return scene");
            visits->Start(boot,ending_program::Visits::resume);
        }
        next=0;
        for (const auto& entry : boot.DepartureEvents()) {
            const std::string_view name=entry.name;
            if (name=="scheduled-room-event") {
                Require(entry.values.at(0).second==6 && entry.values.at(1).second==14,"Wrong cold extended event");
                ++events;
            } else if (name=="scheduled-actor-command" && entry.values.at(0).second==85 && !deadline) {
                now[2]+=6;
                boot.SetUpdateCalendar(now);
                deadline=true;
            } else if (name=="scheduled-room-choice") {
                const auto replies=entry.values.at(0).second;
                Require(replies==2 || (species==2 && replies==4),"Unexpected extension answer menu");
                ++choices;
                next=0x2000;
            } else if (name=="return-diary-staged") {
                const auto& bytes=entry.text.at(0);
                diary.assign(bytes.begin(),bytes.end());
            } else if (name=="scheduled-room-return") {
                Require(entry.values.at(0).second==6 && entry.values.at(1).second==14,"Wrong extension callback returned");
                returned=true;
            }
        }
    }
    constexpr unsigned expected_answers[]{4,2,6,1,2};
    std::cout<<"Cold extended event 6 answers="<<choices<<" returned="<<returned<<'\n';
    Require(events==1 && choices==expected_answers[species] && returned && !diary.empty() && boot.RoomActivity().started_command &&
            ReadRetailSlot(slot)==request,"Incomplete event 6 or an unsolicited save");

    const auto wait=[&](unsigned ticks) { while(ticks--) step(); };
    const auto press=[&](unsigned key) { step(key); step(); };
    for (unsigned i=0;i<60 && !boot.RoomTeaching().menu_open;++i) {
        press(0x20);
        wait(8);
    }
    Require(boot.RoomTeaching().menu_open && boot.RoomTeaching().menu_cursor==0,"Missing full room menu after event 6");
    wait(12);
    press(0x10);
    Require(boot.RoomTeaching().menu_cursor==6,"Event 6 left the full menu unavailable");
    press(0x2000);
    wait(24);
    press(0x40);
    press(0x2000);
    for (unsigned i=0;i<150 && !saved_again;++i) {
        step();
        for (const auto& entry : boot.DepartureEvents())
            if (std::string_view(entry.name)=="system-save-written") saved_again=true;
    }
    Require(saved_again,"Event 6 returned to a room which did not save");
    const auto after=DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{});
    const auto after_owners=RoomSaveOwners::FromActorGraph(after.actor);
    const auto& record=after_owners.diary_staging.children.at(0);
    Require((after_owners.progress_flags[0].children.at(0).word&15)==15 &&
            after_owners.progression_words[0].children.at(0).word==0x20000018 &&
            record.children.at(1).word==0x20000007 && record.children.at(3).word==0x20900000 &&
            EncodeKscSaveGraph(record)==diary,"Event 6 did not preserve its result in the protected slot");

    ResumeDayRoom restart(install,after,now);
    restart.Start(14,14);
    Require(!restart.scheduled,"Event 6 repeated after its committed save");
    std::cout<<"Cold extended stay ran event 6 and "<<choices
             <<" answers, saved the 24-day limit and resumed without replay\n";
    return 0;
}

// Start from the reopened, controllable room. Walk through the actual menu,
// including the first offered destination and the separate command to go home.
void LetterOutingCamera(dokodemo::gameplay::BootToDisplay& run,unsigned reader,unsigned sender) {
    constexpr unsigned shoulder=0x200;
    unsigned scene=0,selected=0,away=0,home=0;
    std::vector<std::pair<unsigned,unsigned>> changes;
    const auto step=[&](unsigned buttons=0) {
        if(!run.AdvanceTitle(buttons))
            throw std::runtime_error(run.SaveReadBoundary()?run.SaveReadBoundary():"Cannot resume outing after letter");
        for(const auto& evt:run.DepartureEvents()) {
            const std::string_view event=evt.name;
            Require(event!="scheduled-room-event" && event!="system-save-written","Letter or save replayed on trip");
            const auto field=[&](std::string_view key) {
                for(const auto& f:evt.values) if(f.first==key) return unsigned(f.second);
                throw std::runtime_error("Missing field on post-letter trip");
            };
            if(event=="selected") {
                Require(!selected && field("kind") && field("kind")<=19,"No single destination after letter");
                selected=field("kind");
            } else if(event=="consumed") {
                scene=field("scene");
                if(scene) {
                    Require(!away && selected==scene && !home,"Unexpected outing after letter");
                    ++away;
                } else {
                    Require(away==1 && !home,"Unexpected home transfer after letter");
                    ++home;
                }
            } else if(event=="room-camera") {
                Require(field("scene")==scene && field("follow")<=1,"Invalid camera scene after letter");
                if(field("follow"))
                    Require(field("fov")==18 && field("z")==600,"Incorrect tracking projection after letter");
                changes.emplace_back(scene,field("follow"));
            }
        }
        Require(!run.RoomActivity().boundary_pc && !run.RoomConversation().boundary_pc,
                "Unfinished room command on post-letter trip");
    };
    const auto key=[&](unsigned pad) {
        step(); step(pad);
        for(unsigned n=0;n<16;++n) step();
    };
    const auto command=[&] {
        for(unsigned n=0;n<80 && !run.RoomTeaching().menu_open;++n) key(0x20);
        Require(run.RoomTeaching().menu_open && !run.RoomTeaching().menu_cursor,"Post-letter trip menu unavailable");
        for(unsigned n=0;n<30;++n) step();
        key(0x40); key(0x2000);
    };
    const auto wait_activity=[&](unsigned previous,bool returning) {
        for(unsigned tick=0;tick<6400;++tick) {
            step();
            const auto next=run.RoomActivity();
            if((returning?home:away) && next.serial>previous && next.started_command &&
               next.inputs.scene==scene && next.remaining_ticks>8) return *next.started_command;
        }
        throw std::runtime_error(returning?"Missing home activity after letter trip":"No activity on letter trip");
    };
    const auto toggle=[&](unsigned follow) {
        const auto count=changes.size();
        for(unsigned n=0;n<5;++n) step(shoulder);
        step();
        Require(changes.size()==count+1 && changes.back()==std::make_pair(scene,follow),
                "R did not toggle exactly once in the current scene");
    };
    const auto previous=run.RoomActivity().serial;
    command();
    for(unsigned n=0;n<6400 && !run.RoomConversation().option_count;++n) step();
    Require(run.RoomConversation().option_count>1,"No available destination after letter");
    key(0x2000);
    const auto visit=wait_activity(previous,false);
    Require(away==1 && scene==selected && changes.empty(),"Unrequested camera change on arrival");
    toggle(1); toggle(0); toggle(1);
    const auto serial=run.RoomActivity().serial;
    command();
    const auto resumed=wait_activity(serial,true);
    Require(!scene && home==1,"Did not return home from letter trip");
    toggle(1); toggle(0);
    std::cout<<"Letter trip reader "<<reader<<" sender "<<sender<<" destination "<<selected
             <<" activity "<<visit<<" tracking 1 wide 1 tracking 1 return "<<resumed
             <<" home_tracking 1 home_wide 1"<<std::endl;
}

int CheckReturnLetter(const std::filesystem::path& install, const std::filesystem::path& donor,
                      unsigned answer, bool live, std::optional<unsigned> source) {
    using namespace dokodemo::gameplay;
    Require(answer<2,"Invalid return-letter answer");
    const auto slot=install/"savedata"/"UCJS10002000";
    Require(!std::filesystem::exists(slot),"Return-letter test requires an empty private slot");
    const auto original=ReadRetailSlot(donor);
    auto input=DecodeRetailUtilityRequest(original,RetailSaveProfile{});
    const auto reader=input.profile.ReadProfile();
    auto sender=reader;
    sender.actor=source.value_or(reader.actor==3 && live ? 1u : (reader.actor+(live?3u:2u))%5);
    Require(sender.actor<5 && reader.actor<5,"Unknown return-letter participant");
    Require(sender.nickname.Assign("PreviousActor") && sender.player.Assign("PreviousPlayer"),
            "Invalid test sender profile");
    input.profile.Adopt(sender);
    input.profile.RememberLetterSender();
    input.profile.Adopt(reader);
    input.profile.SetFullMenuMode();
    const auto sender_record=input.profile.ReadLetterSender();
    Require(sender_record && sender_record->actor==sender.actor && sender_record->nickname=="PreviousActor" &&
            sender_record->player=="PreviousPlayer","Farewell sender did not survive the next adoption");

    auto clock=input.profile.SavedAt();
    clock[1]=clock[2]=live?59:0;
    clock[3]=live?23:12;
    auto owners=RoomSaveOwners::FromActorGraph(input.actor);
    const auto midnight=[](const auto& calendar) {
        return dokodemo::recovered::CalendarScalar7C660(
            dokodemo::recovered::CalendarRecord689B8({int(calendar[6]),int(calendar[5]),int(calendar[4]),0,0}));
    };
    owners.day_words[0].children.at(0).word=0x20000003;
    owners.day_words[1].children.at(0).word=0x30000000|midnight(clock);
    owners.progress_flags[0].children.at(0).word=0x20000001;
    owners.progression_words[0].children.at(0).word=0x2000000e;
    owners.progression_words[1].children.at(0).word=0x20000004;
    const RoomMessages empty;
    owners.used_diaries=empty.UsedDescriptorsSaveTable();
    owners.diary_staging=empty.SaveTable();
    input.profile.StampForSave(clock);
    const auto baseline=BuildRetailUtilityRequest(input.profile,owners.ToActorGraph(),input.word_history);
    WriteRetailSlot(slot,install,baseline);
    const auto previous_date=clock;
    if (++clock[4]>static_cast<unsigned>(ProfileMonthDays(clock[6],clock[5]))) {
        clock[4]=1;
        if (++clock[5]>12) { clock[5]=1; ++clock[6]; }
    }
    if(live) clock[1]=clock[2]=clock[3]=0;
    const auto initialize=[&](BootToDisplay& boot,const auto& calendar) {
        std::array<std::uint8_t,16> date{};
        for (unsigned i=0;i<6;++i) {
            date[2*i]=static_cast<std::uint8_t>(calendar[6-i]);
            date[2*i+1]=static_cast<std::uint8_t>(calendar[6-i]>>8);
        }
        Require(boot.Initialize() && boot.InitializeClock(date,168) &&
                boot.MountDataArchive(install/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP") &&
                boot.PrepareTitle() && boot.Title().title_complete(),"Could not cold-load the letter room");
    };
    std::shared_ptr<const RoomScriptVisits> visits;
    ending_program::ObservedProgram observed;
    std::size_t dispatches=0;
    std::vector<std::uint8_t> staged;
    {
        BootToDisplay boot;
        initialize(boot,live?previous_date:clock);
        // Keep one live Toro room through both calls to the visitor routine.
        const bool repeat_guest=live && reader.actor==0 && source==1u && answer==0;
        std::vector<int> switches,guest;
        const auto observe_guest=[&](const auto& event) {
            const std::string_view name=event.name;
            if(name=="scheduled-actor-selection") switches.push_back(event.values.at(0).second);
            if(name=="scheduled-actor-command" && event.values.at(1).second)
                guest.push_back(event.values.at(0).second);
        };
        const auto verify_guest=[&] {
            Require(switches==std::vector<int>{1,0,1,0,1,0,1,0} &&
                    guest==std::vector<int>{280,39,281,282},"Incomplete Kuro visit");
            switches.clear();
            guest.clear();
        };
        const auto step=[&](unsigned buttons=0) {
            if (!boot.AdvanceTitle(buttons))
                throw std::runtime_error(boot.SaveReadBoundary()?boot.SaveReadBoundary():"Return letter update failed");
        };
        unsigned previous_activity=0;
        if(live) {
            for(unsigned i=0;i<1800 && !boot.RoomActivity().started_command;++i) {
                step();
                for(const auto& event:boot.DepartureEvents())
                    Require(std::string_view(event.name)!="scheduled-room-event","Letter started a day early");
            }
            Require(bool(boot.RoomActivity().started_command),"Could not start activity on the prior day");
            previous_activity=boot.RoomActivity().serial;
            if(source) visits=boot.TraceCurrentScript(reader.actor);
            boot.SetUpdateCalendar(clock);
        }
        const auto resumed=[&] {
            return boot.RoomActivity().serial>previous_activity && bool(boot.RoomActivity().started_command);
        };
        bool offered=false, navigation=false, moved=false;
        unsigned starts=0, returns=0, choices=0, accepted=0, buttons=0;
        for (unsigned i=0;i<5200 && !(returns && resumed());++i) {
            const auto held=std::exchange(buttons,0u);
            step(held);
            if(!live && !i && source) {
                // The first update mounts the room before the actor starts the letter.
                for(const auto& event:boot.DepartureEvents())
                    Require(std::string_view(event.name)!="scheduled-room-event","Letter began before attachment");
                visits=boot.TraceCurrentScript(reader.actor);
            }
            if (held==0x2000 && choices>accepted &&
                boot.RoomConversation().chosen_option==int(choices==2?answer+1:1))
                accepted=choices;
            for (const auto& event:boot.DepartureEvents()) {
                if(repeat_guest) observe_guest(event);
                const std::string_view name=event.name;
                if (name=="scheduled-room-event" || name=="scheduled-room-return") {
                    Require(event.values[0].second==7 && event.values[1].second==4,"Wrong scheduled letter day");
                    name=="scheduled-room-event" ? ++starts : ++returns;
                } else if (name=="scheduled-actor-command" && event.values[0].second==79) {
                    offered=true;
                } else if (name=="scheduled-navigation") {
                    navigation=event.values[0].second!=0;
                } else if (name=="scheduled-room-choice") {
                    Require(event.values[0].second==2,"Expected two letter responses");
                    ++choices;
                } else if (name=="letter-diary-staged") {
                    const auto& bytes=event.text.at(0);
                    staged.assign(bytes.begin(),bytes.end());
                }
            }
            if (!held && choices>accepted && boot.RoomConversation().option_count) {
                if (choices==2 && answer && !moved) { buttons=0x40; moved=true; }
                else buttons=0x2000;
            } else if (!held && offered && navigation && choices==0 && i%4==0) {
                buttons=0x2000;
            }
        }
        const auto after_activity=boot.RoomActivity();
        const bool untouched=ReadRetailSlot(slot)==baseline;
        std::cout<<"Letter actor "<<reader.actor<<" "<<(live?"live":"cold")
                 <<" start="<<starts<<" offer="<<offered<<" options="<<choices
                 <<" accepted="<<accepted<<" returned="<<returns<<" activity="<<after_activity.started_command.value_or(0)
                 <<" serial="<<previous_activity<<"->"<<after_activity.serial<<" untouched="<<untouched
                 <<" staged="<<staged.size()<<std::endl;
        Require(starts==1 && offered && choices==2 && accepted==2 && returns==1 && !staged.empty() &&
                resumed() && untouched,"Incomplete letter room or premature save");
        if(source) {
            Require(visits && !visits->program.empty(),"Missing return-letter script");
            // Freeze the visit before System Save and the independent read-only boot.
            dispatches=visits->program.size();
            ending_program::RecordProgram(observed,*visits);
        }
        const auto wait=[&](unsigned ticks) { while(ticks--) step(); };
        const auto press=[&](unsigned button) { step(button); step(); };
        for(unsigned i=0;i<80 && !boot.RoomTeaching().menu_open;++i) { press(0x20); wait(8); }
        Require(boot.RoomTeaching().menu_open && boot.RoomTeaching().menu_cursor==0,"Letter did not restore controls");
        wait(12);
        press(0x10);
        Require(boot.RoomTeaching().menu_cursor==6,"Letter room did not expose System");
        press(0x2000); wait(30); press(0x40); press(0x2000);
        bool wrote=false;
        for(unsigned i=0;i<170 && !wrote;++i) {
            step();
            for(const auto& event:boot.DepartureEvents())
                if(std::string_view(event.name)=="system-save-written") wrote=true;
        }
        Require(wrote,"Letter room did not save on request");
        if(repeat_guest) {
            // The day-four trace is frozen. Keep this same live room and
            // advance one calendar date per registration, with no reload.
            verify_guest();
            auto today=clock;
            unsigned replies=0;
            for(int day=5;day<=13;++day) {
                AdvanceTestDate(today);
                today[3]=14;
                today[2]=53;
                boot.SetUpdateCalendar(today);
                bool registered=false,entered=false,returned=false,active=false;
                unsigned key=0,prior=0;
                for(unsigned tick=0;tick<12000 && !active;++tick) {
                    step(std::exchange(key,0u));
                    for(const auto& event:boot.DepartureEvents()) {
                        const std::string_view name=event.name;
                        Require(name!="room-load-restored" && name!="system-save-written",
                                "Guest replay replaced or saved the live room");
                        if(name=="diary-staging-clear") {
                            Require(!registered,"Repeated daily registration");
                            registered=true;
                            prior=boot.RoomActivity().serial;
                        }
                        if(name=="scheduled-room-event" || name=="scheduled-room-return") {
                            Require(registered && !returned && entered==(name=="scheduled-room-return") &&
                                    event.values.at(0).second==(day==13?2:0) && event.values.at(1).second==day,
                                    "Unexpected callback between Kuro visits");
                            entered=true;
                            returned=name=="scheduled-room-return";
                        }
                        if((day<13 && name=="scheduled-navigation" && event.values.at(0).second) ||
                           (day==13 && name=="scheduled-actor-command" && event.values.at(0).second==79)) {
                            // Expire the invitation. Event 2 still plays its story.
                            today[2]=59;
                            boot.SetUpdateCalendar(today);
                        }
                        if(name=="scheduled-room-choice") {
                            Require(day==13 && entered && event.values.at(0).second==2,
                                    "Unexpected question before the second visit");
                            key=0x2000;
                            ++replies;
                        }
                        observe_guest(event);
                    }
                    const auto state=boot.RoomActivity();
                    Require(!state.boundary_pc,"Activity boundary between Kuro visits");
                    active=registered && (!entered || returned) && state.serial>prior && state.started_command;
                }
                Require(active && (day<13 || returned),"Live room did not resume after daily registration");
                if(day<13) Require(switches.empty() && guest.empty(),"Premature visitor");
            }
            Require(replies==4,"Wrong question count during the second visit");
            verify_guest();
        }
    }
    const auto written=ReadRetailSlot(slot);
    const auto readback=DecodeRetailUtilityRequest(written,RetailSaveProfile{});
    const auto restored_sender=readback.profile.ReadLetterSender();
    const auto saved=RoomSaveOwners::FromActorGraph(readback.actor);
    const auto& diary=saved.diary_staging.children.at(0);
    constexpr unsigned descriptors[5][5]{{130,134,131,132,133},{132,131,133,134,135},
        {132,135,131,133,134},{134,137,135,133,136},{131,134,132,133,130}};
    const auto descriptor=descriptors[reader.actor][sender.actor];
    Require(saved.progress_flags[0].children.at(0).word==0x20000081 &&
            saved.progression_words[1].children.at(0).word==0x20000004 &&
            diary.children.at(1).word==(0x20000000|descriptor) && diary.children.at(3).word==0x20500000 &&
            EncodeKscSaveGraph(diary)==staged && diary.children.at(2).text.find("PreviousPlayer")!=std::string::npos &&
            diary.children.at(2).text.find("$_O")==std::string::npos &&
            restored_sender && restored_sender->actor==sender.actor &&
            restored_sender->nickname=="PreviousActor" && restored_sender->player=="PreviousPlayer" &&
            (saved.used_diaries.children.at(0).children.at(descriptor/28).word&(1u<<(descriptor%28))),
            "Protected save lost the letter flags, selected descriptor or formatted text");
    BootToDisplay restarted;
    initialize(restarted,clock);
    for(unsigned i=0;i<1800 && !restarted.RoomActivity().started_command;++i) {
        if(!restarted.AdvanceTitle(0))
            throw std::runtime_error(restarted.SaveReadBoundary()?restarted.SaveReadBoundary():"Letter reload failed");
        for(const auto& event:restarted.DepartureEvents())
            Require(std::string_view(event.name)!="scheduled-room-event","Committed letter replayed after reload");
    }
    Require(restarted.RoomActivity().started_command && written==ReadRetailSlot(slot) && original==ReadRetailSlot(donor),
            "Read-only restart did not restore the room or changed a protected slot");
    if(source) {
        // A sender, including Toro (index zero), enables the shoulder camera.
        // Check the fresh room after the saved letter has stopped replaying.
        constexpr unsigned shoulder=0x0200;
        std::vector<unsigned> positions;
        const auto advance=[&](unsigned buttons) {
            if(!restarted.AdvanceTitle(buttons))
                throw std::runtime_error(restarted.SaveReadBoundary()?restarted.SaveReadBoundary():"Camera input failed");
            for(const auto& evt:restarted.DepartureEvents()) {
                const std::string_view event=evt.name;
                Require(event!="scheduled-room-event" && event!="system-save-written","Letter or save replayed on input");
                if(event!="room-camera") continue;
                const int follow=evt.values.at(0).second;
                Require((follow==0 || follow==1) && !evt.values.at(1).second &&
                        evt.values.at(2).second==(follow?18:30) && evt.values.at(4).second==(follow?600:980),
                        "Wrong post-letter camera projection");
                positions.push_back(unsigned(follow));
            }
        };
        advance(shoulder);
        Require(positions.empty(),"Camera changed before the input was delivered");
        for(unsigned i=0;i<5;++i) advance(shoulder);
        advance(0);
        Require(positions==std::vector<unsigned>{1},"Post-letter camera did not follow once while held");
        advance(0x20|shoulder);
        for(unsigned i=0;i<18;++i) advance(shoulder);
        Require(restarted.RoomTeaching().menu_open && !restarted.RoomTeaching().menu_cursor,
                "Right did not take precedence over the camera button");
        advance(0x4000|shoulder);
        for(unsigned i=0;i<80;++i) advance(shoulder);
        Require(!restarted.RoomTeaching().menu_open && positions==std::vector<unsigned>{1},
                "The menu passed a held camera press to the room");
        advance(0);
        advance(shoulder);
        advance(0);
        Require(positions==std::vector<unsigned>{1,0},"The second camera press did not restore the wide view");
        Require(written==ReadRetailSlot(slot) && original==ReadRetailSlot(donor),
                "A post-letter camera action modified a save");
        std::cout<<"After letter reader "<<reader.actor<<" sender "<<sender.actor
                 <<" mode "<<(live?"live":"cold")<<" choice "<<answer+1
                 <<" hold "<<positions.front()<<" menu 0 release "<<positions.back()<<" changes "<<positions.size()
                 <<" saves 0\n";
        if(!live && !answer && sender.actor==(reader.actor+1)%5) {
            LetterOutingCamera(restarted,reader.actor,sender.actor);
            Require(written==ReadRetailSlot(slot) && original==ReadRetailSlot(donor),
                    "A post-letter outing modified a save");
        }
    }
    std::cout<<"Letter actor "<<reader.actor<<" "<<(live?"live":"cold")
             <<" choice "<<answer+1<<" descriptor "<<descriptor
             <<" saved and cold-resumed without replay\n";
    if(source) {
        std::cout<<"Letter route reader "<<reader.actor<<" sender "<<sender.actor
                 <<" mode "<<(live?"live":"cold")<<" choice "<<answer+1
                 <<" descriptor "<<descriptor<<" dispatches "<<dispatches<<" saved 1 replay 0\n";
        ending_program::roster_sweep::WriteCommands(observed,reader.actor,
            ending_program::roster_sweep::Profile::letter_visit);
    }
    return 0;
}

// Event 4 has one Kuro question before Kaeru's four. Use the same day-22
// state and invitation deadline, changing only the fifth reply.
void CheckKaeruEveReply(const std::filesystem::path& install,
                        const dokodemo::gameplay::RetailUtilityContents& saved,
                        const ResumeDayRoom::Calendar& now,ending_program::Visits& visits) {
    ResumeDayRoom probe(install,saved,now);
    visits.kaeru_reply=probe.room.TraceCurrentScript(4);
    const auto resident=saved.profile.ReadProfile();
    unsigned keys=0, questions=0;
    bool deadline=false, selected=false, motion=false, reply=false, named=false, joined=false;
    for (unsigned tick=0;tick<10000 && !joined;++tick) {
        const auto held=std::exchange(keys,0u);
        probe.Step(held);
        const auto talk=probe.room.conversation_snapshot();
        if (held==0x40) keys=0x2000;
        if (held==0x2000) {
            Require(talk.chosen_option==(questions==5 ? 2 : 1),"Wrong Kaeru eve reply");
            selected=questions==5;
        }
        for (const auto& event:probe.room.departure_events()) {
            const std::string_view name=event.name;
            if (name=="scheduled-room-event")
                Require(event.values.at(0).second==4 && event.values.at(1).second==23,
                        "Wrong callback for Kaeru's alternate reply");
            if (name=="scheduled-actor-command") {
                const auto command=event.values.at(0).second;
                if (command==79 && !deadline) {
                    probe.calendar[2]=59;
                    deadline=true;
                }
                if (selected && command==65 && event.values.at(1).second==0) motion=true;
            }
            if (name=="scheduled-room-choice") {
                Require(talk.option_count==2,"Expected a two-choice Kaeru question");
                ++questions;
                keys=questions==5 ? 0x40 : 0x2000;
            }
        }
        if (!motion || !talk.message_revealed) continue;
        if (talk.message_pc==0x638c0) reply=true;
        if (reply && talk.message_pc==0x638da)
            named=!resident.player.text().empty() && talk.message.find(resident.player.text())!=std::string::npos;
        if (named && talk.message_pc==0x638f5) joined=true;
    }
    Require(probe.previous==22 && probe.day==23 && probe.scheduled==1 && deadline &&
            questions==5 && joined && !probe.saves && !probe.room.return_to_title_requested(),
            "Kaeru's second reply lost the gesture, player name or common dialogue");
}

int CheckExtendedPenultimate(const std::filesystem::path& install, const std::filesystem::path& donor,
                             bool linked=false,ending_program::Visits* visits=nullptr) {
    using namespace dokodemo::gameplay;
    const auto destination=install/"savedata"/"UCJS10002000";
    Require(!std::filesystem::exists(destination.parent_path()),"Expected a fresh penultimate test install");
    const auto original=ReadRetailSlot(donor);
    auto saved=DecodeRetailUtilityRequest(original,RetailSaveProfile{});
    const auto species=saved.profile.ReadProfile().actor;
    auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    Require((owners.progress_flags[0].children.at(0).word&15)==15 &&
            owners.day_words[0].children.at(0).word==(linked?0x20000016u:0x2000000eu) &&
            owners.progression_words[0].children.at(0).word==0x20000018,
            "Expected a protected extended stay after event 6");
    auto now=saved.profile.SavedAt();
    if (linked) AdvanceTestDate(now);
    else {
        // The focused event probe stages the prior day. The linked stay
        // arrives with the day counter and midnight from the real loop.
        for (unsigned i=0;i<9;++i) AdvanceTestDate(now);
        owners.day_words[0].children.at(0).word=0x20000016;
        owners.day_words[1].children.at(0).word+=8*1440;
        saved.actor=owners.ToActorGraph();
    }
    now[3]=14;
    now[2]=53;
    if (species==4 && visits) CheckKaeruEveReply(install,saved,now,*visits);
    ResumeDayRoom run(install,saved,now);
    if(visits) visits->Start(run.room,ending_program::Visits::eve);
    unsigned next=0, answers=0;
    bool deadline=false, returned=false, secondary=false;
    for (unsigned i=0;i<(species>=2?10000u:3800u) && !(returned && run.room.first_activity());++i) {
        run.Step(next);
        next=0;
        for (const auto& entry:run.room.departure_events()) {
            const std::string_view name=entry.name;
            if (name=="scheduled-room-event" || name=="scheduled-room-return") {
                Require(entry.values.at(0).second==4 && entry.values.at(1).second==23,"Wrong extended penultimate callback");
                returned|=name=="scheduled-room-return";
            } else if (name=="scheduled-actor-command" && entry.values.at(0).second==79 && !deadline) {
                run.calendar[2]=59;
                deadline=true;
            } else if (name=="scheduled-actor-selection" && entry.values.at(0).second==1) {
                secondary=true;
            } else if (name=="scheduled-room-choice") {
                Require(entry.values.at(0).second==2,"Expected an extended penultimate answer");
                ++answers;
                next=0x2000;
            }
        }
    }
    std::cout<<"Extended penultimate event_count="<<run.scheduled<<" day="<<run.previous<<"->"<<run.day
             <<" second_actor="<<secondary<<" choices="<<answers<<" returned="<<returned
             <<" activity="<<run.room.first_activity().value_or(0)<<'\n';
    constexpr unsigned expected_answers[]{4,2,6,3,5};
    Require(run.scheduled==1 && run.previous==22 && run.day==23 && secondary &&
            answers==expected_answers[species] && returned && run.room.first_activity(),"Incomplete extended penultimate callback");
    run.Save();
    const auto restored=DecodeRetailUtilityRequest(ReadRetailSlot(destination),RetailSaveProfile{});
    const auto final_owners=RoomSaveOwners::FromActorGraph(restored.actor);
    Require((final_owners.progress_flags[0].children.at(0).word&31)==31 &&
            final_owners.day_words[0].children.at(0).word==0x20000017 &&
            ReadRetailSlot(donor)==original,"Extended day 23 did not commit independently");
    std::cout<<"Extended day 23 ran event 4 with "<<answers<<" answers, then saved\n";
    return 0;
}

// Re-enter event 5 with the same day-23 state. Stop at the next question,
// before the farewell changes the stay or starts the credits.
void CheckToroFarewellReplies(const std::filesystem::path& install,
                              const dokodemo::gameplay::RetailUtilityContents& saved,
                              const ResumeDayRoom::Calendar& now,ending_program::Visits& visits) {
    ResumeDayRoom probe(install,saved,now);
    visits.toro_reply=probe.room.TraceCurrentScript(0);
    const auto resident=saved.profile.ReadProfile();
    const auto player=resident.player.text();
    // The first three pairs are alternate replies. The last three lines
    // reuse the choices at 7D1D8 and 294D via local 2 in 7CBDF.
    constexpr unsigned lines[]{0x7cdb9,0x7cdd7,0x7cf6f,0x7cff0,0x7d21e,0x7d234,
                               0x7d267,0x7d295,0x7d3ca};
    unsigned keys=0, question=0, line=0;
    bool deadline=false, motion=false;
    std::string sixth,eighth;
    const auto alternate=[&] { return question==3 || question==4 || question==6 || question==8; };
    for (unsigned tick=0;tick<7900 && line<std::size(lines);++tick) {
        const auto held=std::exchange(keys,0u);
        probe.Step(held);
        const auto talk=probe.room.conversation_snapshot();
        if (held==0x40) keys=0x2000;
        if (held==0x2000)
            Require(talk.chosen_option==(alternate()?2:1),"Wrong Toro farewell answer");
        for (const auto& event:probe.room.departure_events()) {
            const std::string_view name=event.name;
            Require(name!="farewell-cover-closed" && name!="scheduled-stay-written" &&
                    name!="scheduled-room-return","Toro left before repeating the last reply");
            if (name=="scheduled-room-event")
                Require(event.values.at(0).second==5 && event.values.at(1).second==24,
                        "Wrong Toro farewell event");
            if (name=="scheduled-actor-command") {
                const auto command=event.values.at(0).second;
                if (command==48 && !deadline) {
                    probe.calendar[2]=59;
                    deadline=true;
                }
                if (question==6 && command==90 && event.values.at(1).second==0) motion=true;
            }
            if (name=="scheduled-room-choice") {
                Require(talk.displayed_options.size()==2,"Missing Toro farewell options");
                ++question;
                if (question==6) sixth=talk.displayed_options[1];
                if (question==8) eighth=talk.displayed_options[1];
                keys=alternate()?0x40:0x2000;
            }
        }
        if (!talk.message_revealed || talk.message_pc!=lines[line]) continue;
        const auto contains=[&](std::string_view s) {
            return !s.empty() && talk.message.find(s)!=std::string::npos;
        };
        if (talk.message_pc==0x7cf6f || talk.message_pc==0x7d267)
            Require(contains(player),"Toro lost the current player name");
        if (talk.message_pc==0x7d267 || talk.message_pc==0x7d295)
            Require(motion && contains(sixth),"Toro lost the gesture or sixth reply");
        if (talk.message_pc==0x7d3ca)
            Require(contains(eighth),"Toro did not repeat the last selected reply");
        ++line;
    }
    Require(probe.previous==23 && probe.day==24 && probe.scheduled==1 && deadline &&
            question==8 && line==std::size(lines) && !probe.saves && !probe.room.return_to_title_requested(),
            "Incomplete alternate Toro goodbye");
}

void CheckInuFarewellReply(const std::filesystem::path& install,
                           const dokodemo::gameplay::RetailUtilityContents& saved,
                           const ResumeDayRoom::Calendar& now,ending_program::Visits& visits) {
    ResumeDayRoom probe(install,saved,now);
    visits.inu_reply=probe.room.TraceCurrentScript(3);
    const auto resident=saved.profile.ReadProfile();
    unsigned keys=0, questions=0;
    bool accepted=false, reaction=false, named=false, motion=false, response=false, joined=false;
    for (unsigned tick=0;tick<5200 && questions<2;++tick) {
        const auto held=std::exchange(keys,0u);
        probe.Step(held);
        const auto talk=probe.room.conversation_snapshot();
        for (const auto& event:probe.room.departure_events()) {
            const std::string_view name=event.name;
            Require(name!="farewell-cover-closed" && name!="scheduled-stay-written" &&
                    name!="scheduled-room-return","Inu left before the second question");
            if (name=="scheduled-room-event")
                Require(event.values.at(0).second==5 && event.values.at(1).second==24,
                        "Wrong Inu farewell callback");
            if (name=="scheduled-room-choice") {
                Require(talk.option_count==2,"Expected two Inu farewell replies");
                if (++questions==1) keys=0x4000;
            }
            if (name=="scheduled-actor-command") {
                const auto command=event.values.at(0).second;
                if (command==48) probe.calendar[2]=59;
                if (named && command==31 && event.values.at(1).second==0) motion=true;
            }
        }
        // Cross cannot dismiss this SELECT. Down then Circle selects reply two.
        if (held==0x4000) {
            Require(talk.option_count==2,"Cross dismissed Inu's farewell question");
            keys=0x40;
        } else if (held==0x40) keys=0x2000;
        else if (held==0x2000) {
            Require(talk.chosen_option==2,"Inu's second reply was not accepted");
            accepted=true;
        }
        if (!accepted || !talk.message_revealed) continue;
        // The jump at 64D24 calls 996B, whose random three lines share a return.
        if (talk.message_pc==0x9981 || talk.message_pc==0x99a1 || talk.message_pc==0x99be)
            reaction=true;
        if (talk.message_pc==0x64d3c && reaction)
            named=!resident.player.text().empty() && talk.message.find(resident.player.text())!=std::string::npos;
        if (talk.message_pc==0x64d5a && motion) response=true;
        if (talk.message_pc==0x64d79 && response) joined=true;
    }
    Require(probe.previous==23 && probe.day==24 && probe.scheduled==1 && questions==2 && joined &&
            !probe.saves && !probe.room.return_to_title_requested(),
            "Inu's alternate farewell missed the named reply, gesture or return to the common scene");
}

int CheckExtendedLastDay(const std::filesystem::path& install, const std::filesystem::path& donor,
                         ending_program::Visits* visits=nullptr) {
    using namespace dokodemo::gameplay;
    const auto destination=install/"savedata"/"UCJS10002000";
    Require(!std::filesystem::exists(destination.parent_path()),"Expected a fresh final extension install");
    const auto original=ReadRetailSlot(donor);
    const auto saved=DecodeRetailUtilityRequest(original,RetailSaveProfile{});
    const auto species=saved.profile.ReadProfile().actor;
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    Require((owners.progress_flags[0].children.at(0).word&31)==31 &&
            owners.day_words[0].children.at(0).word==0x20000017 &&
            owners.progression_words[0].children.at(0).word==0x20000018,"Expected completed extended day 23");
    auto now=saved.profile.SavedAt();
    if (++now[4]>static_cast<unsigned>(ProfileMonthDays(now[6],now[5]))) {
        now[4]=1;
        if (++now[5]>12) { now[5]=1; ++now[6]; }
    }
    now[3]=14;
    now[2]=53;
    if (species==0 && visits) CheckToroFarewellReplies(install,saved,now,*visits);
    if (species==3 && visits) CheckInuFarewellReply(install,saved,now,*visits);
    ResumeDayRoom run(install,saved,now);
    if(visits) visits->Start(run.room,ending_program::Visits::last);
    const std::array<std::string_view,4> sequence{
        "farewell-cover-closed","farewell-save-written","farewell-save-acknowledged","scheduled-farewell-complete"};
    unsigned next=0, choices=0, stage=0, motions=0, return_day=0;
    bool deadline=false, cleared=false;
    unsigned restrictions=0;
    const unsigned departure_motion=(species==0 || species==3)?283:285;
    std::vector<std::uint8_t> staged;
    StaffPlayback credits;
    EndCardPlayback epilogue;
    for (unsigned i=0;i<(species>=2?17000u:7900u)+6900u && !run.room.return_to_title_requested();++i) {
        if (credits.finished) {
            run.Step(epilogue.Buttons());
            epilogue.Inspect(run,species);
            continue;
        }
        run.Step(next);
        credits.Inspect(run,2);
        next=0;
        for (const auto& e : run.room.departure_events()) {
            const std::string_view name=e.name;
            if (name=="scheduled-room-event") {
                Require(e.values.at(0).second==5 && e.values.at(1).second==24,"Wrong extended last-day event");
            } else if (name=="scheduled-menu-restriction") {
                Require(e.values.at(0).second==5 && !e.values.at(2).second,
                        "Unexpected menu mode change in the day 24 scene");
                std::cout<<"Departure menu write event "<<e.values.at(0).second
                         <<" stage "<<stage<<" old "<<e.values.at(1).second
                         <<" new "<<e.values.at(2).second<<std::endl;
                ++restrictions;
            } else if (name=="scheduled-actor-command") {
                const auto command=e.values.at(0).second;
                if (command==48 && !deadline) {
                    run.calendar[2]=59;
                    deadline=true;
                }
                if (command==departure_motion || command==departure_motion+1) ++motions;
            } else if (name=="scheduled-room-choice") {
                Require(e.values.at(0).second==2,"Unexpected final extension menu");
                ++choices;
                next=0x2000;
            } else if (name=="farewell-diary-staged") {
                const auto& bytes=e.text.at(0);
                staged.assign(bytes.begin(),bytes.end());
            } else if (name=="scheduled-stay-written") {
                cleared|=e.values.at(0).second==0;
                const auto value=e.values.at(1).second;
                if (value>=3 && value<=10) return_day=unsigned(value);
            } else if (std::find(sequence.begin(),sequence.end(),name)!=sequence.end()) {
                Require(stage<sequence.size() && name==sequence[stage],"Final extension save was out of order");
                if (stage==0)
                    Require(e.values.at(2).second==2 && !std::filesystem::exists(destination),
                            "Final extension used the wrong mode or wrote early");
                if (stage==3)
                    Require(e.values.at(0).second==5,"Wrong event finished the extension");
                std::cout<<name<<" update "<<i<<'\n';
                ++stage;
            }
        }
    }
    std::cout<<"Extended final choices="<<choices<<" farewell motions="<<motions<<'\n';
    constexpr unsigned expected_answers[]{8,1,2,5,1};
    Require(run.scheduled==1 && run.previous==23 && run.day==24 && choices==expected_answers[species] && motions==2 &&
            stage==sequence.size() && cleared && return_day && !staged.empty() &&
            run.room.return_to_title_requested(),"Incomplete final day of the extension");
    std::cout<<"Departure menu actor "<<species<<" event 5 mode 2 restrictions "<<restrictions<<std::endl;
    credits.Complete(species,2);
    epilogue.Complete(species);
    const auto final=DecodeRetailUtilityRequest(ReadRetailSlot(destination),RetailSaveProfile{});
    const auto final_owners=RoomSaveOwners::FromActorGraph(final.actor);
    const auto& diary=final_owners.diary_staging.children.at(0);
    const auto id=diary.children.at(1).word;
    Require((final_owners.progress_flags[0].children.at(0).word&63)==63 &&
            final_owners.day_words[0].children.at(0).word==0x20000018 &&
            final_owners.progression_words[0].children.at(0).word==0x20000000 &&
            final_owners.progression_words[1].children.at(0).word==(0x20000000|return_day) &&
            (id==0x2000000a || id==0x2000000b) && diary.children.at(3).word==0x20800000 &&
            diary.children.at(2).text.find("$_YOU")==std::string::npos &&
            EncodeKscSaveGraph(diary)==staged && ReadRetailSlot(donor)==original &&
            SelectLoadedBootRoute(final.profile,run.calendar)==LoadedBootRoute::title_11,
            "Final extended save failed its diary and title round trip");
    std::cout<<"Event 5 ended the extended stay, wrote a protected slot and selected the cold title\n";
    return 0;
}

int CheckExtendedDays(const std::filesystem::path& game, const std::filesystem::path& baseline,
                      ending_program::Visits* visits=nullptr) {
    CheckFinalDaySlot(game,baseline,StayBranch::extend_and_save,visits);
    CheckExtendedReturn(game/"cold-extension",visits);
    const auto later_install=[&](const char* name) {
        const auto path=game/name;
        std::filesystem::create_directory(path);
        std::filesystem::copy(game/"assets",path/"assets",
            std::filesystem::copy_options::recursive | std::filesystem::copy_options::create_hard_links);
        return path;
    };
    const auto eve=later_install("day-23");
    const auto last=later_install("day-24");
    CheckExtendedPenultimate(eve,game/"savedata"/"UCJS10002000",false,visits);
    CheckExtendedLastDay(last,eve/"savedata"/"UCJS10002000",visits);
    const int result=CheckDepartedRoom(last);
    if(!result && visits) visits->Report();
    return result;
}
