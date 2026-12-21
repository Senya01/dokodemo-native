void AdvanceTestDate(dokodemo::gameplay::RetailSaveProfile::Calendar& calendar) {
    using dokodemo::gameplay::ProfileMonthDays;
    if (++calendar[4]<=unsigned(ProfileMonthDays(calendar[6],calendar[5]))) return;
    calendar[4]=1;
    if (++calendar[5]<=12) return;
    calendar[5]=1;
    ++calendar[6];
}

int CheckDepartedRoom(const std::filesystem::path& install, bool expired=false, bool linked=false) {
    using namespace dokodemo::gameplay;
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto request=ReadRetailSlot(slot);
    const auto saved=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    Require(owners.progression_words[0].children.at(0).word==0x20000000 &&
            (owners.progress_flags[0].children.at(0).word&7)==(expired?3u:7u),"Expected a completed stay slot");
    auto now=saved.profile.SavedAt();
    now[3]=15;
    now[2]=1;
    if (!IsLoadedTitleClockCurrent(saved.profile,now)) AdvanceTestDate(now);
    std::array<std::uint8_t,16> date{};
    for (unsigned i=0;i<6;++i) {
        date[2*i]=static_cast<std::uint8_t>(now[6-i]);
        date[2*i+1]=static_cast<std::uint8_t>(now[6-i]>>8);
    }
    auto instance=std::make_unique<BootToDisplay>();
    auto& boot=*instance;
    Require(boot.Initialize() && boot.InitializeClock(date,168) &&
            boot.MountDataArchive(install/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP") &&
            boot.PrepareTitle(),"Could not boot the protected farewell slot");
    const auto step=[&](unsigned buttons=0) {
        if (!boot.AdvanceTitle(buttons))
            throw std::runtime_error(boot.SaveReadBoundary()?boot.SaveReadBoundary():"Departed room update failed");
    };
    for (unsigned i=0;i<670 && boot.Title().menu_variant()!=2;++i) step();
    Require(boot.Title().interactive() && boot.Title().menu_variant()==2,"Missing slot selection");
    for (unsigned i=0;i<12;++i) step();
    step(0x2000);
    bool departed=false, drawn=false;
    for (unsigned i=0;i<160 && !drawn;++i) {
        step();
        for (const auto& e:boot.DepartureEvents()) {
            if (std::string_view(e.name)=="departed-room") departed=true;
            if (std::string_view(e.name)=="view" && e.values.at(0).second==0) drawn=true;
        }
    }
    Require(departed && drawn && boot.Title().title_complete(),"Saved stay did not open the empty room");
    step(0x2000);
    step();
    Require(!boot.RoomConversation().running && !boot.RoomActivity().serial,
            "The empty room started a new contact or activity");
    std::vector<std::uint32_t> before, after;
    Require(boot.Screen().CopyPixels(before),"Cannot copy the empty room");
    const auto wait=[&](unsigned ticks) { while (ticks--) step(); };
    const auto press=[&](unsigned buttons) { step(buttons); step(); };
    press(0x20);
    wait(14);
    Require(boot.RoomTeaching().menu_open && boot.RoomTeaching().menu_cursor==0 &&
            boot.Screen().CopyPixels(after) && before!=after,"Restricted menu did not draw");
    press(0x40);
    Require(boot.RoomTeaching().menu_cursor==1,"Restricted menu did not select the notebook");
    press(0x2000);
    wait(25);
    press(0x40);
    press(0x2000);
    for (unsigned i=0;i<145 && !boot.Notebook().list_ready;++i) step();
    Require(boot.Notebook().list_ready && boot.Notebook().resource==8,"The empty room did not open the word memo");
    const auto actor=saved.profile.ReadProfile().actor;
    const auto& word=owners.dictionary.children.at(0).children.at(163).children.at(0).children;
    if (actor>=1 || linked) press(0x80);
    else for (int tab=2;tab<=5;++tab) press(0x20);
    auto note=boot.Notebook();
    const auto rows=note.count;
    for (unsigned i=1;i<rows && note.row!=163;++i) {
        press(0x40);
        note=boot.Notebook();
    }
    if ((actor>=2 || linked) && word.at(1).text.empty()) {
        Require(note.tab==13 && note.count==0,"The empty room gained a new word");
    } else {
        Require(!word.at(1).text.empty() && note.row==163 && note.written==word.at(1).text &&
                note.reading==word.at(2).text,"The notebook in the empty room lost the learned word");
    }
    press(0x4000);
    wait(80);
    press(0x20);
    wait(14);
    press(0x10);
    Require(boot.RoomTeaching().menu_cursor==3,"Restricted menu does not have the source four rows");
    press(0x2000);
    wait(25);
    press(0x40);
    press(0x40);
    press(0x2000);
    for (unsigned i=0;i<200 && boot.Title().title_complete();++i) step();
    Require(!boot.Title().title_complete() && !boot.RoomTeaching().menu_open,
            "The empty room did not return to the title");
    const auto updated=ReadRetailSlot(slot);
    const auto after_save=DecodeRetailUtilityRequest(updated,RetailSaveProfile{});
    const auto after_owners=RoomSaveOwners::FromActorGraph(after_save.actor);
    Require(SelectLoadedBootRoute(after_save.profile,now)==LoadedBootRoute::title_11 &&
            after_owners.dictionary.word==owners.dictionary.word &&
            EncodeKscSaveGraph(after_owners.dictionary.children.at(0))==EncodeKscSaveGraph(owners.dictionary.children.at(0)) &&
            after_owners.progression_words[0].children.at(0).word==0x20000000,
            "Returning from the empty room changed its slot mode, word data or stay");
    std::cout<<"Continue opened the departed room and word memo, then returned to the title\n";
    return 0;
}
