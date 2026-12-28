// Keep the first word if the player leaves the second editor blank.
// A topic can quote either word, or save the first one in a contact note
// while displaying the second. Inline strings are separate from messages.
void CheckUsagiEditors(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                       const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned star=(1<<6)|1|(1<<17)|(1<<14)|(1<<19)|(1<<21);
    struct Word { int category,kind,preference,yes,asked; };
    struct Pair { unsigned rank,entry,finish; Word first,second; };
    constexpr Pair pairs[]{
        {152,0x3edae,0x3ef66,{1,18,132,star,star},{1,18,528,0,192}},
        {151,0x3ef8a,0x3f171,{1,18,132,star,star},{1,18,528,0,192}},
        {188,0x3a007,0x3a1d9,{32768,2,66,128,128},{1,18,66,128,128}},
        {164,0x3ccaf,0x3ce95,{1024,4,132,2,2},{1,34,66,2,2}},
        {192,0x39591,0x3985b,{512,2,66,128,128},{}},
    };
    const std::string first="\x82\xdd\x82\xb3",second="\x82\xe4\x82\xe8";
    unsigned answers=0,lessons=0,notes=0,returns=0;
    for(const auto& item:pairs) {
        const bool pet=item.rank==192;
        // Two celebrity questions, a joke and a song each have two editors.
        // The pet question has one, with separate follow-ups for owners.
        for(unsigned mode=0;mode<(pet?5u:3u);++mode) {
            const bool owner=pet && mode>=2;
            const unsigned written=pet?(mode!=1 && mode!=4):2-mode;
            auto talk=base;
            const auto trace=talk_sweep::Track(talk,true);
            Counts totals;
            Paths path{Draws::zero,false,false};
            auto list=talk.fallback_list();
            const auto count=list.CandidateCount();
            Check(list.Consume(item.rank)==item.entry,"Unexpected editor question");
            auto state=std::make_unique<ReturnedVisit>();
            TopicProbe visit;
            if(written) visit.entries.push_back(first);
            if(written==2) visit.entries.push_back(second);
            if(written<(pet?1u:2u)) visit.entries.emplace_back();
            if(pet || item.rank==164) path.quiz_choices={2};
            for(unsigned editor=0;editor<visit.entries.size();++editor) {
                path.quiz_choices.push_back(3);
                if(editor>=written) break;
                if(pet || (item.rank==164 && !editor)) path.quiz_choices.push_back(2);
                else if(item.rank==188 && !editor) path.quiz_choices.push_back(2);
                else {
                    if(item.rank==188) path.quiz_choices.push_back(3);
                    if(item.rank!=164) path.quiz_choices.push_back(8);
                    path.quiz_choices.insert(path.quiz_choices.end(),{8,4,2,5});
                }
            }
            if(owner && written) path.quiz_choices.push_back(2);
            Answers choices(path.quiz_choices.size());
            if(pet && !owner) choices.front()=1;
            if(pet && mode==3) choices.back()=1;
            RunPath(std::move(talk),actor,font,2,count,item.rank,item.entry,path,choices,totals,
                    nullptr,state.get(),&visit);
            const auto& words=state->talk.vocabulary();
            Check(totals.direct==1 && totals.accepted==choices.size() &&
                  state->talk.learned_word_serial()==written && !words.HasField(163+written,0),
                  "Missing editor return or cancelled row still present");
            for(unsigned i=0;i<written;++i) {
                const auto row=163+i;
                const auto& text=visit.entries[i];
                auto expected=i?item.second:item.first;
                if(owner) expected.yes=expected.asked=130;
                Check(words.FindWritten(text)==int(row) && words.FieldText(row,2)==text &&
                      words.FieldInt(row,7)==expected.category && words.FieldInt(row,8)==expected.kind &&
                      words.FieldInt(row,12)==expected.preference && words.FieldInt(row,14)==expected.yes &&
                      words.FieldInt(row,15)==expected.asked,"Wrong word or traits after Usagi's questions");
            }
            const auto bank=state->talk.ContactHistoryTables();
            const unsigned saved=item.rank==188?unsigned(written==2):item.rank==164?unsigned(written>0):written;
            const auto& cells=bank[0].children.at(0).children;
            Check(cells.size()==5,"Wrong contact note capacity");
            for(unsigned i=0;i<cells.size();++i) {
                const auto& note=cells[i];
                if(i<saved) Check(note.word==0x60000000 && note.text.find(visit.entries[i])!=std::string::npos,
                                  "Missing taught word in a contact note");
                else Check(note.text.empty(),"A cancelled or unused word left a note");
            }
            if(written) {
                if(pet) {
                    visit.Expect(owner?0x396b3:0x3985b,first);
                    if(owner) Check(visit.messages.count(mode==3?0x39753:0x396fa),"Missing pet reply");
                } else if(item.rank==188) {
                    visit.Expect(0x3a0e0,first);
                    visit.Expect(0x3a11b,first);
                    if(written==2) visit.Expect(item.finish,second);
                }
            }
            if(!pet) Check(visit.messages.count(item.finish)==(written==2),"Wrong editor conclusion");
            RecordProgram(seen,*trace);
            answers+=totals.accepted;
            lessons+=written;
            notes+=saved;
            ++returns;
        }
    }
    std::cout<<"Usagi editors topics 5 returns "<<returns<<" answers "<<answers
             <<" learned "<<lessons<<" notes "<<notes<<std::endl;
}
