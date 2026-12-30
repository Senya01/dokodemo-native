namespace capacity_test {
std::string Word(unsigned index) {
    // All keys come from the standard hiragana page. Use distinct readings
    // so the duplicate lesson path cannot replace a registration.
    constexpr unsigned keys[]{
        0xa0,0xa2,0xa4,0xa6,0xa8,0xa9,0xab,0xad,0xaf,0xb1,0xb3,
        0xb5,0xb7,0xb9,0xbb,0xbd,0xbf,0xc2,0xc4,0xc6,0xc8,0xc9
    };
    Check(index<std::size(keys)*std::size(keys),"Word fixture exhausted");
    std::string text="\x82\xc8\x82\xdc";
    for(unsigned key:{keys[index/std::size(keys)],keys[index%std::size(keys)]}) {
        text+=char(0x82);
        text+=char(key);
    }
    return text;
}

unsigned Lesson(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
            const recovered::PackageView& font,unsigned index,unsigned expected,bool cancel=false,
            unsigned category=0,const Answers* path=nullptr,const std::string& kana={},
            const std::string& converted={},TopicProbe* probe=nullptr,bool starting_opinion=false) {
    const auto serial=talk.learned_word_serial();
    const auto reading=kana.empty()?Word(index):kana;
    const auto name=converted.empty()?(kana.empty()?std::string("\x96\xbc")+reading.substr(2):kana):converted;
    Check(talk.BeginTeaching(),"Could not start the next lesson");
    unsigned editors=0,questions=0,previous=0;
    bool answered=false;
    for(unsigned t=0;t<20000 && !talk.finished();++t) {
        if(!body.Advance()) throw std::runtime_error(body.error());
        if(auto bound=talk.random_requested()) {
            Check(*bound>0,"Invalid capacity lesson draw");
            talk.SupplyRandom(0);
        }
        if(talk.word_entry_requested()) {
            Check(++editors==1,"Unexpected spelling retry");
            if(cancel) {
                Check(talk.vocabulary().FieldInt(expected,0)==1 && !talk.vocabulary().HasField(expected,1),
                      "Word was not reserved before the editor");
                // Isolate 0DBC before the enclosing contact can reset flags.
                auto released=talk.vocabulary();
                released.ReleaseWord(expected);
                for(unsigned j=0;j<19;++j)
                    Check(!released.HasField(expected,j),"Stale field after release");
                talk.FinishWordEntry("","");
            } else talk.FinishWordEntry(name,reading);
        }
        if(!talk.answer_visible()) answered=false;
        unsigned buttons=0;
        if(talk.answer_interactive() && !answered && !previous) {
            if(!questions) Check(talk.answer_options().size()==(starting_opinion?5u:19u),"Wrong lesson menu");
            const auto option=path && questions<path->size() ? path->at(questions) :
                              questions ? 0u : category ? category-1 : 16u;
            Check(option<talk.answer_options().size(),"The learned subtype offered different answers");
            if(talk.answer_cursor()==option) {
                if(probe) probe->options.push_back(talk.answer_options());
                ++questions;
                answered=true;
                buttons=0x2000;
            } else buttons=0x40;
        }
        previous=buttons;
        talk.Step(buttons,true,body.command_ready(),&font);
        if(probe && talk.message_revealed() && talk.message_pc())
            probe->messages[talk.message_pc()]=talk.text();
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Unhandled capacity PC "+std::to_string(*pc));
        if(auto cmd=talk.actor_command()) Check(body.Request(*cmd),"Unsupported capacity motion");
        body.SetMood(talk.mood());
    }
    Check(talk.finished() && !talk.ordinary_active() && talk.ordinary_source_return() && editors==1,
          "Capacity lesson did not return");
    if(cancel) {
        Check(questions==0,"Unexpected question after cancellation");
        return 0;
    }
    const auto id=talk.learned_word_row();
    const auto& v=talk.vocabulary();
    if(starting_opinion) {
        Check(expected && expected<=162 && questions==1 && talk.learned_word_serial()==serial &&
              v.FindWritten(name)==int(expected) && v.FieldText(expected,2)==reading &&
              v.FieldInt(expected,12)==0x108 && !v.HasField(163,0),"Wrong repeat rating on a starting word");
        return questions;
    }
    Check(questions && id && *id==expected && v.FieldText(*id,1)==name &&
          v.FieldText(*id,2)==reading,"Missing capacity word or return");
    if(path) Check(questions>=path->size(),"Not all subtype answers were accepted");
    if(!category) Check(questions==(index?3u:5u) && v.FieldInt(*id,7)==65536,"Missing capacity lesson type");
    return questions;
}
}

