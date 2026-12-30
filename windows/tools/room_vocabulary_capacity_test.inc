namespace capacity_test {
// Work on a copy of the 437 completed lessons. Keep dates and spellings.
void CheckMemoFocus(gameplay::RoomVocabulary words,const recovered::PackageView& font,
                    const std::filesystem::path& game) {
    for(unsigned i=0;i<8;++i) words.ChangeMemoReading(163+i,std::string(1,char('A'+i)));
    gameplay::RoomNotebook book;
    gameplay::RoomNotebookRenderer renderer;
    std::string error;
    if(!renderer.Load(game,error)) throw std::runtime_error(error);
    const auto press=[&](unsigned button) { book.Step(0); book.Step(button); };
    const auto visible=[&](unsigned tab,unsigned count,unsigned index,unsigned row) {
        const auto* item=book.selected_item();
        Check(book.list_ready() && book.tab()==tab && book.count()==count && book.selection()==index &&
              item && item->row==row && item->reading==words.FieldText(row,2),"Wrong memo selection");
        std::vector<std::uint8_t> frame(4*512*272),mask(frame.size());
        Check(renderer.Draw(book,font,frame,0),"Could not draw the word memo");
        // MEMO nodes 304/305. Probe both fields at the expected paper row
        // independently of the controller's current scroll value.
        const int y=106+22*int(std::min(index,5u));
        for(unsigned field:{1u,2u}) {
            const int x=field==1?54:196;
            gameplay::DrawUiText(words.FieldText(row,field),x,y,font,mask,0,
                                 {255,255,255},1.f,{0,0,480,272},0.f);
            unsigned strokes=0;
            for(int j=y;j<y+16;++j) for(int i=x;i<x+128;++i) {
                const auto p=4*(512*j+i);
                if(mask[p]!=255) continue;
                ++strokes;
                Check(frame[p]==253 && frame[p+1]==253 && frame[p+2]==253,
                      "Actionable memo word or reading is off the paper");
            }
            Check(strokes>0,"Expected a visible memo glyph");
        }
    };
    const auto actions=[&] {
        press(0x2000);
        for(unsigned n=0;n<10;++n) book.Step(0);
        Check(book.actions_ready() && book.action_cursor()==0,"No memo reading action");
    };
    const auto edit=[&](std::optional<std::string> result) {
        actions();
        press(0x2000);
        for(unsigned n=0;n<10;++n) book.Step(0);
        Check(book.reading_edit_active(),"No memo editor");
        book.FinishReading(words,std::move(result),0);
    };
    book.Open(words,0);
    press(0x80);
    visible(13,437,0,165);
    // Exercise the first row while both columns and the SELECT window
    // are fully drawn. The second row keeps the paper at the same offset.
    {
        const auto snapshot=[&] {
            std::vector<std::uint8_t> pixels(4*512*272);
            Check(renderer.Draw(book,font,pixels,0),"Could not draw the memo selection");
            return pixels;
        };
        const auto selected=snapshot();
        press(0x40);
        Check(book.selection()==1 && book.scroll()==0,"Missing stationary memo paper");
        const auto paper=snapshot();
        // Sprites 40/41 at y=101. Along these strips only the (2,2)
        // offset copy has opaque texels. Its frame-1 black tint has
        // alpha 38/128. Neither line of text nor the next row covers it.
        constexpr unsigned alpha=38*255/128;
        for (unsigned left:{72u,208u}) for (unsigned x=left;x<left+12;++x)
            for (unsigned c=0;c<3;++c) {
                const auto p=4*(124*512+x)+c;
                Check(selected[p]==(paper[p]*(255-alpha)+127)/255,"Missing memo selection shadow");
            }
        press(0x10);
        actions();
        press(0x10); // Wrap from Change Reading to Cancel.
        const auto count=book.action_count();
        Check(book.action_cursor()+1==count && (count==2 || count==3),"Missing memo Cancel action");
        const auto active=snapshot();
        press(0x2000);
        for (unsigned tick=0;tick<10;++tick) {
            Check(book.actions_visible() && book.action_clip()==14 && book.action_frame()==tick,
                  "Wrong memo closing frame");
            const auto frame=snapshot();
            if (tick<2) Check(frame==active,"The memo panel vanished on acceptance");
            // SELECT clip 14 moves root 2 from +68 to +247 on frames
            // 1..10. Check the left edge of the highlighted final row.
            const unsigned x=308+(tick?(tick-1)*179/9:0);
            const unsigned y=count==3?178:161;
            const auto p=4*((y+5)*512+x+2);
            Check(frame[p]==234 && frame[p+1]==125 && frame[p+2]==126,
                  "Missing sliding memo action highlight");
            book.Step(0);
        }
        Check(book.list_ready() && book.tab()==13 && !book.selection() && snapshot()==selected,
              "Cancel did not restore the memo page");
    }
    press(0x10);
    visible(13,437,436,163);
    press(0x80);
    press(0x80);
    visible(11,8,0,163);
    // Keep the tab open. Each accepted reading stays at its current index
    // until deletion forces a new filter pass.
    for(unsigned i=1;i<=6;++i) {
        press(0x40);
        edit(std::to_string(i));
        Check(words.FieldText(163+i,2)==std::to_string(i),"Memo edit changed the wrong word");
        visible(11,8,i,163+i);
    }
    // The numeric reading is still selectable at its old ABC index.
    edit(std::nullopt);
    visible(11,8,6,169);
    press(0x40);
    visible(11,8,7,170);
    press(0x40);
    visible(11,8,0,163);
    press(0x10);
    visible(11,8,7,170);
    actions();
    press(0x40);
    press(0x2000);
    for(unsigned n=0;n<30 && book.active_delete_choice()<0;++n) book.Step(0);
    Check(book.active_delete_choice()==0,"No memo deletion prompt");
    press(0x2000);
    for(unsigned n=0;n<15 && !book.deletion_pending();++n) book.Step(0);
    Check(book.deletion_pending(),"Memo deletion was not accepted");
    book.FinishDeletion(words);
    visible(11,1,0,163);
    edit(std::nullopt);
    visible(11,1,0,163);
    press(0x20);
    visible(12,6,0,164);
    press(0x10);
    visible(12,6,5,169);
    press(0x20);
    visible(13,436,0,165);
    for(unsigned i=0;i<5;++i) press(0x20);
    visible(5,429,0,171);
    press(0x10);
    visible(5,429,428,599);
}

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

// Event 3 uses stay day 14 even when earlier visits skipped calendar dates.
// Reuse actual completed lessons. Stop before the diary or credits handoff.
void CheckToroStayLimit(const gameplay::RoomTalkState& prepared,const gameplay::ColdRoomActor& actor,
                        const recovered::PackageView& font,unsigned words,std::uint32_t adopted,
                        ObservedProgram& seen) {
    struct Case { unsigned learned,contacts,diaries,elapsed,last; };
    constexpr Case cases[]{
        {99,280,4,14,0}, {100,279,4,14,0}, {100,280,3,14,0}, {100,280,4,14,19},
        {100,280,4,20,18}, {100,280,4,21,17}, {100,280,4,45,17}, {100,280,4,46,0},
        {100,330,4,14,19}, {100,331,4,14,20}, {100,380,4,14,20}, {100,381,4,14,21},
        {100,430,4,14,21}, {100,431,4,14,22}, {100,480,4,14,22}, {100,481,4,14,23},
        {100,530,4,14,23}, {100,531,4,14,24}, {100,580,4,14,24}, {100,581,4,14,25},
        {199,430,4,14,21}, {200,430,4,14,22}, {399,430,4,14,22}, {400,430,4,14,23},
        {400,581,12,14,27}, {400,581,13,14,28}
    };
    for(const auto& row:cases) {
        if(words!=row.learned) continue;
        auto talk=prepared;
        auto body=actor;
        const auto trace=talk_sweep::Track(talk,true);
        const auto now=adopted+(row.elapsed-1)*1440u;
        talk.SetRoomDay(14);
        talk.SetCalendarMinute(now);
        Check(talk.vocabulary().CountMatches(0x286a)==words,"Wrong Toro extension word count");
        Check(talk.BeginScheduledRoomEvent(3,now-now%1440,{row.contacts,row.diaries,adopted,{}}),
              "Missing Toro stay decision");
        std::optional<unsigned> last;
        unsigned answers=0,camera=0;
        bool offered=false,hidden=false;
        for(unsigned tick=0;tick<12000 && !last;++tick) {
            if(auto bound=talk.random_requested()) {
                Check(*bound>0,"Invalid Toro farewell draw");
                talk.SupplyRandom(0);
            }
            if(!body.Advance()) throw std::runtime_error(body.error());
            talk.SetOutingEnvironment(false,body.light_on(),2,camera);
            talk.SetOutingActorFlags(body.source_field5c(),body.source_flag25a());
            talk.SetActorField50(int(body.source_field50()));
            bool confirm=false;
            if(auto visible=talk.TakeScheduledNavigation()) {
                Check(!hidden && *visible!=offered,"Toro stay navigation out of order");
                if(*visible) offered=confirm=true;
                else hidden=true;
            }
            const bool reply=talk.answer_interactive();
            talk.Step((reply||confirm)?0x2000u:0u,true,body.command_ready(),&font,false,confirm);
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            Check(!talk.ordinary_frontier(),"Unsupported Toro stay command");
            if(reply) {
                Check(talk.last_answer()==1,"Wrong Toro farewell answer");
                ++answers;
            }
            if(talk.TakeOutingInterrupt()) Check(body.InterruptCommand(),"Toro interrupt failed");
            if(auto cmd=talk.TakeScheduledActorCommand(0))
                Check(body.Request(*cmd),"Unsupported Toro farewell motion");
            body.SetMood(talk.mood());
            if(auto mode=talk.TakeScheduledCamera(); mode && *mode!=3) camera=*mode;
            talk.TakeScheduledSound();
            last=talk.TakeScheduledStayWrites()[0];
        }
        Check(offered && hidden && answers==7 && last==row.last &&
              talk.scheduled_diaries().size()==(row.last?0u:1u),
              "Incorrect Toro stay limit or departure diary");
        using Outcome=gameplay::RoomScriptVisits::Outcome;
        unsigned calls=0;
        for(const auto& item:trace->program) {
            if(item.site==0x895f2) {
                Check(item.outcome==Outcome::target_frame,"Toro bonus did not enter the script");
                calls|=1;
            }
            if(item.site==0x1f1e || item.site==0x1f34 || item.site==0x1f4d) {
                Check(item.outcome==Outcome::no_target_frame,"Unexpected Toro progress script frame");
                calls|=item.site==0x1f1e?2u:item.site==0x1f34?4u:8u;
            }
        }
        Check(calls==(row.contacts<280?1u:row.diaries<4?3u:row.elapsed>45?7u:15u),
              "Wrong Toro progress calls");
        RecordProgram(seen,*trace);
    }
}

void CheckVocabularyCapacity(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                             const recovered::PackageView& font,unsigned actor,ObservedProgram& seen) {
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
        if(actor==0) CheckToroStayLimit(talk,body,font,i+1,start,seen);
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
