// One launch consumes only the preceding day's protected slot. The title,
// room and scheduled callbacks own all decisions and all writes.
namespace companion_stay {
using namespace dokodemo::gameplay;
namespace fs=std::filesystem;
constexpr std::uint8_t first_date=3;

// Event 2 starts with the shared Kuro visit. Its first reply leads to a
// different motion and dialogue body in each script. At 14:53 the date
// comparison takes the "tomorrow" branch throughout the conversation.
struct PenultimateScene {
    unsigned invitation, first, last, motion, choices;
};
constexpr PenultimateScene scenes[]{
    {0x67161,0x5b084,0x5b3fe,277,5},  // Robo includes one of three reaction procedures at 9FD8.
    {0x63084,0x5fc63,0x605aa,278,12},
    {0x67297,0x63b08,0x63f87,279,5},
    {0x6709b,0x62ae1,0x62f2b,277,2},
};

void PlayPenultimate(const fs::path& install,const fs::path& slot,unsigned actor) {
    const auto request=ReadRetailSlot(slot);
    const auto saved=DecodeTestSlot(request);
    auto clock=saved->profile.SavedAt();
    AdvanceTestDate(clock);
    ResumeDayRoom run(install,*saved,clock);
    const auto& scene=scenes[actor-1];
    unsigned buttons=0, choices=0, returns=0, cues=0, confirms=0;
    bool offered=false;
    std::vector<int> navigation, records, companion, primary;
    std::set<unsigned> messages;
    for (unsigned tick=0;tick<10000 && !(returns && run.room.first_activity());++tick) {
        const auto held=std::exchange(buttons,0u);
        run.Step(held);
        const auto talk=run.room.conversation_snapshot();
        if (talk.message_revealed) messages.insert(talk.message_pc);
        for (const auto& sound:run.room.requested_effects()) {
            if (sound.bank!=5 || !sound.scaled) continue;
            if (sound.group==1 && sound.sequence==8 && sound.volume==96) ++cues;
            if (!choices && sound.group==0 && sound.sequence==4 && sound.volume==128) ++confirms;
        }
        for (const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            if (name=="scheduled-room-event" || name=="scheduled-room-return") {
                Require(event.values.at(0).second==2 && event.values.at(1).second==13,
                        "Wrong calendar callback on the penultimate day");
                if (name=="scheduled-room-return") ++returns;
            } else if (name=="scheduled-navigation") {
                navigation.push_back(event.values.at(0).second);
            } else if (name=="scheduled-actor-selection") {
                records.push_back(event.values.at(0).second);
            } else if (name=="scheduled-actor-command") {
                const int command=event.values.at(0).second;
                (event.values.at(1).second?companion:primary).push_back(command);
                if (command==79) offered=true;
            } else if (name=="scheduled-room-choice") {
                Require(event.values.at(0).second==2,"Unexpected penultimate answer menu");
                ++choices;
            }
        }
        // Confirm only a live invitation or an interactive answer menu.
        const bool invite=offered && !choices && navigation.size()==1 && tick%4==0;
        if (!held && (invite || talk.option_count)) buttons=0x2000;
    }
    std::cout<<"Companion visit actor "<<actor<<" day "<<run.day<<" event 2 callbacks "<<run.scheduled
             <<" choices "<<choices<<" returns "<<returns<<" cues "<<cues<<" confirms "<<confirms
             <<" frames "<<run.frames<<std::endl;
    Require(run.previous==12 && run.day==13 && run.restored==1 && run.clears==1 && run.scheduled==1 &&
            returns==1 && choices==scene.choices && cues==1 && confirms==1 && navigation==std::vector<int>{1,0} &&
            messages.count(scene.invitation) && messages.count(scene.first) && messages.count(scene.last),
            "The companion's penultimate invitation or dialogue was incomplete");
    Require(records==std::vector<int>{1,0,1,0,1,0,1,0} && companion==std::vector<int>{280,39,281,282} &&
            std::find(primary.begin(),primary.end(),276)!=primary.end() &&
            std::find(primary.begin(),primary.end(),int(scene.motion))!=primary.end() &&
            run.room.introduction_finished() && run.room.first_activity() && !run.saves &&
            ReadRetailSlot(slot)==request,"The two actors did not finish their visit before System save");
    run.Save();
    Require(run.saves==1 && run.scheduled==1,"Expected one System save after the penultimate visit");
}

struct Keepsakes {
    AcceptedProfile profile;
    std::string first_page;
    std::vector<std::uint8_t> inventory;
};

Keepsakes CheckSlot(const fs::path& slot,unsigned actor,unsigned day,bool departed=false) {
    const auto saved=DecodeTestSlot(ReadRetailSlot(slot));
    const auto& profile=saved->profile;
    const auto adopted=profile.ReadProfile();
    const auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    const auto now=profile.SavedAt();
    const auto first=profile.FirstDayDiary();
    const bool finished=day==14;
    const unsigned limit=finished?0:14;
    const unsigned contacts=day<13?1:2;
    const unsigned flags=finished?7:day==13?3:1;
    const auto midnight=earned_stay::Midnight(adopted.adopted_at)+(day-1)*1440;
    const unsigned active=departed?0x2fffffffu:0x20000000u+day;
    Require(adopted.actor==actor && !adopted.nickname.text().empty() && adopted.player.text()=="AKI" &&
            adopted.adopted_at==RetailSaveProfile::Calendar{0,0,0,12,first_date,11,2026} &&
            earned_stay::Midnight(now)==midnight && now[3]==(departed?15u:day==1?12u:14u) &&
            now[2]==(departed?1u:finished?59u:day==1?0u:53u) &&
            owners.day_words[0].children.at(0).word==active &&
            owners.day_words[1].children.at(0).word==(0x30000000u|midnight),
            "The adopted actor, registered midnight or saved clock changed");
    Require((owners.progress_flags[0].children.at(0).word&63)==flags &&
            owners.progression_words[0].children.at(0).word==0x20000000u+limit &&
            owners.contact_count.children.at(0).word==0x20000000u+contacts &&
            owners.dictionary.children.at(0).children.at(163).children.at(0).children.at(1).text.empty() &&
            SelectLoadedBootRoute(profile,now)==(finished?LoadedBootRoute::title_11:LoadedBootRoute::resume_15),
            "Unexpected stay limit, event flags, contacts, lesson or boot route");
    const auto sender=profile.ReadLetterSender();
    Require(profile.FarewellFlag()==unsigned(finished),"Incorrect GAME75 flag on the ordinary route");
    Require(finished ? sender && sender->actor==actor && sender->nickname==adopted.nickname.text() &&
                       sender->player==adopted.player.text() : !sender,
            "The letter sender must first appear with the farewell save");
    Require(first && first->revealed==(day>1) && first->date==std::array<unsigned,3>{2026,11,first_date} &&
            profile.MainDiaryCount()==(finished?2u:1u),"Incorrect first page or number of diary entries");
    const auto& rows=owners.inventory.children.at(0).children;
    const auto& gift=rows.at(0).children.at(0).children;
    const auto date=dokodemo::recovered::CalendarBcdDate68FE0(int(earned_stay::Midnight(adopted.adopted_at)));
    Require(rows.size()==RoomInventory::slot_count && gift.at(0).word>>28==2 && !gift.at(1).text.empty() &&
            gift.at(4).word==(0x20000000u|date) &&
            std::none_of(rows.begin()+1,rows.end(),[](const auto& row) {
                return row.children.at(0).children.at(0).word!=0;
            }),"The introductory gift or its registration date did not survive");
    return {adopted,first->text,EncodeKscSaveGraph(owners.inventory.children.at(0))};
}

int Play(const fs::path& install,unsigned actor,unsigned day,bool revisit=false,bool report_opening=false) {
    Require(actor>=1 && actor<=std::size(scenes) && day>=1 && day<=14 && (!revisit || day==14),
            "Expected a companion numbered 1 to 4 and a day from 1 to 14");
    const auto slot=install/"savedata"/"UCJS10002000";
    std::optional<Keepsakes> before;
    if (day>1) before=CheckSlot(slot,actor,revisit?day:day-1);
    if (day==1) {
        SaveLinkedFirstDay(install,first_date,actor,report_opening);
    } else if (day<=12) {
        AdvanceLinkedStayDays(install,int(day)-1,int(day));
    } else if (day==13) {
        PlayPenultimate(install,slot,actor);
    } else if (!revisit) {
        // CheckFinalDaySlot compares the closing transition and the protected
        // write against an untouched local copy of this installation's input.
        const auto original=install/"before-farewell"/slot.filename();
        Require(fs::create_directory(original.parent_path()),"Expected a fresh farewell installation");
        fs::copy(slot,original,fs::copy_options::recursive);
        CheckFinalDaySlot(install,original,StayBranch::ordinary);
    } else {
        CheckDepartedRoom(install,false,true);
    }
    const auto after=CheckSlot(slot,actor,day,revisit);
    if (before) {
        const auto& old=before->profile;
        const auto& next=after.profile;
        Require(old.nickname.bytes==next.nickname.bytes && old.player.bytes==next.player.bytes &&
                old.gender==next.gender && old.packed_birthday==next.packed_birthday &&
                old.blood==next.blood && old.phone.bytes==next.phone.bytes &&
                before->first_page==after.first_page && before->inventory==after.inventory,
                "The System or farewell save changed the profile, first diary or gift");
    }
    std::cout<<"Companion stay actor "<<actor<<" day "<<day<<" active "<<(revisit?-1:int(day))
             <<" save "<<(revisit?"title":day==14?"farewell":"system")<<" gift 1 diary "<<(day==14?2:1)<<std::endl;
    return 0;
}
} // namespace companion_stay
