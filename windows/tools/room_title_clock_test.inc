// Compare the actual title scanout with the full-opacity FONT.XFT strokes.
// The counts and widths come from the three BOOT strings, before drawing
// over the live title actors. Partial coverage depends on the background.
unsigned CheckTitleClockText(const std::filesystem::path& install,
                             const dokodemo::gameplay::BootToDisplay& boot) {
    using namespace dokodemo::gameplay;
    const auto title=install/"assets/game/title";
    const auto font=RoomFont(install);
    // 31548 centers the 20x5 TRC at (240,136). Node 22 adds back the
    // 14-pixel panel margin, then the scanout truncates (80,78.5).
    constexpr int left=80, top=78;
    std::vector<std::uint8_t> plane(surface);
    std::vector<std::uint32_t> screen;
    Require(boot.Screen().CopyPixels(screen) && screen.size()==480u*272u,"Clock notice was not drawn");
    constexpr unsigned widths[]{308,128,309,79,184}, strokes[]{856,368,919,195,190};
    std::ifstream input(title/"clock-prompt.txt",std::ios::binary);
    std::string line;
    unsigned total=0;
    for (unsigned row=0;row<5;++row) {
        Require(std::getline(input,line) && MeasureUiText(line,font)==float(widths[row]),
                "Wrong wrap or missing button hint in the clock notice");
        const int y=top+int(row)*23;
        DrawConfirmationText(line,left,y,1.f,font,plane,0);
        unsigned hits=0;
        for (int v=y;v<y+16;++v) for (int u=left;u<left+320;++u) {
            const auto* rgb=plane.data()+4*(v*512+u);
            if (rgb[0]!=85 || rgb[1]!=47 || rgb[2]!=13) continue;
            Require(screen[v*480+u]==0xff552f0du,"Clock notice text did not reach the scanout");
            ++hits;
        }
        Require(hits==strokes[row],"Wrong clock notice glyphs");
        total+=hits;
    }
    Require(!std::getline(input,line) && input.eof(),"Unexpected extra clock notice row");
    return total;
}

