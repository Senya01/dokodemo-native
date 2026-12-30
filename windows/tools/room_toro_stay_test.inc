#include "room_session_controls.inc"
#include "room_sender_camera_test.inc"

void SaveLinkedFirstDay(const std::filesystem::path& install, std::uint8_t day=3, unsigned actor=0,
                        bool report_opening=false) {
    using namespace dokodemo::gameplay;
    const auto slot=install/"savedata"/"UCJS10002000";
    Require(!std::filesystem::exists(slot.parent_path()),"A new stay requires an empty installation");
    const std::array<std::uint8_t,16> date{0xea,0x07,11,0,day,0,12};
    auto boot=std::make_unique<BootToDisplay>();
    Require(boot->Initialize() && boot->InitializeClock(date,168) &&
            boot->MountDataArchive(install/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP") && boot->PrepareTitle(),
            "Could not start a new stay");
    std::shared_ptr<const RoomScriptVisits> greeting;
    VerifyStartupRoom(*boot,actor,false,report_opening?&greeting:nullptr);
    // Keep only commands through the pause after the first room activity.
    // The following System save can trigger additional script dispatches.
    if(report_opening) {
        Require(greeting && !greeting->program.empty(),"Missing introduction trace");
        ending_program::ObservedProgram seen;
        ending_program::RecordProgram(seen,*greeting);
        std::cout<<"Opening commands actor "<<actor<<' '<<greeting->program.size()<<'\n';
        ending_program::roster_sweep::WriteCommands(seen,actor,ending_program::roster_sweep::Profile::opening);
    }
    unsigned saves=0;
    const auto step=[&](unsigned buttons=0) {
        if (!boot->AdvanceTitle(buttons))
            throw std::runtime_error(boot->SaveReadBoundary()?boot->SaveReadBoundary():"First room update failed");
        for (const auto& entry : boot->DepartureEvents()) {
            const std::string_view name=entry.name;
            if (name=="system-save-written") ++saves;
            if (name=="system-save-unavailable")
                throw std::runtime_error(entry.text.empty()?"New stay save failed":entry.text.front());
        }
    };
    SaveLinkedStayRoom(*boot,step,saves);
    const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{});
    const auto own=RoomSaveOwners::FromActorGraph(saved.actor);
    Require(saved.profile.ReadProfile().actor==actor && saved.profile.ReadProfile().player.text()=="AKI" &&
            saved.profile.MainDiaryCount()==1 && own.day_words[0].children.at(0).word==0x20000001u &&
            (own.progress_flags[0].children.at(0).word&7)==1,"The new protected slot has the wrong day-one state");
    if (actor) std::cout<<"Linked stay adopted actor "<<actor<<" introduction 1 gift 1 diary 1 saves "<<saves<<std::endl;
    else std::cout<<"Linked stay adopted Toro, finished the introduction and saved day 1 through System\n";
}

void AdvanceLinkedStayDays(const std::filesystem::path& install,int from,int through) {
    using namespace dokodemo::gameplay;
    const auto slot=install/"savedata"/"UCJS10002000";
    for (int day=from+1;day<=through;++day) {
        const auto request=ReadRetailSlot(slot);
        const auto saved=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
        const auto before=RoomSaveOwners::FromActorGraph(saved.actor);
        auto clock=saved.profile.SavedAt();
        AdvanceTestDate(clock);
        clock[1]=0;
        clock[2]=53;
        clock[3]=14;
        ResumeDayRoom room(install,saved,clock);
        room.Start(day-1,day);
        Require(!room.scheduled && ReadRetailSlot(slot)==request,"A regular stay day replayed a scene or wrote without input");
        if (day==2) room.RevealDiary();
        room.Save();
        const auto resumed=DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{});
        const auto after=RoomSaveOwners::FromActorGraph(resumed.actor);
        Require(room.saves==1 && !room.scheduled && resumed.profile.SavedAt()==clock &&
                after.day_words[0].children.at(0).word==0x20000000u+unsigned(day) &&
                after.day_words[1].children.at(0).word==before.day_words[1].children.at(0).word+1440u &&
                after.progress_flags[0].children.at(0).word==before.progress_flags[0].children.at(0).word,
                "Daily System save lost its midnight or replayed flags");
        std::cout<<"Linked stay day "<<day<<" resumed, started ASC "<<*room.room.first_activity()<<" and saved\n";
    }
}

