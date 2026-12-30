// Activated only by the two-process archive check on an isolated installation.
int CheckMemorySlot(const std::filesystem::path& install,bool writing) {
    using namespace dokodemo::gameplay;
    constexpr unsigned up=0x10,right=0x20,down=0x40,left=0x80,circle=0x2000,cross=0x4000;
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto original=ReadRetailSlot(slot);
    const auto state=DecodeRetailUtilityRequest(original,RetailSaveProfile{});
    const auto before=RoomSaveOwners::FromActorGraph(state.actor);
    const unsigned actor=state.profile.ReadProfile().actor;
    Require(actor==0 && state.profile.FirstDayDiary() && state.profile.MainDiaryCount()>0 &&
            RoomMemories::HasArchive(state.profile)!=writing,"Use the departed Toro save with a diary");
    // The title room uses separate list modes for reading and archiving.
    // Test the controller boundary on a copy of the slot this process loaded.
    auto sample=std::make_unique<RetailSaveProfile>(state.profile);
    std::string first_slot;
    for(unsigned duration=1;duration<=37;++duration) {
        DirectionRepeats room;
        for(unsigned n=0;n<duration;++n) room.Tick(down);
        RoomMemories list;
        list.Open(*sample,writing,down,room.samples());
        const auto initial=sample->bytes();
        const auto touch=[&](unsigned button,bool open=true) {
            Require(!list.Step(*sample,button,open),"A direction copied the diary");
            const float y=60.f*list.selection()-list.snapshot().scroll;
            Require(y>=0.f && y+60.f<=180.f,"Selected archive slot clipped during navigation");
        };
        for(unsigned n=0;n<10;++n) touch(down,n==9);
        Require(list.ready() && !list.selection() && list.archive_mode()==writing,"Wrong archive opening");
        touch(down);
        Require(list.selection()==unsigned(duration%2==0),"First archive repeat lost the room phase");
        first_slot.push_back(list.selection()?'1':'2');
        touch(down);
        Require(list.selection()==1,"Missing archive repeat");
        for(unsigned n=0;n<44;++n) touch(down);
        Require(list.selection()==9,"Held Down wrapped the archive list");
        touch(0);
        touch(down);
        Require(!list.selection(),"Fresh Down did not wrap");
        touch(0);
        touch(up);
        Require(list.selection()==9 && !list.confirming() && !list.turning_page() && sample->bytes()==initial,
                "Selecting a slot changed diary data");
    }
    std::cout<<"First move archive "<<writing<<' '<<first_slot<<'\n';
    std::cout<<"Input memories writing "<<writing<<" holds 37\n";
    auto now=state.profile.SavedAt();
    now[3]=15;
    now[2]=1;
    if (!IsLoadedTitleClockCurrent(state.profile,now)) AdvanceTestDate(now);
    std::array<std::uint8_t,16> date{};
    for (unsigned i=0;i<6;++i) {
        date[2*i]=static_cast<std::uint8_t>(now[6-i]);
        date[2*i+1]=static_cast<std::uint8_t>(now[6-i]>>8);
    }
    const auto instance=std::make_unique<BootToDisplay>();
    auto& boot=*instance;
    Require(boot.Initialize() && boot.InitializeClock(date,168) &&
            boot.MountDataArchive(install/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP") && boot.PrepareTitle(),
            "Archive could not boot");
    unsigned entered=0,copies=0,requests=0,writes=0,openings=0;
    const auto step=[&](unsigned buttons=0) {
        if (!boot.AdvanceTitle(buttons))
            throw std::runtime_error(boot.SaveReadBoundary()?boot.SaveReadBoundary():"Archive update failed");
        for (const auto& event:boot.DepartureEvents()) {
            const std::string_view name=event.name;
            if (name=="departed-room") ++entered;
            if (name=="memories-copied") {
                constexpr int expected[]{1,10,1};
                Require(writing && copies<3 && event.values.at(0).second==expected[copies],"Wrong diary destination");
                ++copies;
            }
            if (name=="archive-save-request") {
                Require(writing && copies==3 && !requests && event.values.at(1).second==9,"Unexpected archive save");
                ++requests;
            }
            if (name=="archive-save-written") {
                Require(requests==1 && !writes && event.values.at(1).second==0x40000,"Incomplete archive save");
                ++writes;
            }
            Require(name!="archive-save-unavailable","Unexpected archive save error");
        }
    };
    const auto until=[&](auto predicate,unsigned limit,const char* message) {
        for (unsigned i=0;i<limit && !predicate();++i) step();
        Require(predicate(),message);
    };
    const auto wait=[&](unsigned ticks){while(ticks--) step();};
    const auto key=[&](unsigned buttons){step(buttons);step();};
    const auto pixels=[&] {
        std::vector<std::uint32_t> rgb;
        Require(boot.Screen().CopyPixels(rgb) && rgb.size()==480u*272u,"Memory frame not rendered");
        return rgb;
    };
    const auto open=[&](bool archive) {
        key(right);
        wait(14);
        Require(boot.RoomTeaching().menu_open && boot.RoomTeaching().menu_cursor==0,"Restricted menu missing");
        if (!archive) {
            key(down);
            key(circle);
            wait(25);
            key(up);
            Require(boot.Notebook().menu_column==3,"Restricted notebook lost its archive row");
        }
        key(circle);
        until([&]{return boot.Notebook().resource==13 && boot.Notebook().list_ready;},160,
              "Diary archive did not open");
        const auto note=boot.Notebook();
        Require(note.visible && !note.detail && note.archive_write==archive && note.count==10 &&
                note.selection==0 && note.archive_slot==1,"Archive opened the wrong page");
        ++openings;
    };
    const auto close=[&] {
        key(cross);
        wait(82);
        Require(!boot.Notebook().visible && boot.Title().title_complete() &&
                !boot.RoomConversation().running && !boot.RoomActivity().serial,
                "Archive failed to return to the empty room");
    };
    const auto overwrite=[&](bool yes) {
        key(circle);
        until([&]{return boot.Notebook().overwrite_choice==0;},50,"Missing archive overwrite question");
        const auto first=pixels();
        if (!yes) {
            key(right);
            Require(boot.Notebook().overwrite_choice==1 && first!=pixels(),"Missing negative option");
        }
        key(circle);
        until([&]{return boot.Notebook().list_ready;},50,"Archive prompt did not return");
    };
    until([&]{return boot.Title().menu_variant()==2;},670,"Missing continue command");
    wait(12);
    key(circle);
    until([&]{return entered==1 && boot.Title().title_complete();},180,"Missing departed room");
    wait(85);
    open(false);
    const auto list=pixels();
    if (writing) {
        key(circle);
        Require(boot.Notebook().archive_actor==-1 && !boot.Notebook().detail &&
                boot.Notebook().list_ready && list==pixels(),"Empty memory allowed a selection");
        close();
        open(true);
        Require(list!=pixels(),"Missing archive mode title");
        key(circle);
        Require(copies==1 && boot.Notebook().archive_actor==int(actor) &&
                boot.Notebook().archive_entries==state.profile.MainDiaryCount(),"Missing copied rows");
        key(up);
        Require(boot.Notebook().selection==9 && boot.Notebook().archive_actor==-1,"No wrap to slot ten");
        key(circle);
        Require(copies==2 && boot.Notebook().archive_slot==10,"Slot ten copy failed");
        std::cout<<"Visible focus archive slot "<<boot.Notebook().archive_slot<<" copies "<<copies<<std::endl;
        key(down);
        Require(boot.Notebook().archive_slot==1,"No wrap to the first slot");
        overwrite(false);
        Require(copies==2,"Negative answer copied a memory");
        overwrite(true);
        Require(copies==3 && !writes && ReadRetailSlot(slot)==original,"Archive wrote before closing");
        close();
        Require(writes==1 && requests==1,"Expected a single save on close");
        const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{});
        const auto after=RoomSaveOwners::FromActorGraph(saved.actor);
        const auto& base=state.profile.bytes();
        const auto& result=saved.profile.bytes();
        constexpr unsigned at=0x114, size=0x1834;
        for (unsigned index=1;index<=10;++index) {
            const auto used=index==1 || index==10;
            const auto expected=used?result.data()+at:base.data()+at+index*size;
            Require(std::equal(expected,expected+size,result.data()+at+index*size),
                    "Archive changed the wrong owner or wrote a partial bank");
        }
        Require(RoomMemories::HasArchive(saved.profile) && saved.profile.FirstDayDiary() &&
                saved.profile.FirstDayDiary()->revealed &&
                EncodeKscSaveGraph(before.dictionary.children.at(0))==
                EncodeKscSaveGraph(after.dictionary.children.at(0)) &&
                after.progression_words[0].children.at(0).word==0x20000000 &&
                SelectLoadedBootRoute(saved.profile,now)==LoadedBootRoute::title_11,
                "Archive lost the original diary or changed the departed room");
        std::cout<<"Archive write menus "<<openings<<" copies "<<copies<<" slots 1 10 refused 1 accepted 1"
                 <<" unchanged 8 bytes "<<2*size<<" event 9 saves "<<writes<<"\n";
    } else {
        unsigned pages=0;
        for (const int index:{1,10}) {
            if (index==10) { key(up); wait(70); }
            const auto label=boot.Notebook();
            Require(label.archive_actor==int(actor) && label.archive_slot==index &&
                    label.archive_entries==state.profile.MainDiaryCount() &&
                    label.written==state.profile.ReadProfile().nickname.text(),"Archive label lost its owner");
            key(circle);
            const auto ready=[&]{return boot.Notebook().list_ready && boot.Notebook().detail;};
            until(ready,125,"Could not open a saved diary");
            const auto page=boot.Notebook();
            Require(page.selection==0 && page.archive_photo==12 && page.count==state.profile.MainDiaryCount() &&
                    page.written==state.profile.FirstDayDiary()->text && list!=pixels(),
                    "The first archive page differs from the original");
            ++pages;
            key(left);
            Require(ready() && boot.Notebook().selection==0,"The first page wrapped");
            for (unsigned i=1;i<page.count;++i) {
                key(right);
                until(ready,125,"Could not turn a diary page");
                Require(boot.Notebook().selection==int(i) && boot.Notebook().archive_photo>=0,
                        "Archive page order changed");
                ++pages;
            }
            key(right);
            Require(ready() && boot.Notebook().selection==int(page.count)-1,"The last page wrapped");
            key(cross);
            until([&]{return boot.Notebook().list_ready && !boot.Notebook().detail;},125,
                  "Detail did not return to the archive list");
            Require(boot.Notebook().archive_slot==index,"Archive lost its selection");
        }
        close();
        open(true);
        overwrite(false);
        close();
        Require(!copies && !requests && !writes && ReadRetailSlot(slot)==original,
                "Read or declined overwrite wrote a save");
        std::cout<<"Archive cold menus "<<openings<<" slots 1 10 pages "<<pages
                 <<" retained 2 copies 0 saves 0\n";
    }
    return 0;
}
