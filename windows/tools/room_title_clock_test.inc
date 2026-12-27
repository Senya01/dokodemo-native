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
        rest(4);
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
            if (!enter_room) return;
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
            return;
        }

        const auto acknowledge=[&] {
            action(circle,confirm);
            Require(menu(2) && !boot.Title().overwrite_requested(),"Blocked Continue dispatched another action");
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
            rest(11);
            Require(menu(2) && !boot.Title().overwrite_requested() && boot.DepartureEvents().empty(),
                    "Acknowledging the clock notice did not return to Continue");
            ++notices;
            unchanged();
        };
        acknowledge();
        if (!replacement) return;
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
    };

    run(earlier,earlier,true,true,false);
    run(equal,equal,true,false,false);
    run(later,earlier,true,false,false);
    run(earlier,later,false,false,false);
    run(later,later,false,false,true);
    std::cout<<"Title clock earlier/equal/later, 2 changes before validation, notices="<<notices
             <<", text pixels="<<ink<<", declined="<<declined<<", character selection="<<carousel
             <<", Continue="<<continues<<", empty room="<<departed<<", slot unchanged before entry\n";
    return 0;
}