// The wrapper supplies an isolated asset mount. Only the copy in the
// two newly created directories below changes location.
void CheckTitleSlotChanges(const std::filesystem::path& install,
                           const dokodemo::gameplay::RetailSaveProfile::Calendar& later) {
    using namespace dokodemo::gameplay;
    namespace fs=std::filesystem;
    const auto volume=install/"menu-volume";
    const auto held=volume/"held"/"UCJS10002000", live=volume/"savedata"/"UCJS10002000";
    const auto input=install/"savedata"/"UCJS10002000";
    Require(fs::canonical(volume)==fs::canonical(install)/"menu-volume" &&
            fs::create_directories(held) && fs::create_directory(live.parent_path()),
            "Expected a new disposable title volume");
    for (const auto& file:fs::directory_iterator(input)) {
        Require(file.is_regular_file() && fs::copy_file(file.path(),held/file.path().filename()),
                "Cannot stage disposable title files");
    }
    const auto bytes=ReadRetailSlot(input);
    const auto options=DecodeTestSlot(bytes)->profile.Options();
    const auto transfer=[&](const fs::path& from,const fs::path& to) {
        Require(!fs::exists(to) && ReadRetailSlot(from)==bytes,"Unexpected title slot before move");
        fs::rename(from,to);
        Require(!fs::exists(from) && ReadRetailSlot(to)==bytes,"Moved the wrong title slot");
    };
    std::array<std::uint8_t,16> date{};
    for (unsigned i=0;i<6;++i) {
        date[2*i]=std::uint8_t(later[6-i]);
        date[2*i+1]=std::uint8_t(later[6-i]>>8);
    }
    constexpr unsigned circle=0x2000;
    unsigned rooms=0, fresh=0, first=0, second=0, withdrawn=0;
    enum class Change { arrive, disappear, arrive_then_withdraw };
    for (const auto change:{Change::arrive,Change::disappear,Change::arrive_then_withdraw}) {
        const bool gone=change==Change::disappear, early=change==Change::arrive_then_withdraw;
        if (gone) transfer(held,live);
        const auto initial=unsigned(fs::exists(live));
        const auto start=first, menu=second;
        unsigned queries=0;
        auto instance=std::make_unique<BootToDisplay>([&](const fs::path& root) -> std::uintmax_t {
            Require(root==volume && ++queries==1,"Unexpected free space query on a populated mount");
            return gone || early ? 0 : 800u*1024u;
        });
        auto& boot=*instance;
        const auto& title=boot.Title();
        Require(boot.Initialize() && boot.InitializeClock(date,168) &&
                boot.MountDataArchive(volume/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP"),"Title volume setup");
        boot.SetUpdateCalendar(later);
        Require(boot.PrepareTitle() && !boot.SaveReadBoundary() && title.boot_notice_requested()==early &&
                queries==unsigned(!gone) && boot.Options().values==(gone?options:RoomOptionsSnapshot{}.values),
                "Incorrect first slot read");
        const auto step=[&](unsigned buttons=0) {
            Require(boot.AdvanceTitle(buttons) && !boot.SaveReadBoundary(),"Slot change blocked the title");
        };
        // One arrival carries Circle from boot. The other gets a fresh
        // press on the first update after Continue has been drawn.
        const unsigned boot_buttons=change==Change::arrive ? circle : 0u;
        for (unsigned i=0;i<24;++i) step(boot_buttons);
        if (gone) transfer(live,held); else transfer(held,live);
        if (early) {
            Require(title.boot_notice_requested(),"A new file dismissed the first warning");
            step(circle);
            for (unsigned i=0;i<20 && title.boot_notice_requested();++i) step();
            Require(!title.boot_notice_requested(),"Cannot confirm the first warning");
            ++first;
        }
        for (unsigned i=0;i<620 && !(gone ? title.interactive() : title.menu_variant()==2);++i)
            step(boot_buttons);
        if (gone) for (unsigned i=0;i<28;++i) step();
        const auto selected=title.menu_variant();
        Require(title.panel()==0 && title.interactive() && title.menu_variant()==(gone?1u:2u) &&
                !title.space_notice_requested() && !title.replacing_slot() && queries==1 &&
                boot.Options().values==(gone?RoomOptionsSnapshot{}.values:options),"Stale title slot or options");
        if (early) {
            // Continue uses the result that 3409C already consumed.
            transfer(live,held);
            ++withdrawn;
        }
        const auto present=unsigned(fs::exists(live));
        if (boot_buttons) {
            step(circle);
            Require(title.interactive() && title.menu_variant()==2 && !title.bgm_fade_requested() &&
                    !title.clock_notice_requested() && !boot.RequestedEffects(),
                    "A held boot button activated Continue");
            step(); // release before a fresh press
        }
        step(circle);
        if (gone) {
            Require(title.space_notice_requested() && !title.boot_notice_requested() &&
                    !title.overwrite_requested(),"An empty volume kept the old Continue command");
            ++second;
            for (unsigned i=0;i<18;++i) step();
            step(circle);
            for (unsigned i=0;i<180 && !(title.panel()==2 && title.interactive());++i) step();
            Require(title.panel()==2 && title.interactive() && !title.replacing_slot() &&
                    !fs::exists(live),"A missing slot still requested replacement");
            ++fresh;
        } else {
            Require(!title.interactive() && title.bgm_fade_requested() && boot.RequestedEffects()==(1u<<4),
                    "Fresh Continue did not start its transition on this update");
            unsigned entries=0, views=0;
            for (unsigned i=0;i<160;++i) {
                step(circle);
                Require(!title.bgm_fade_requested() && !boot.RequestedEffects(),"Continue fired twice");
                for (const auto& event:boot.DepartureEvents()) {
                    if (std::string_view(event.name)=="departed-room") ++entries;
                    if (std::string_view(event.name)=="view" && event.values.at(0).second==0) ++views;
                }
            }
            Require(entries==1 && views==1 && title.title_complete() && !title.clock_notice_requested() &&
                    !title.overwrite_requested(),"Staged Continue did not open exactly one empty room");
            ++rooms;
            if (!early) transfer(live,held);
        }
        Require(queries==1 && ReadRetailSlot(held)==bytes && !fs::exists(live),
                "Unexpected disk access after the menu read");
        std::cout<<"Title mount initial "<<initial<<" choice "<<selected<<" present "<<present
                 <<" warnings "<<first-start<<' '<<second-menu<<" room "<<int(title.title_complete())<<'\n';
    }
    Require(rooms==2 && fresh==1 && first==1 && second==1 && withdrawn==1,"Incomplete slot changes");
    std::cout<<"Title slot changes rooms "<<rooms<<" new "<<fresh<<" boot "<<first
             <<" menu "<<second<<" withdrawn "<<withdrawn<<'\n';
}

int CheckTitleClock(const std::filesystem::path& install) {
    using namespace dokodemo::gameplay;
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto bytes=ReadRetailSlot(slot);
    const auto saved=DecodeTestSlot(bytes);
    const auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    Require(owners.progression_words[0].children.at(0).word==0x20000000 &&
            (owners.progress_flags[0].children.at(0).word&7)==7,"Expected a completed stay for the title clock");
    const auto timestamps=[&] {
        std::map<std::filesystem::path,std::filesystem::file_time_type> result;
        for (const auto& entry:std::filesystem::directory_iterator(slot))
            result.emplace(entry.path(),entry.last_write_time());
        return result;
    };
    const auto original=timestamps();
    const auto unchanged=[&] {
        Require(ReadRetailSlot(slot)==bytes && timestamps()==original,"The title wrote to the existing slot");
    };

    using Calendar=RetailSaveProfile::Calendar;
    const auto equal=saved->profile.SavedAt();
    auto earlier=equal, later=equal;
    if (!--earlier[4]) {
        if (!--earlier[5]) { earlier[5]=12; --earlier[6]; }
        earlier[4]=unsigned(ProfileMonthDays(earlier[6],earlier[5]));
    }
    // A single 30 Hz tick must already pass 344EC.
    constexpr unsigned radix[]{30,60,60,24};
    for (unsigned i=0;i<4;++i) {
        if (++later[i]<radix[i]) break;
        later[i]=0;
        if (i==3) AdvanceTestDate(later);
    }
    Require(SelectLoadedBootRoute(saved->profile,earlier)==LoadedBootRoute::clock_notice &&
            SelectLoadedBootRoute(saved->profile,equal)==LoadedBootRoute::title_11 &&
            SelectLoadedBootRoute(saved->profile,later)==LoadedBootRoute::title_11,
            "Expected the completed profile's three cold title routes");
    constexpr unsigned circle=0x2000, cross=0x4000, right=0x20, left=0x80, down=0x40;
    constexpr unsigned confirm=1u<<4, move=1u<<6, open=1u<<10, close=1u<<11;
    unsigned notices=0, ink=0, declined=0, carousel=0, continues=0, departed=0;
    const auto run=[&](const Calendar& initial,const Calendar& finish,bool expect_notice,
                       bool replacement,bool enter_room) {
        const auto stamp=[&](const Calendar& clock) {
            return clock==earlier ? "earlier" : clock==equal ? "equal" : "later";
        };
        const unsigned prior=notices;
        const auto report=[&](const char* last) {
            std::cout<<"Title validation "<<stamp(initial)<<' '<<stamp(finish)
                     <<" notices "<<notices-prior<<" reached "<<last<<'\n';
        };
        auto instance=std::make_unique<BootToDisplay>();
        auto& boot=*instance;
        std::array<std::uint8_t,16> date{};
        for (unsigned i=0;i<6;++i) {
            date[2*i]=std::uint8_t(initial[6-i]);
            date[2*i+1]=std::uint8_t(initial[6-i]>>8);
        }
        Require(boot.Initialize() && boot.InitializeClock(date,168) &&
                boot.MountDataArchive(install/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP"),
                "Cannot mount the title clock fixture");
        boot.SetUpdateCalendar(initial);
        Require(boot.PrepareTitle() && !boot.SaveReadBoundary() && !boot.Title().title_complete() &&
                boot.Options().values==saved->profile.Options(),"The clock stopped a verified cold title read");
        const auto step=[&](unsigned buttons=0) {
            if (!boot.AdvanceTitle(buttons))
                throw std::runtime_error(boot.SaveReadBoundary()?boot.SaveReadBoundary():"Title clock update failed");
        };
        const auto rest=[&](unsigned ticks) { while (ticks--) step(); };
        const auto action=[&](unsigned buttons,unsigned effects) {
            step(buttons);
            Require(boot.RequestedEffects()==effects,"Wrong action or duplicate cue in the title clock path");
        };
        const auto menu=[&](unsigned variant) {
            return boot.Title().panel()==0 && boot.Title().interactive() &&
                   boot.Title().menu_variant()==variant && !boot.Title().replacing_slot() &&
                   !boot.Title().bgm_fade_requested() && !boot.Title().title_complete();
        };
        for (unsigned i=0;i<670 && boot.Title().menu_variant()!=2;++i) step();
        Require(menu(2),"Continue did not appear after the second slot read");
        // 3409C has returned, 341A8/34244 still owns the next update.
        boot.SetUpdateCalendar(finish);
        if (initial==later && expect_notice) {
            // Moving off Continue consumes a simultaneous fresh Circle.
            action(down|circle,move);
            Require(menu(3) && !boot.Title().overwrite_requested(),"Validation lost direction priority");
            action(0,0);
            action(down,move);
            action(0,0);
        } else if (initial!=equal) {
            rest(4);
        } // Equality exercises a blocked Continue on the first visible choice.
        Require(menu(2) && !boot.SaveReadBoundary() && boot.Options().values==saved->profile.Options(),
                "The title lost its saved profile or options at clock validation");
        unchanged();
        if (!expect_notice) {
            if (!enter_room) boot.SetUpdateCalendar(earlier); // 33FFC still reports the ready result.
            action(circle,confirm);
            Require(boot.Title().bgm_fade_requested() && !boot.Title().interactive() &&
                    !boot.Title().overwrite_requested(),"A ready Continue did not start its transition");
            ++continues;
            unchanged();
            if (!enter_room) return report("transition");
            bool empty=false, view=false;
            for (unsigned i=0;i<160 && !view;++i) {
                step();
                for (const auto& event:boot.DepartureEvents()) {
                    if (std::string_view(event.name)=="departed-room") empty=true;
                    if (std::string_view(event.name)=="view" && event.values.at(0).second==0) view=true;
                }
            }
            Require(empty && view && boot.Title().title_complete(),"A later clock did not enter the empty room");
            ++departed;
            report("room");
            return;
        }

        const auto acknowledge=[&] {
            action(circle,confirm);
            Require(menu(2) && boot.Title().clock_notice_requested() && !boot.Title().overwrite_requested() &&
                    boot.Title().media_request()==GuiTitleMediaRequest::none,
                    "Blocked Continue did not resolve to the clock notice");
            action(circle,open);
            for (unsigned i=0;i<12;++i) action(circle,0); // Holding the opener cannot dismiss the notice.
            if (!ink) ink=CheckTitleClockText(install,boot);
            action(0,0);
            action(right,0);
            action(left,0);
            action(down,0);
            action(cross,0);
            action(0,0);
            Require(menu(2) && boot.DepartureEvents().empty(),"Clock notice let input reach the menu or room");
            action(circle,confirm|close);
            // The equal-clock case pressed Continue on its first visible update.
            // Keep the dismissal held through retirement and the first menu tick.
            for (unsigned i=0;i<11;++i) action(initial==equal ? circle : 0u,0);
            Require(menu(2) && !boot.Title().clock_notice_requested() && !boot.Title().overwrite_requested() &&
                    boot.DepartureEvents().empty(),"Acknowledging the clock notice did not return to Continue");
            if (initial==equal) {
                action(down|circle,move);
                action(circle,0);
                Require(menu(3) && !boot.Title().overwrite_requested() && !boot.Title().clock_notice_requested(),
                        "A held dismissal accepted the new row or reopened Continue");
                action(down,move);
                action(0,0);
                Require(menu(2),"Continue did not recover after the held dismissal");
            }
            ++notices;
            unchanged();
        };
        acknowledge();
        if (!replacement) return report("menu");
        boot.SetUpdateCalendar(later);
        acknowledge(); // The title retains +128 until the next media query.
        action(down,move);
        action(0,0);
        const auto ask=[&] {
            Require(menu(3),"The clock notice hid the new game choice");
            action(circle,confirm);
            action(0,open);
            rest(11);
            Require(menu(3) && boot.Title().overwrite_requested(),"Missing replacement confirmation");
        };
        ask();
        action(right,move);
        action(circle,confirm|close);
        rest(11);
        Require(menu(3) && !boot.Title().overwrite_requested(),"Declining replacement changed the title choice");
        ++declined;
        unchanged();
        ask();
        action(circle,confirm|close);
        for (unsigned i=0;i<120 && !(boot.Title().interactive() && boot.Title().panel()==2);++i) step();
        Require(boot.Title().interactive() && boot.Title().panel()==2 && boot.Title().replacing_slot() &&
                boot.DepartureEvents().empty(),"Confirmed new game did not open character selection");
        ++carousel;
        unchanged();
        report("carousel");
    };

    run(earlier,earlier,true,true,false);
    run(equal,equal,true,false,false);
    run(later,earlier,true,false,false);
    run(earlier,later,false,false,false);
    run(later,later,false,false,true);
    CheckTitleSlotChanges(install,later);
    unchanged();
    std::cout<<"Title clock earlier/equal/later, 2 changes before validation, notices="<<notices
             <<", text pixels="<<ink<<", declined="<<declined<<", character selection="<<carousel
             <<", Continue="<<continues<<", empty room="<<departed<<", slot unchanged before entry\n";
    return 0;
}
