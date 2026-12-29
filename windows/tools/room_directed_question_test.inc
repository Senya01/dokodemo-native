// Include after room_friends_custom_question_test.inc. The same introduction
// owns the picker, both question editors and the final return to the room.
void RunDirectedQuestions(const std::filesystem::path& media,const recovered::PackageView& font,
                          unsigned actor,unsigned contact,unsigned preset,unsigned pair,
                          ObservedProgram& program,bool retry=false,unsigned recovery=0) {
    using namespace gameplay;
    Check(actor<5,"Unknown directed question actor");
    const auto profile=[](unsigned species,const char* player) {
        ProfileText nickname,name,phone;
        Check(nickname.Assign("POKE") && name.Assign(player),"Invalid directed question profile");
        return AdoptProfile(species,nickname,name,2,1980,1,1,1,phone,{0,0,0,12,19,11,2026});
    };
    const auto owner=profile(actor,"NANA");
    constexpr unsigned minute=14140080; // 2026-11-19 noon.
    constexpr unsigned addressed[]{0xc9b4,0xd4d9,0xc8be,0xd744,0xd344};
    constexpr unsigned previews[]{0xb19d,0xbc85,0xb0d2,0xbdd2,0xbaa9};
    constexpr unsigned comparisons[]{0xb6dd,0xc1dc,0xb614,0xc34d,0xc003};
    constexpr unsigned replies[]{0xc9f3,0xd520,0xc8fd,0xd78d,0xd388};
    Check((contact==601 || contact==602) && preset<=4 && pair<=3,"Unexpected question presets");
    const bool original=!recovery && !retry && contact==601 && !preset && !pair;
    std::string ending="\x92\x6d\x82\xc1\x82\xc4\x82\xe9"; // First template preset.
    std::string comparison="\x8d\x44\x82\xab"; // First comparison preset.

    const auto selected=[](const std::string& raw) {
        const auto start=raw.find('\x16');
        Check(start!=std::string::npos,"Missing question text control");
        const auto end=raw.find('\x16',start+1);
        Check(end!=std::string::npos && end>start+1 && raw.find('\x16',end+1)==std::string::npos,
              "Ambiguous question ending");
        return raw.substr(start+1,end-start-1);
    };

    // A59E sets the temporary bit and BI9 before opening the form. Only the
    // commit writes the absolute partner and clears the bit through A58F.
    const auto check_rows=[&](const RoomVocabulary& words,unsigned complete,bool draft=false) {
        for(unsigned row=0;row<RoomVocabulary::question_slots;++row) {
            std::array<unsigned,7> expected{};
            std::array<std::string,7> text{};
            if(row<complete || (draft && row==complete)) {
                expected[0]=row?0x20200202u:0x20200102u;
                expected[2]=0x30000000u|(minute+row);
                if(row==complete) expected[0]|=1;
                else {
                    expected[1]=0x20000000u|contact;
                    text[3]="A";
                    if(row) text[4]="B";
                    text[5]=row?comparison:ending;
                }
            }
            for(unsigned field=0;field<7;++field) {
                if(!text[field].empty()) expected[field]=0x50000000u;
                Check(words.QuestionField(row,field)==expected[field] && words.QuestionText(row,field)==text[field],
                      "Wrong directed question flags, recipient, time, text or NIL field");
            }
        }
    };
    RoomFriendNotebook book;
    RoomWordEntry keyboard;
    std::string error;
    if(!book.Load(media.parent_path()/"notebook",error) || !keyboard.Load(media.parent_path()/"title",error))
        throw std::runtime_error(error);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"Directed question cards");
    KscSaveValue dictionary,questions;
    unsigned picks=0,editors=0,asks=0;
    for(bool restored:{false,true}) {
        RoomTalkState talk;
        if(!talk.Load(media,owner,error)) throw std::runtime_error(error);
        auto& words=talk.vocabulary();
        talk.SetCalendarMinute(minute-1);
        if(restored) {
            words.RestoreSaveTables(dictionary,questions);
            Check(EncodeKscSaveGraph(words.QuestionSaveTable().children.at(0))==
                  EncodeKscSaveGraph(questions.children.at(0)),
                  "Restoring directed questions changed the saved rows");
        } else {
            words.StartActorScript(rng.NextC3234(),&rng);
            for(unsigned i=0;i<2;++i) {
                RoomVocabulary peer;
                if(!peer.Load(media,profile((actor+i+1)%5,i?"REI":"MINA"),error)) throw std::runtime_error(error);
                peer.SetCalendarMinute(minute-1);
                peer.StartActorScript(rng.NextC3234(),&rng);
                Check(words.ReceiveFriendCard(peer.OfferFriendCard(false,0x8001000u+i))==601+i,
                      "Could not register the two question recipients");
            }
        }
        talk.EnterWithoutIntroduction();
        talk.SetRoomDay(1);
        talk.SetCalendarMinute(minute+(restored?2:0));
        Check(CountIntroductionFriends(words)==2 && words.FieldText(601,1)=="MINA" &&
              words.FieldText(602,1)=="REI","Wrong directed question notebook");
        check_rows(words,restored?2:0);
        // The common 899FB farewell calls FD1 even on cancellation. It
        // writes integer marks to field 11, including formerly NIL cells.
        const auto after_cleanup=[&](unsigned row) {
            auto card=words.FriendCard(row);
            card.children.at(11).word=0x20000000u|unsigned(words.FieldInt(row,11)&~2);
            return EncodeKscSaveGraph(card);
        };
        const auto first=after_cleanup(601);
        const auto second=after_cleanup(602);
        const auto visits=talk_sweep::Track(talk,true);
        CustomQuestionVisit visit(talk,font);
        const auto choose=[&](unsigned count,unsigned number) {
            visit.WaitForAsk();
            const auto& options=talk.answer_options();
            Check(options.size()==count && !options.at(number-1).empty(),"Wrong directed question menu");
            const auto selected=options[number-1];
            visit.Choose(count,number-1,selected);
            Check(talk.last_answer()==int(number),"Lost directed question answer");
            ++asks;
        };
        const auto wait_for_owner=[&](bool picker) {
            for(unsigned i=0;i<5000 && !talk.choosing_visitor() && !talk.word_entry_requested();++i) {
                Check(!talk.finished() && !talk.answer_interactive() && !talk.random_requested(),
                      "Unexpected modal before directed question input");
                talk.Step(0,true,true,&font);
                if(!talk.error().empty()) throw std::runtime_error(talk.error());
                if(auto pc=talk.ordinary_frontier())
                    throw std::runtime_error("Directed question stopped at "+std::to_string(*pc));
            }
            Check(talk.busy_for_room_input() && (picker?talk.choosing_visitor():talk.word_entry_requested()),
                  "Missing directed question input owner");
        };
        const auto enter=[&](char letter) {
            wait_for_owner(false);
            Check(!talk.keyboard_initial_reading() && !talk.visitor_phone_requested(),
                  "Directed question opened the wrong keyboard");
            keyboard.Open(0);
            const auto tap=[&](unsigned key) {
                keyboard.Step(key,&font);
                for(unsigned tick=0;tick<10;++tick) keyboard.Step(0,&font);
                Check(!keyboard.boundary_pc(),"Directed question hit a keyboard boundary");
            };
            // Reach the first Latin group, select a single letter and commit the raw spelling.
            for(unsigned key:{0u,0x10u,0x20u,0x20u,0x20u,0x2000u}) tap(key);
            Check(keyboard.picking(),"Missing directed question letter group");
            for(char c='A';c<letter;++c) tap(0x20);
            tap(0x2000);
            tap(0x8000); tap(0x8000); tap(0x8000);
            Check(keyboard.phase()==RoomWordEntry::Phase::closed_word &&
                  keyboard.written()==std::string(1,letter) && !keyboard.reading().empty(),
                  "Directed question lost a keyboard subject");
            visit.Edit(keyboard.written(),keyboard.reading());
            ++editors;
        };
        visit.WaitForAsk();
        const auto initial=talk.answer_options();
        choose(3,2); // Prepare a question.
        Check(talk.TakeFriendsBanner()==true,"Missing introduction title");
        choose(3,2); // Existing friend.
        wait_for_owner(true);
        Check(talk.TakeFriendsBanner()==false,"Visitor list did not take over the title");
        book.Open(0,&words,RoomFriendNotebook::Purpose::choose_guest);
        book.Step(0,true,&rng);
        book.Step(0x80,true,&rng); // Descending card order starts on 602.
        Check(book.ready() && book.count()==2 && book.tab()==3 && book.selected_row()==602,
              "Missing alternate card before recipient selection");
        book.Step(0,true,&rng);
        if(contact==601) {
            book.Step(0x40,true,&rng);
            book.Step(0,true,&rng);
        }
        Check(book.selected_row()==contact,"Recipient highlight and selection differ");
        book.Step(0x2000,true,&rng);
        Check(book.closing() && book.ChosenGuest()==contact && !book.actions_visible(),
              "Visitor list did not return the selected contact");
        talk.FinishVisitorChoice(book.ChosenGuest());
        ++picks;
        visit.WaitForAsk();
        const auto menu=talk.answer_options();
        Check(talk.TakeFriendsBanner()==true && menu.size()==6 &&
              visit.messages.at(addressed[actor]).find(words.DisplayName(contact))!=std::string::npos,
              "Missing addressed question prompt for the selected friend");
        // Each draft is released by one of three different script exits.
        // On the second form, the first committed row must survive all three.
        const auto discards=[&](unsigned row) {
            const unsigned size=3+row, endings=7-row;
            for(unsigned stage=0;stage<3;++stage) {
                choose(6,5+row);
                visit.WaitForAsk();
                check_rows(words,row,true);
                if(!stage) {
                    choose(size,1); // Empty draft.
                } else if(stage==1) {
                    choose(size,size);
                    // The comparison picker subtracts one before D815.
                    // Its sixth button reopens the form. The fifth belongs
                    // to the protected-handler test, not to this return.
                    choose(endings,6);
                    visit.WaitForAsk();
                    check_rows(words,row,true);
                    if(row) choose(size,1);
                    else { choose(size,size); choose(endings,endings); }
                } else {
                    choose(size,2); enter('A');
                    if(row) { choose(size,3); enter('B'); }
                    choose(size,size);
                    choose(endings,1);
                    choose(size+1,2);
                    choose(3,2); // Back from the preview.
                    visit.WaitForAsk();
                    check_rows(words,row,true);
                    const auto& panel=talk.answer_options();
                    Check(panel.size()==size+1 && panel.at(2).find('A')!=std::string::npos &&
                          (!row || panel.at(3).find('B')!=std::string::npos) &&
                          panel.back().find(row?comparison:ending)!=std::string::npos,
                          "Preview Back lost part of the addressed draft");
                    choose(size+1,2);
                    choose(3,3);
                }
                visit.WaitForAsk();
                Check(talk.answer_options()==menu,"Discard returned to the wrong recipient menu");
                check_rows(words,row);
                std::cout<<"Directed discard "<<actor<<" "<<contact<<" "<<row<<" "<<stage<<std::endl;
            }
        };
        if(!restored) {
            if(retry) discards(0);
            choose(6,5);
            visit.WaitForAsk();
            check_rows(words,0,true);
            choose(3,2); enter('A');
            choose(3,3);
            visit.WaitForAsk();
            Check(talk.answer_options().at(0).find(ending)!=std::string::npos,"Wrong template preset");
            ending=preset==4?"B":selected(talk.answer_options().at(preset));
            choose(7,preset+1);
            if(preset==4) enter('B');
            choose(4,2);
            choose(3,1);
            visit.WaitForAsk();
            const auto& preview=visit.messages.at(previews[actor]);
            Check(preview.find("A")==0 && preview.find(ending)!=std::string::npos &&
                  visit.messages.erase(replies[actor]) && talk.answer_options()==menu,
                  "Template was not previewed, acknowledged and returned to the addressed menu");
            check_rows(words,1);
            talk.SetCalendarMinute(minute+1);
            if(retry) discards(1);
            choose(6,6);
            visit.WaitForAsk();
            check_rows(words,1,true);
            choose(4,2); enter('A');
            choose(4,3); enter('B');
            choose(4,4);
            visit.WaitForAsk();
            Check(talk.answer_options().at(0).find(comparison)!=std::string::npos,"Wrong comparison preset");
            comparison=pair==3?"C":selected(talk.answer_options().at(pair));
            choose(6,pair+1);
            if(pair==3) enter('C');
            choose(5,2);
            choose(3,1);
            visit.WaitForAsk();
            Check(visit.messages.at(comparisons[actor]).find(comparison)==0 &&
                  visit.messages.count(replies[actor]) && talk.answer_options()==menu,
                  "Comparison was not previewed, acknowledged and returned to the addressed menu");
            check_rows(words,2);
        }
        if(recovery && restored) {
            // Reserve a third question against the selected card. The fifth
            // option and the answer timer both leave the three-entry table.
            choose(6,6);
            choose(4,4);
            visit.WaitForAsk();
            check_rows(words,2,true);
            Check(talk.answer_options().size()==6,"Missing protected comparison choices");
            if(recovery==1) choose(6,5);
            else {
                for(unsigned elapsed=0;elapsed<5400 && talk.answer_interactive();++elapsed)
                    talk.Step(0,true,true,&font);
                Check(!talk.answer_interactive(),"Comparison panel failed to time out");
            }
            visit.WaitForAsk();
            Check(talk.answer_options()==initial && !talk.choosing_visitor() && !talk.TakeVisitorContact() &&
                  !talk.word_entry_requested() && !talk.counted_contact(),"Lost local question owner after comparison");
            check_rows(words,2,true);
            // The lobby timeout owns temporary-row cleanup, independently
            // of the transfer to the questions menu.
            visit.Start();
            check_rows(words,2);
            Check(EncodeKscSaveGraph(words.QuestionSaveTable().children.at(0))==
                  EncodeKscSaveGraph(questions.children.at(0)) && CountIntroductionFriends(words)==2 &&
                  !talk.TakeVisitorContact() && !talk.TakeIntroductionReturn(),
                  "Comparison recovery altered the two saved questions");
            RecordProgram(program,*visits);
            std::cout<<"Directed recovery "<<actor<<" "<<contact<<" "<<recovery<<" 2"<<std::endl;
            return;
        }
        choose(6,1); // Finish without adding a question.
        choose(3,3);
        visit.Finish();
        Check(talk.TakeFriendsBanner()==false && talk.friends_reset_contact_timer() &&
              !talk.TakeVisitorContact() && !talk.TakeIntroductionReturn() && !talk.choosing_visitor() &&
              !talk.word_entry_requested() && talk.last_answer()==3 && CountIntroductionFriends(words)==2 &&
              EncodeKscSaveGraph(words.FriendCard(601))==first && EncodeKscSaveGraph(words.FriendCard(602))==second,
              "Directed question changed a contact or retained the introduction");
        check_rows(words,2);
        RecordProgram(program,*visits);
        if(original) std::cout<<"Question dispatch actor "<<actor<<" restored "<<int(restored)
                 <<" services "<<talk_sweep::DispatchIds(visits->services)<<std::endl;
        if(!restored) {
            dictionary=words.DictionarySaveTable();
            questions=words.QuestionSaveTable();
        } else Check(EncodeKscSaveGraph(words.QuestionSaveTable().children.at(0))==
                  EncodeKscSaveGraph(questions.children.at(0)),
                     "Cancelling the restored menu changed an outgoing question");
    }
    if(retry) {
        std::cout<<"Directed discards "<<actor<<" "<<contact<<" "<<picks<<" "<<editors<<" "<<asks<<std::endl;
        Check(picks==2 && editors==6 && asks==51,"Incomplete cancellations before the new questions");
        return;
    }
    Check(picks==2 && editors==3+unsigned(preset==4)+unsigned(pair==3) && asks==21,
          "Incomplete directed question input sequence");
    const auto digest=[](const std::string& label) {
        return core::sha256_hex(reinterpret_cast<const std::uint8_t*>(label.data()),label.size());
    };
    std::cout<<"Directed pair "<<actor<<" "<<contact<<" "<<preset<<" "<<pair<<" "<<digest(ending)<<" "
             <<digest(comparison)<<" "<<picks<<" "<<editors<<" "<<asks<<std::endl;
    if(original) std::cout<<"Actor "<<actor<<" directed questions row 601 picks "<<picks<<" asks "<<asks
             <<" editors "<<editors<<" template 1 comparison 1 cancellations 2 restored 2"<<std::endl;
}

void CheckDirectedQuestions(const std::filesystem::path& media,const recovered::PackageView& font,unsigned actor) {
    ObservedProgram program;
    for(unsigned recipient:{601u,602u})
        for(unsigned preset=0;preset<=4;++preset)
            for(unsigned pair=0;pair<=3;++pair)
                RunDirectedQuestions(media,font,actor,recipient,preset,pair,program);
    for(unsigned recipient:{601u,602u})
        RunDirectedQuestions(media,font,actor,recipient,0,0,program,true);
    for(unsigned recipient:{601u,602u})
        for(unsigned recovery:{1u,2u})
            RunDirectedQuestions(media,font,actor,recipient,0,0,program,false,recovery);
    roster_sweep::WriteCommands(program,actor,roster_sweep::Profile::directed);
}