void CrossLinkedMidnight(const std::filesystem::path& install) {
    using namespace dokodemo::gameplay;
    const auto slot=install/"savedata"/"UCJS10002000";
    Require(!std::filesystem::exists(slot),"Cold startup should restore the missing slot");
    const std::array<std::uint8_t,16> date{0xea,0x07,11,0,30,0,23,0,59,0,59};
    auto boot=std::make_unique<BootToDisplay>();
    Require(boot->Initialize() && boot->InitializeClock(date,168) &&
            boot->MountDataArchive(install/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP") && boot->PrepareTitle(),
            "Could not cold-start the recovered protected slot");
    Require(boot->Title().title_complete() && std::filesystem::is_directory(slot),
            "Recovered slot did not load directly into the room");
    const auto backup=install/"recovered-before-midnight";
    std::filesystem::copy(slot,backup,std::filesystem::copy_options::recursive);
    const auto request=ReadRetailSlot(slot);
    const auto before=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    const auto original=RoomSaveOwners::FromActorGraph(before.actor);
    Require(before.profile.SavedAt()==RetailSaveProfile::Calendar{0,0,0,12,30,11,2026} &&
            original.day_words[0].children.at(0).word==0x20000001u,
            "Recovered the wrong generation before midnight");

    unsigned restores=0, clears=0, saves=0;
    const auto step=[&](unsigned key=0) {
        if (!boot->AdvanceTitle(key))
            throw std::runtime_error(boot->SaveReadBoundary()?boot->SaveReadBoundary():"Midnight crossing update failed");
        for (const auto& event:boot->DepartureEvents()) {
            const std::string_view name=event.name;
            if (name=="room-load-restored") {
                Require(event.values.at(0).second==1 && event.values.at(1).second==1,
                        "Cold recovery did not restore day one before midnight");
                ++restores;
            }
            if (name=="diary-staging-clear") ++clears;
            if (name=="system-save-written") ++saves;
            if (name=="system-save-unavailable")
                throw std::runtime_error(event.text.empty()?"Midnight save failed":event.text.front());
            Require(name!="scheduled-room-event" && name!="gift-received",
                    "The rollover replayed an introduction or started a scheduled scene");
        }
    };
    for (unsigned i=0;i<1800 && !boot->RoomActivity().started_command;++i) step();
    Require(restores==1 && clears==0 && boot->RoomActivity().started_command,
            "Restored pre-midnight room did not start an activity");
    const auto serial=boot->RoomActivity().serial;
    auto next=boot->Calendar();
    AdvanceTestDate(next);
    next[1]=next[2]=next[3]=0;
    Require(next==RetailSaveProfile::Calendar{0,0,0,0,1,12,2026},"Incorrect test midnight");
    boot->SetUpdateCalendar(next);
    for (unsigned i=0;i<1800 && !(clears && boot->RoomActivity().serial>serial &&
             boot->RoomActivity().started_command);++i) step();
    Require(restores==1 && clears==1 && boot->RoomActivity().serial>serial &&
            boot->RoomActivity().started_command && !saves && ReadRetailSlot(slot)==request,
            "The active room failed to cross midnight without writing a slot");

    OpenLinkedStayMenu(*boot,step);
    const auto rest=[&](unsigned ticks) { while (ticks--) step(); };
    const auto press=[&](unsigned key) { step(); step(key); rest(16); };
    rest(30);
    press(0x40); press(0x40);
    Require(boot->RoomTeaching().menu_cursor==3,"Restored game cannot select the notebook");
    press(0x2000); rest(30); press(0x40); press(0x40);
    Require(boot->Notebook().menu_column==2,"Restored game cannot select the diary");
    press(0x2000);
    for (unsigned i=0;i<1800 && !boot->Notebook().list_ready;++i) step();
    Require(boot->Notebook().resource==12 && boot->Notebook().list_ready,"Diary did not open after midnight");
    if (boot->Notebook().selection==1) press(0x80);
    for (unsigned i=0;i<1800 && !boot->Notebook().detail;++i) step();
    Require(boot->Notebook().detail && boot->Notebook().selection==0,
            "The first day's diary did not reveal after midnight");
    press(0x4000);
    for (unsigned i=0;i<1800 && boot->Notebook().visible;++i) step();
    Require(!boot->Notebook().visible,"Diary did not return to the room");
    rest(40);
    SaveLinkedStayRoom(*boot,step,saves);
    const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(saved.actor);
    const auto previous_page=before.profile.FirstDayDiary();
    const auto page=saved.profile.FirstDayDiary();
    Require(saved.profile.SavedAt()==next && after.day_words[0].children.at(0).word==0x20000002u &&
            after.day_words[1].children.at(0).word==original.day_words[1].children.at(0).word+1440u &&
            after.progress_flags[0].children.at(0).word==original.progress_flags[0].children.at(0).word &&
            previous_page && page && page->revealed && page->date==previous_page->date && page->text==previous_page->text,
            "System save did not preserve the diary and the new registered day");
    std::cout<<"Cold recovery reached the room on November 30; the running room crossed\n"
                "December 1, opened the previous diary page and saved day 2 through System\n";
}

#include "room_companion_stay_test.inc"

// Keep the visit, inventory, vocabulary and diary produced by the eleven
// days of player lessons. The later chapters consume the six files from the
// preceding System save or automatic departure save, with no graph edits.
namespace earned_stay {
constexpr unsigned total_words=daily*11+2;

void CheckLateSnapshot(const std::filesystem::path& slot,unsigned day,unsigned actor,bool departed=false) {
    const auto saved=DecodeTestSlot(ReadRetailSlot(slot));
    const auto& profile=saved->profile;
    const auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    const auto first=profile.ReadProfile();
    Require(first.actor==actor && day>=12 && day<=24,"Expected the selected actor's late stay");
    if (day==12) CheckProgress(profile,owners,day,total_words);
    Require(profile.FarewellFlag()==unsigned(day>=14),"Incorrect GAME75 flag on the extended route");
    const auto adopted=Midnight(first.adopted_at);
    const auto now=Midnight(profile.SavedAt());
    const unsigned limit=day==24?0:day>=14?24:14;
    const unsigned flags=day==24?63:day>=23?31:day>=14?15:day==13?3:1;
    const unsigned pages=day==24?6:day>=14?5:4;
    const unsigned count=owners.contact_count.children.at(0).word;
    const unsigned actual_flags=owners.progress_flags[0].children.at(0).word&63;
    const unsigned actual_limit=owners.progression_words[0].children.at(0).word;
    std::cout<<"Earned snapshot actor "<<actor<<" day "<<day<<" flags "<<actual_flags<<" contacts "
             <<(count&0x0fffffffu)<<" pages "<<profile.MainDiaryCount()<<" limit "
             <<(actual_limit&0x0fffffffu)<<std::endl;
    // 1B34 sets the live room day to -1 when reentering with a zero stay.
    // Its last registered midnight is still the calendar date of the farewell.
    const auto midnight = adopted+(day-1)*1440;
    const auto day_value = owners.day_words[0].children.at(0).word;
    if(departed)
        std::cout<<"After Continue actor "<<actor<<" farewell day "<<day<<" active "
                 <<(day_value==0x2fffffffu ? -1 : int(day_value&0x0fffffffu))
                 <<" elapsed "<<(now-midnight)/1440<<std::endl;
    Require(now==midnight && (departed ? day==24 && day_value==0x2fffffffu : day_value==0x20000000u+day) &&
            owners.day_words[1].children.at(0).word==(0x30000000u|midnight) &&
            actual_flags==flags && actual_limit==0x20000000u+limit && profile.MainDiaryCount()==pages,
            "The late stay lost a day, scene, diary page or earned limit");
    const auto contacts = total_words + (day==12 ? 1u : day==13 ? 2u : day<23 ? 3u : 4u);
    Require(count==0x20000000u+contacts,
            "An unexpected contact count reached the farewell");
    const auto& rows=owners.dictionary.children.at(0).children;
    unsigned matches=0;
    for (unsigned index=0;index<rows.size();++index) {
        const auto& fields=rows[index].children.at(0).children;
        const bool eligible=(fields.at(0).word&0x30u)==0x20u;
        matches+=eligible;
        if(index<first_row || index>=first_row+total_words) continue;
        const auto serial=index-first_row;
        const auto text=Spelling(serial);
        const auto learned=std::min(12u,2+serial/daily);
        const unsigned minute=learned<=4?43+std::min(serial%daily+1,10u):53;
        const auto registered=adopted+(learned-1)*1440+14*60+minute;
        Require(eligible && fields.at(1).text==text && fields.at(2).text==text &&
                fields.at(3).word==0x20000004 && fields.at(5).word==(0x20000000u|registered) &&
                fields.at(7).word==0x20010000,"A later scene lost a learned word or its registration");
    }
    Require(rows.size()==700 && matches==total_words,"The extension changed the eligible word count");
}
} // namespace earned_stay

int CheckEarnedChapter(const std::filesystem::path& install,unsigned day,unsigned actor=0) {
    namespace fs=std::filesystem;
    Require(day>=13 && day<=24,"Late stay day out of range");
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto donor=install/"previous"/slot.filename();
    earned_stay::CheckLateSnapshot(day>=23?donor:slot,day-1,actor);
    if(day==13) {
        // Every companion uses its own event 2 dialogue and Kuro response.
        if (actor) companion_stay::PlayPenultimate(install,slot,actor);
        else CheckPenultimateSlot(install,slot,false,true);
    } else if(day==14) {
        Require(fs::create_directory(donor.parent_path()),"Expected a new pre-farewell copy");
        fs::copy(slot,donor,fs::copy_options::recursive);
        CheckFinalDaySlot(install,donor,StayBranch::earned_and_save);
    } else if(day<=22) {
        AdvanceLinkedStayDays(install,day-1,day);
    } else if(day==23) {
        CheckExtendedPenultimate(install,donor,true);
    } else {
        CheckExtendedLastDay(install,donor);
    }
    earned_stay::CheckLateSnapshot(slot,day,actor);
    std::cout<<"Earned story actor "<<actor<<" day "<<day<<" words "<<earned_stay::total_words
             <<" previous "<<day-1<<" complete 1\n";
    return 0;
}

int CheckEarnedContinue(const std::filesystem::path& install,unsigned actor=0) {
    // A separate process receives only the six files produced by GAME75.
    const auto slot=install/"savedata"/"UCJS10002000";
    earned_stay::CheckLateSnapshot(slot,24,actor);
    CheckDepartedRoom(install);
    earned_stay::CheckLateSnapshot(slot,24,actor,true);
    return 0;
}

int CheckCalendarSeam(const std::filesystem::path& install, std::string_view phase) {
    namespace fs=std::filesystem;
    if (phase=="seed") {
        SaveLinkedFirstDay(install,30);
    } else if (phase=="midnight") {
        CrossLinkedMidnight(install);
    } else if (phase=="finish") {
        AdvanceLinkedStayDays(install,2,12);
        const auto slot=install/"savedata"/"UCJS10002000";
        CheckPenultimateSlot(install,slot,false,true);
        const auto baseline=install/"pre-farewell"/slot.filename();
        Require(fs::create_directory(baseline.parent_path()),"Farewell baseline requires a new directory");
        fs::copy(slot,baseline,fs::copy_options::recursive);
        return CheckFinalDaySlot(install,baseline);
    } else if (phase=="continue") {
        return CheckDepartedRoom(install,false,true);
    } else {
        throw std::invalid_argument("Unknown calendar seam phase");
    }
    return 0;
}

void CheckLinkedReplacement(const std::filesystem::path& install, unsigned actor) {
    using namespace dokodemo::gameplay;
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto prior=ReadRetailSlot(slot);
    const auto completed=DecodeRetailUtilityRequest(prior,RetailSaveProfile{});
    const auto old=completed.profile.ReadProfile();
    const auto sender=completed.profile.ReadLetterSender();
    Require(completed.profile.FarewellFlag()==1 && old.actor==0 && sender && sender->actor==old.actor && sender->nickname==old.nickname.text() &&
            old.nickname.text()!="NEXT" && sender->player==old.player.text() && sender->player=="AKI",
            "The completed stay did not record its letter sender");
    auto calendar=completed.profile.SavedAt();
    AdvanceTestDate(calendar);
    calendar[1]=calendar[2]=0;
    calendar[3]=12;
    std::array<std::uint8_t,16> date{};
    for (unsigned i=0;i<6;++i) {
        date[2*i]=static_cast<std::uint8_t>(calendar[6-i]);
        date[2*i+1]=static_cast<std::uint8_t>(calendar[6-i]>>8);
    }
    auto boot=std::make_unique<BootToDisplay>();
    Require(boot->Initialize() && boot->InitializeClock(date,168) &&
            boot->MountDataArchive(install/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP") && boot->PrepareTitle(),
            "Could not reopen the completed stay for replacement");
    VerifyStartupRoom(*boot,actor,true,nullptr,old.player.text());
    Require(ReadRetailSlot(slot)==prior,"The replacement modified the completed stay before System save");
    unsigned saves=0;
    const auto step=[&](unsigned buttons=0) {
        if (!boot->AdvanceTitle(buttons))
            throw std::runtime_error(boot->SaveReadBoundary()?boot->SaveReadBoundary():"Replacement room update failed");
        for (const auto& entry:boot->DepartureEvents()) {
            const std::string_view name=entry.name;
            if (name=="system-save-written") ++saves;
            if (name=="system-save-unavailable")
                throw std::runtime_error(entry.text.empty()?"Replacement save failed":entry.text.front());
        }
    };
    SaveLinkedStayRoom(*boot,step,saves);
    boot.reset();
    const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{});
    const auto active=saved.profile.ReadProfile();
    const auto retained=saved.profile.ReadLetterSender();
    Require(active.player.text()==old.player.text() && active.gender==old.gender &&
            active.packed_birthday==old.packed_birthday && active.blood==old.blood &&
            active.phone.text()==old.phone.text(),
            "Replacement System save changed inherited player fields");
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    Require(saved.profile.FarewellFlag()==0 && active.actor==actor && active.nickname.text()=="NEXT" && active.player.text()=="AKI" &&
            retained && retained->actor==sender->actor && retained->nickname==sender->nickname &&
            retained->player==sender->player && saved.profile.MainDiaryCount()==1 &&
            owners.day_words[0].children.at(0).word==0x20000001u &&
            (owners.progress_flags[0].children.at(0).word&7)==1,
            "The replacement lost its first day or previous companion");
    std::cout<<"After departure sender 0 replacement "<<actor<<" new name 1 retained 1 day 1 saves "<<saves<<'\n';
}

int CheckToroLinkedStay(const std::filesystem::path& install) {
    namespace fs=std::filesystem;
    SaveLinkedFirstDay(install);
    CheckSenderCamera(install,install/"savedata"/"UCJS10002000",false);
    AdvanceLinkedStayDays(install,1,12);
    const auto checkpoint=install/"savedata"/"UCJS10002000";
    ending_program::Visits visits{0};
    CheckPenultimateSlot(install,checkpoint,false,true,&visits);

    const auto prepare_branch=[&](const char* name,const fs::path& previous={}) {
        const auto branch=install/name;
        Require(fs::create_directory(branch),"The ending branch needs a fresh directory");
        fs::copy(install/"assets",branch/"assets",fs::copy_options::recursive|fs::copy_options::create_hard_links);
        if (!previous.empty()) {
            fs::create_directory(branch/"savedata");
            fs::copy(previous,branch/"savedata"/"UCJS10002000",fs::copy_options::recursive);
        }
        return branch;
    };
    const auto ordinary=prepare_branch("ordinary",checkpoint);
    CheckFinalDaySlot(ordinary,checkpoint,StayBranch::ordinary,&visits);
    CheckDepartedRoom(ordinary,false,true);
    std::cout<<"Linked normal ending completed and cold Continue returned to the empty room\n";

    const auto extension=prepare_branch("extension",checkpoint);
    CheckFinalDaySlot(extension,checkpoint,StayBranch::extend_and_save,&visits);
    CheckExtendedReturn(extension/"cold-extension",&visits);
    AdvanceLinkedStayDays(extension,14,22);
    const auto eve=prepare_branch("day-23");
    CheckExtendedPenultimate(eve,extension/"savedata"/"UCJS10002000",true,&visits);
    const auto last=prepare_branch("day-24");
    CheckExtendedLastDay(last,eve/"savedata"/"UCJS10002000",&visits);
    CheckDepartedRoom(last,false,true);
    std::cout<<"Linked extended ending completed and cold Continue returned to the empty room\n";
    CheckLinkedReplacement(ordinary,0);
    CheckLinkedReplacement(last,1);
    CheckSenderCamera(ordinary,ordinary/"savedata"/"UCJS10002000",true);
    CheckSenderCamera(last,last/"savedata"/"UCJS10002000",true);
    visits.Report();
    return 0;
}
