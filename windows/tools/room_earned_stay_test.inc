// One process plays one ordinary day of the same protected stay. The menu,
// editor, dialogue and System save all run through ResumeDayRoom::Step.
namespace earned_stay {
using namespace dokodemo::gameplay;
constexpr unsigned circle=0x2000, square=0x8000, up=0x10, right=0x20, left=0x80;
constexpr unsigned first_row=163, daily=39;

// The initial SOFTKEY group has five hiragana across its first row. Four
// base-five digits give distinct spellings without a conversion candidate.
std::string Spelling(unsigned index) {
    std::string text;
    for (unsigned i=0;i<4;++i) {
        text+=char(0x82);
        text+=char(0xc8+index%5);
        index/=5;
    }
    Require(!index,"Lesson exceeded the four-key spelling range");
    return text;
}

void Tap(ResumeDayRoom& run,unsigned key) {
    run.Step(key);
    run.Step();
}

void TypeWord(ResumeDayRoom& run,const std::string& word,int menu=0) {
    const auto initial=run.room.teaching_snapshot();
    Require(initial.word_open && initial.menu_result==menu && !initial.page &&
            initial.row==1 && initial.column==1 && initial.composition.empty() &&
            initial.written.empty(),"Lesson did not open the initial SOFTKEY group");
    for (unsigned pos=1;pos<word.size();pos+=2) {
        Tap(run,circle);
        run.Rest(2); // Let the cell press animation release the picker.
        Require(run.room.teaching_snapshot().picking,"Lesson kana picker did not open");
        const unsigned digit=static_cast<unsigned char>(word[pos])-0xc8u;
        for (unsigned i=0;i<std::min(digit,5u-digit);++i) Tap(run,digit<=2?right:left);
        Tap(run,circle);
        const auto key=run.room.teaching_snapshot();
        Require(!key.picking && key.composition==word.substr(0,pos+1),"Incorrect kana in lesson draft");
    }
    Tap(run,square); // Focus DONE, commit the raw spelling, then close.
    Tap(run,square);
    const auto draft=run.room.teaching_snapshot();
    Require(draft.written==word && draft.reading==word && draft.composition.empty() &&
            draft.learned_serial==initial.learned_serial,"Incorrect or prematurely accepted lesson draft");
    Tap(run,square);
}

void Lesson(ResumeDayRoom& run,unsigned actor,unsigned index,unsigned serial) {
    constexpr unsigned entry[]{0x8dba,0x8e05,0x8e05,0x8da4,0x8d2d};
    const auto word=Spelling(index);
    const unsigned next=run.room.conversation_snapshot().serial+1;
    unsigned answers=0, activity=0;
    bool typed=false;
    run.OpenMenu();
    run.Step(circle);
    const unsigned start=run.frames;
    while (run.frames-start<12000) {
        run.Step();
        const auto state=run.room.conversation_snapshot();
        Require(!state.boundary_pc && !run.room.activity_snapshot().boundary_pc &&
                !run.scheduled && !run.saves && !run.room.return_to_title_requested(),
                "Unexpected scene or boundary during a lesson");
        if (state.serial<next) continue;
        Require(state.serial==next && state.argument==1,"Lost the direct lesson conversation");
        if (state.word_entry_interactive) {
            Require(!typed && state.topic_pc==entry[actor],"Wrong lesson or repeated editor");
            activity=run.room.activity_snapshot().serial;
            TypeWord(run,word);
            typed=true;
        } else if (state.option_count) {
            Require(typed && (state.option_count==19)==(answers==0),"Unexpected lesson question");
            // Three upward edges wrap from item 1 to 17. Take the first
            // answer to each follow-up, including the first memo explanation.
            if (!answers) for (unsigned i=0;i<3;++i) Tap(run,up);
            run.Step(circle);
            Require(run.room.conversation_snapshot().chosen_option==(answers?1:17),
                    "Lesson did not accept the requested answer");
            ++answers;
        } else if (state.completed) {
            const auto learned=run.room.teaching_snapshot();
            Require(!state.running && typed && answers>=3 && !learned.word_open &&
                    learned.learned_serial==serial && learned.learned_row==int(first_row+index) &&
                    learned.learned_written==word && learned.learned_reading==word,
                    "Lesson did not commit exactly one new word");
            run.Until([&]{
                const auto asc=run.room.activity_snapshot();
                return asc.serial>activity && asc.started_command && asc.inputs.scene==0;
            },"No new home activity after a lesson",6400);
            return;
        }
    }
    throw std::runtime_error("Lesson did not return to the room");
}

unsigned Midnight(const RetailSaveProfile::Calendar& date) {
    return dokodemo::recovered::CalendarScalar7C660(dokodemo::recovered::CalendarRecord689B8(
        {int(date[6]),int(date[5]),int(date[4]),0,0}));
}

void CheckProgress(const RetailSaveProfile& profile,const RoomSaveOwners& owners,unsigned day,unsigned words) {
    const auto adopted=profile.ReadProfile().adopted_at;
    const auto midnight=Midnight(profile.SavedAt());
    Require(midnight==Midnight(adopted)+(day-1)*1440 &&
            owners.day_words[0].children.at(0).word==0x20000000u+day &&
            owners.day_words[1].children.at(0).word==(0x30000000u|midnight) &&
            owners.progression_words[0].children.at(0).word==0x2000000e &&
            (owners.progress_flags[0].children.at(0).word&7)==1,"Wrong ordinary stay day or adoption clock");
    // The completed introduction counts once. Each accepted new lesson
    // then contributes one G59CC contact and one row matching CT286A.
    Require(owners.contact_count.children.at(0).word==0x20000001u+words,
            "Cumulative contacts differ from the introduction and completed lessons");
    const auto& rows=owners.dictionary.children.at(0).children;
    Require(rows.size()==700,"Wrong room dictionary size");
    unsigned matches=0;
    for (unsigned row=0;row<rows.size();++row) {
        const auto& fields=rows[row].children.at(0).children;
        const bool counted=(fields.at(0).word&0x30u)==0x20u;
        if (counted) ++matches;
        if (row<first_row || row>=first_row+words) continue;
        const unsigned index=row-first_row;
        const auto text=Spelling(index);
        Require(counted && fields.at(0).word>>28==2 && fields.at(1).text==text && fields.at(2).text==text &&
                fields.at(3).word==0x20000004 && fields.at(7).word==0x20010000,
                "Saved lesson flags, spelling, reading, length or category changed");
        if (day>=2 && index>=daily*(day-2)) {
            const unsigned serial=index-daily*(day-2)+1;
            const unsigned minute=day<=4 ? 43+std::min(serial,10u) : 53;
            Require(fields.at(5).word==(0x20000000u|(midnight+14*60+minute)),
                    "Lesson registration did not use today's room clock");
        }
    }
    Require(matches==words,"Unexpected eligible word count in the saved dictionary");
    const auto first=profile.FirstDayDiary();
    Require(first && (day==1 || first->revealed) &&
            first->date==std::array<unsigned,3>{adopted[6],adopted[5],adopted[4]} &&
            profile.MainDiaryCount()==std::min(day,4u),"Wrong dated diary bank for the earned stay");
}

void CheckDiary(const ResumeDayRoom& run,const RoomSaveOwners& after,const RetailSaveProfile& prior,
                const RetailSaveProfile& saved,unsigned day,unsigned lessons) {
    const bool due=day<=4;
    const auto& timer=after.message_counter.children.at(0).children;
    const auto& staged=after.diary_staging.children.at(0);
    Require(timer.at(0).word==0x20000000u+lessons-(due?10u:0u) &&
            timer.at(3).word==after.day_words[1].children.at(0).word+14*60+53 &&
            run.calendar_diaries.size()==unsigned(due),"Unexpected diary timer or staged page count");
    // Day 2 reveals the original page. All earlier entries, including their
    // dates and illustrations, otherwise survive each System save unchanged.
    constexpr unsigned base=0x114, stride=0xdc;
    const unsigned skip=day==2?1u:0u;
    Require(std::memcmp(prior.bytes().data()+base+skip,saved.bytes().data()+base+skip,
                        stride*prior.MainDiaryCount()-skip)==0,"A previous diary page changed");
    if (!due) {
        Require(!staged.children.at(1).word,"Stale calendar diary after the midnight reset");
        return;
    }
    Require(EncodeKscSaveGraph(staged)==run.calendar_diaries.front(),
            "Saved diary staging differs from the contact callback");
    // Verify that GAME71 also populated the physical row in bank zero.
    const auto* row=saved.bytes().data()+base+(day-1)*stride;
    const auto read=[row](unsigned offset) {
        unsigned value=0;
        for (unsigned i=0;i<4;++i) value|=unsigned(row[offset+i])<<(8*i);
        return value;
    };
    const auto& text=staged.children.at(2).text;
    const auto id=read(4);
    Require(staged.children.at(1).word==(0x20000000u|id) &&
            (after.used_diaries.children.at(0).children.at(id/28).word&(1u<<(id%28))) &&
            !text.empty() && text.size()<0xc8 &&
            std::memcmp(row+8,text.c_str(),text.size()+1)==0 &&
            read(0xd0)==run.calendar[6] && read(0xd4)==run.calendar[5] && read(0xd8)==run.calendar[4],
            "The calendar entry did not reach today's main diary row");
}
} // namespace earned_stay