void CheckVocabularyCapacity(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                             const recovered::PackageView& font,unsigned actor) {
    constexpr unsigned unconfirmed[]{0x2931,0x29e5,0x2645,0x2522,0x25c1};
    const auto start=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,12,0}));
    auto& v=talk.vocabulary();
    const auto count=unconfirmed[actor];
    const auto saved=[&] {
        const auto pack=[](const gameplay::RoomVocabulary& dictionary) {
            return gameplay::EncodeKscSaveGraph({0x90000002u,{},
                {dictionary.DictionarySaveTable(),dictionary.QuestionSaveTable()}});
        };
        const auto bytes=pack(v);
        std::size_t used=0;
        auto tables=gameplay::DecodeKscSaveGraph(bytes.data(),bytes.size(),used);
        auto loaded=v.WithSaveTables(tables.children.at(0),tables.children.at(1));
        Check(used==bytes.size() && pack(loaded)==bytes,"Capacity changed on dictionary reload");
        v=std::move(loaded);
        return std::move(tables.children[0]);
    };
    const auto field=[](const gameplay::KscSaveValue& dictionary,unsigned row,unsigned column) {
        return dictionary.children.at(0).children.at(row).children.at(0).children.at(column).word;
    };
    v.BeginConversation();
    Check(v.Candidates(count,0,true)==0 && v.FinishLookup(0)==-1,"Expected an empty reading queue");
    const auto original=saved();
    Check(v.FieldInt(162,11)==1,"Expected initial protected row");
    for(unsigned i=0;i<437;++i) {
        // Give the second and third registrations the same minute.
        const auto now=start+(i==2?1:i);
        talk.SetCalendarMinute(now);
        const auto row=163+i;
        capacity_test::Lesson(talk,body,font,i,row);
        Check(v.FieldInt(row,5)==int(now) && v.FieldInt(row,6)==int(now),
              "Lesson timestamps did not use the room clock");
    }
    const auto full=saved();
    Check(field(full,163,5)==(0x20000000u|start) && field(full,163,6)==(0x20000000u|start),
          "Initial calendar fields must be integer minutes");
    v.BeginConversation();
    talk.SetCalendarMinute(start+437);
    const auto before=v.Candidates(count,0,true);
    Check(before==437 && v.FinishLookup(0)==163,"Incomplete full reading queue");
    const auto used=saved();
    Check(v.FieldInt(163,4)==1 && field(used,163,5)==(0x20000000u|start) &&
          field(used,163,6)==(0x30000000u|(start+437)),"Lookup changed the wrong time or type");
    v.BeginConversation();
    talk.SetCalendarMinute(start+438);
    capacity_test::Lesson(talk,body,font,437,164);
    Check(v.FieldText(163,2)==capacity_test::Word(0) && v.FieldText(164,2)==capacity_test::Word(437) &&
          v.FieldText(165,2)==capacity_test::Word(2),"Word replacement ignored last use or stable order");
    const auto after=saved();
    Check(field(after,162,0)==field(original,162,0) && field(after,600,0)==field(original,600,0),
          "Replacement crossed a row boundary");
    // The ordinary script reserves before starting the keyboard (8B03),
    // then releases that reservation on an empty result (8B2D).
    v.BeginConversation();
    talk.SetCalendarMinute(start+439);
    capacity_test::Lesson(talk,body,font,438,165,true);
    const auto cancelled=saved();
    // At the contact return, 0FD1 has written integer zero to the repeat
    // flag of every row. The vacancy and the remaining fields are NIL.
    for(unsigned j=0;j<19;++j)
        Check(field(cancelled,165,j)==(j==11?0x20000000u:0u),"Stale field on return from cancellation");
    Check(!v.HasField(165,0) && talk.learned_word_serial()==438,"Empty editor changed the serial");
    talk.SetCalendarMinute(start+440);
    capacity_test::Lesson(talk,body,font,438,165);
    const auto refilled=saved();
    Check(talk.learned_word_serial()==439 && v.FieldText(163,2)==capacity_test::Word(0),
          "Refill replaced a recently used word");
    for(unsigned i=0;i<437;++i) {
        const auto row=163+i;
        const auto word=i==1 ? 437u : i==2 ? 438u : i;
        const auto time=i==1 ? 438u : i==2 ? 440u : i;
        Check(v.FieldText(row,2)==capacity_test::Word(word) &&
              field(refilled,row,5)==(0x20000000u|(start+time)) &&
              field(refilled,row,6)==(i ? (0x20000000u|(start+time)) : (0x30000000u|(start+437))),
              "Unrelated word changed during replacement or reload");
    }
    // The two replacement lessons now have distinct dates. The oldest
    // entry is still row 163 and the most recent registration is row 165.
    gameplay::RoomNotebook memo;
    memo.Open(v,0);
    memo.Step(0);
    memo.Step(0x80);
    Check(memo.list_ready() && memo.tab()==13 && memo.count()==437 &&
          memo.selected_item()->row==165,"Wrong newest lesson in the full memo");
    unsigned visible=0;
    const auto focused=[&](unsigned index) {
        ++visible;
        const float y=22.f*index-memo.scroll();
        Check(memo.selection()==index && y>=0.f && y+22.f<=132.f,
              "Selected word left the visible paper");
    };
    memo.Step(0x10);
    focused(436);
    Check(memo.selected_item()->row==163,"Up did not wrap to the oldest lesson");
    for(bool up:{true,false}) {
        memo.Step(0);
        unsigned index=up?436u:0u;
        for(unsigned n=0;n<890;++n) {
            memo.Step(up?0x10:0x40);
            if(!n || (n>=10 && n%2==0)) {
                if(up && index) --index;
                if(!up && index<436) ++index;
            }
            focused(index);
        }
    }
    memo.Step(0);
    memo.Step(0x40);
    focused(0);
    memo.Step(0x2000);
    for(unsigned n=0;n<10;++n) memo.Step(0);
    focused(0);
    Check(memo.actions_ready() && memo.selected_item()->row==165,
          "The wrapped word lost focus on opening its actions");
    std::cout<<"Visible focus memo actor "<<actor<<" rows "<<memo.count()<<" probes "<<visible<<" row "<<memo.selected_item()->row<<std::endl;
    std::cout<<"Dictionary "<<actor<<" lessons 439 answers 1319 capacity 437 recent 163 replacement 164"
               " cancel 165 cleared 19 flags 11 reuse 165 snapshots 6\n";
}