int CheckEarnedStayDay(const std::filesystem::path& install,unsigned day,
                       std::optional<unsigned> expected_actor={}) {
    using namespace dokodemo::gameplay;
    Require(day>=2 && day<=12,"Earned stay expects an ordinary day from 2 through 12");
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto original=ReadRetailSlot(slot);
    const auto saved=DecodeTestSlot(original);
    const auto profile=saved->profile.ReadProfile();
    Require(profile.actor<5,"Unknown actor in the earned stay slot");
    Require(!expected_actor || profile.actor==*expected_actor,"Wrong companion in the incoming lesson slot");
    const auto before=RoomSaveOwners::FromActorGraph(saved->actor);
    const unsigned previous=earned_stay::daily*(day-2);
    const unsigned lessons=earned_stay::daily+(day==12?2u:0u);
    earned_stay::CheckProgress(saved->profile,before,day-1,previous);
    auto clock=saved->profile.SavedAt();
    AdvanceTestDate(clock);
    clock[1]=0;
    clock[2]=day<=4?43:53;
    clock[3]=14;
    auto run=std::make_unique<ResumeDayRoom>(install,*saved,clock);
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    if (!run->keyboard->LoadSoftkey(install/"assets/game/title",error)) throw std::runtime_error(error);
    run->Start(int(day)-1,int(day));
    Require(!run->scheduled && !run->room.teaching_snapshot().learned_serial,
            "Expected a fresh ordinary day without a scheduled scene");
    if (day==2) run->RevealDiary();
    for (unsigned i=0;i<lessons;++i) {
        // G59C7 needs ten contacts and ten minutes on each of three dates.
        // Keep the remaining lessons inside the same minute of the test clock.
        if (day<=4 && i<10) ++run->calendar[2];
        try {
            earned_stay::Lesson(*run,profile.actor,previous+i,i+1);
        } catch (const std::exception& e) {
            const auto state=run->room.conversation_snapshot();
            std::cerr<<"Earned stay actor "<<profile.actor<<" day "<<day<<" lesson "<<previous+i+1
                     <<" frame "<<run->frames<<" topic "<<std::hex<<state.topic_pc<<" message "<<state.message_pc
                     <<" boundary "<<state.boundary_pc<<" activity boundary "<<run->room.activity_snapshot().boundary_pc
                     <<std::dec<<" options "<<state.option_count<<" error "<<e.what()<<std::endl;
            throw;
        }
        Require(run->calendar_diaries.size()==unsigned(day<=4 && i>=9),
                "Calendar diary was not staged exactly on the tenth lesson");
    }
    Require(!run->saves && !run->scheduled && run->restored==1 && run->clears==1 &&
            ReadRetailSlot(slot)==original,"The ordinary stay changed storage before System save");
    run->Save();
    const auto written=ReadRetailSlot(slot);
    const auto stored=DecodeTestSlot(written);
    const auto current=stored->profile.ReadProfile();
    const auto after=RoomSaveOwners::FromActorGraph(stored->actor);
    Require(run->saves==1 && written!=original && stored->profile.SavedAt()==run->calendar &&
            current.actor==profile.actor && current.nickname.bytes==profile.nickname.bytes &&
            current.player.bytes==profile.player.bytes && current.adopted_at==profile.adopted_at &&
            after.contact_count.children.at(0).word==before.contact_count.children.at(0).word+lessons,
            "System save changed the profile, clock or earned contact increment");
    earned_stay::CheckProgress(stored->profile,after,day,previous+lessons);
    earned_stay::CheckDiary(*run,after,saved->profile,stored->profile,day,lessons);
    std::cout<<"Earned stay actor "<<profile.actor<<" day "<<day<<" lessons "<<lessons
             <<" contacts "<<(after.contact_count.children.at(0).word&0x0fffffffu)
             <<" words "<<previous+lessons<<" pages "<<stored->profile.MainDiaryCount()
             <<" frames "<<run->frames<<" saves "<<run->saves<<std::endl;
    return 0;
}
