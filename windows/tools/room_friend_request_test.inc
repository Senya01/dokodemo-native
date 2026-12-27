// Include after room_directed_question_test.inc in room_friends_tests.cpp.
void CheckFriendRequests(const std::filesystem::path& media,const recovered::PackageView& font,unsigned actor) {
    using namespace gameplay;
    Check(actor<5,"Unknown friend request actor");
    const auto profile=[](unsigned species,const char* player) {
        ProfileText nickname,name,phone;
        Check(nickname.Assign("POKE") && name.Assign(player),"Invalid friend request profile");
        return AdoptProfile(species,nickname,name,2,1980,1,1,1,phone,{0,0,0,12,19,11,2026});
    };
    const auto owner=profile(actor,"NANA");
    constexpr unsigned noon=14140080;
    constexpr unsigned requests[]{0x20200402u,0x20200802u,0x20220002u};
    constexpr unsigned marks[]{1,2,0x40};
    constexpr unsigned addressed[]{0xc9b4,0xd4d9,0xc8be,0xd744,0xd344};
    constexpr unsigned accepted[]{0xc9f3,0xd520,0xc8fd,0xd78d,0xd388};
    constexpr unsigned prior_answer[]{0xc97a,0xd49d,0xc884,0xd6fb,0xd308};
    constexpr unsigned phone_report[]{0xb981,0xc4bd,0xb8c5,0xc611,0xc2d3};
    struct Request {
        unsigned flags=0,recipient=0,minute=0;
        std::string subject,answer;
    };
    using Rows=std::array<Request,RoomVocabulary::question_slots>;
    const auto check_rows=[](const RoomVocabulary& words,const Rows& rows) {
        for(unsigned i=0;i<rows.size();++i) {
            const auto& row=rows[i];
            std::array<unsigned,7> expected{};
            if(row.flags) {
                expected[0]=row.flags;
                expected[1]=0x20000000u|row.recipient;
                expected[2]=0x30000000u|row.minute;
            }
            for(unsigned field=0;field<7;++field) {
                std::string_view text;
                if(field==3) text=row.subject;
                if(field==4) text=row.answer;
                if(!text.empty()) expected[field]=0x50000000u;
                if(words.QuestionField(i,field)!=expected[field] || words.QuestionText(i,field)!=text)
                    throw std::runtime_error("Wrong friend request row "+std::to_string(i)+
                                             " field "+std::to_string(field));
            }
        }
    };
    RoomFriendNotebook book;
    std::string error;
    if(!book.Load(media.parent_path()/"notebook",error)) throw std::runtime_error(error);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"Friend request cards");
    KscSaveValue dictionary,questions;
    Rows saved{};
    std::vector<std::string> labels;
    unsigned picks=0,asks=0,created=0,reused=0,declined=0,retried=0;
    // Load a new controller on each pass. Use the same three masks for two
    // different recipients and reverse their order on the two repeat passes.
    // The final ordinary pass just opens and closes the saved recipient.
    for(unsigned pass=0;pass<7;++pass) {
        const unsigned recipient=pass<4 ? 601+(pass%2) : 601;
        const unsigned minute=noon+4*pass;
        const bool answered=pass>=5;
        RoomTalkState talk;
        if(!talk.Load(media,owner,error)) throw std::runtime_error(error);
        auto& words=talk.vocabulary();
        talk.SetCalendarMinute(noon-1);
        if(!pass) {
            words.StartActorScript(rng.NextC3234(),&rng);
            for(unsigned i=0;i<2;++i) {
                RoomVocabulary peer;
                if(!peer.Load(media,profile((actor+i+1)%5,i?"REI":"MINA"),error)) throw std::runtime_error(error);
                peer.SetCalendarMinute(noon-1);
                peer.StartActorScript(rng.NextC3234(),&rng);
                Check(words.ReceiveFriendCard(peer.OfferFriendCard(false,0x8001000u+i))==601+i,
                      "Missing friend request card");
            }
        } else {
            words.RestoreSaveTables(dictionary,questions);
            Check(EncodeKscSaveGraph(words.QuestionSaveTable().children.at(0))==
                  EncodeKscSaveGraph(questions.children.at(0)),"Friend requests changed on restore");
        }
        talk.EnterWithoutIntroduction();
        talk.SetRoomDay(1);
        talk.SetCalendarMinute(minute);
        Check(CountIntroductionFriends(words)==2 && words.FieldText(601,1)=="MINA" &&
              words.FieldText(602,1)=="REI","Wrong friend request notebook");
        Rows rows=saved;
        check_rows(words,rows);
        std::array<KscSaveValue,2> cards{words.FriendCard(601),words.FriendCard(602)};
        for(unsigned i=0;i<2;++i) {
            Check(cards[i].children.at(19).word==(0x28001000u+i) &&
                  cards[i].children.at(29).word==(pass>i?0x20000043u:0u),
                  "Wrong saved request marks or peer identity");
            // FD1 clears the contact mark even when the introduction is cancelled.
            cards[i].children.at(11).word=0x20000000u|unsigned(words.FieldInt(601+i,11)&~2);
        }
        if(answered) {
            // Component fixture for the two 10ED2 decisions. A picker always
            // runs 1168F first, so supply two pending replies to the saved
            // requests. Report the phone acknowledgment first and leave the
            // private birthday reply for the explicit question. No transport.
            const std::string refusal="\x83\x71\x83\x7e\x83\x63\x85\x40";
            words.WriteQuestionField(0,0,0x20200414u);
            words.WriteQuestionText(0,3,labels.at(1));
            words.WriteQuestionText(0,4,refusal);
            words.WriteQuestionField(1,0,0x20600014u);
            rows[0].flags=0x20200414u;
            rows[0].subject=labels.at(1);
            rows[0].answer=refusal;
            rows[1].flags=0x20600014u;
            check_rows(words,rows);
        }
        CustomQuestionVisit visit(talk,font);
        const auto choose=[&](unsigned count,unsigned number) {
            visit.WaitForAsk();
            const auto& options=talk.answer_options();
            Check(options.size()==count && !options.at(number-1).empty(),"Unexpected friend request menu");
            const auto selected=options[number-1];
            visit.Choose(count,number-1,selected);
            Check(talk.last_answer()==int(number),"Lost friend request answer");
            ++asks;
        };
        const auto advance=[&]() {
            talk.Step(0,true,true,&font);
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto pc=talk.ordinary_frontier())
                throw std::runtime_error("Friend request stopped at "+std::to_string(*pc));
            if(talk.visible() && talk.message_revealed())
                visit.messages[talk.message_pc()]=std::string(talk.text());
        };
        choose(3,2);
        Check(talk.TakeFriendsBanner()==true,"Missing request title");
        choose(3,2);
        for(unsigned i=0;i<5000 && !talk.choosing_visitor();++i) {
            Check(!talk.finished() && !talk.answer_interactive() && !talk.random_requested() &&
                  !talk.word_entry_requested(),"Unexpected modal before friend request list");
            advance();
        }
        Check(talk.choosing_visitor() && talk.busy_for_room_input() && talk.TakeFriendsBanner()==false,
              "Missing friend request picker");
        book.Open(0,&words,RoomFriendNotebook::Purpose::choose_guest);
        book.Step(0,true,&rng);
        book.Step(0x80,true,&rng);
        Check(book.ready() && book.count()==2 && book.tab()==3 && book.selected_row()==602,
              "Unexpected friend request list order");
        book.Step(0,true,&rng);
        if(recipient==601) {
            book.Step(0x40,true,&rng);
            book.Step(0,true,&rng);
        }
        book.Step(0x2000,true,&rng);
        Check(book.closing() && book.ChosenGuest()==int(recipient) && !book.actions_visible(),
              "Wrong friend request recipient");
        talk.FinishVisitorChoice(book.ChosenGuest());
        ++picks;
        if(answered) {
            unsigned draws=0;
            for(unsigned i=0;i<5000 && !talk.answer_interactive();++i) {
                Check(!talk.finished() && !talk.word_entry_requested(),"Wrong pending reply handoff");
                if(auto n=talk.random_requested()) {
                    Check(!draws ? *n==2 : actor==1 && draws==1 && *n==9,
                          "Unexpected pending reply or phrase draw");
                    talk.SupplyRandom(draws?0:1);
                    ++draws;
                }
                advance();
            }
            Check(draws==(actor==1?2u:1u) && visit.messages.count(phone_report[actor]),
                  "The picker did not report the phone acknowledgment first");
            rows[1]={};
            check_rows(words,rows);
        }
        visit.WaitForAsk();
        if(labels.empty()) labels=talk.answer_options();
        Check(talk.TakeFriendsBanner()==true && labels.size()==6 && talk.answer_options()==labels &&
              visit.messages.at(addressed[actor]).find(words.DisplayName(recipient))!=std::string::npos,
              "Missing request menu or wrong displayed partner");
        if(pass<4) {
            for(unsigned step=0;step<3;++step) {
                const unsigned type=pass<2 ? step : 2-step;
                const unsigned slot=3*(recipient-601)+type;
                talk.SetCalendarMinute(minute+step);
                choose(6,2+type);
                visit.WaitForAsk();
                Check(talk.answer_options()==labels && visit.messages.erase(accepted[actor]),
                      "Missing request acknowledgment or menu retry");
                auto& row=rows[slot];
                Check(pass<2 ? !row.flags : row.flags==requests[type] && row.recipient==recipient,
                      "Wrong original request before reuse");
                if(pass<2) ++created; else ++reused;
                row={requests[type],recipient,minute+step,{},{}};
                auto& mark=cards[recipient-601].children.at(29).word;
                mark|=0x20000000u|marks[type];
                Check(words.FriendCard(recipient).children.at(29).word==mark,
                      "Wrong card mark after request preparation");
                check_rows(words,rows);
            }
        } else if(answered) {
            choose(6,2);
            visit.WaitForAsk();
            Check(talk.answer_options().size()==2 &&
                  visit.messages.at(prior_answer[actor]).find(rows[0].answer)!=std::string::npos &&
                  !visit.messages.count(accepted[actor]),"Missing previous birthday answer");
            // 10ED2 consumes the displayed answer before asking about a new request.
            rows[0]={};
            check_rows(words,rows);
            const bool again=pass==6;
            choose(2,again?2:1);
            visit.WaitForAsk();
            Check(talk.answer_options()==labels && visit.messages.count(accepted[actor])==unsigned(again),
                  "Wrong return after the previous answer");
            if(again) {
                rows[0]={requests[0],601,minute,{},{}};
                ++retried;
            } else ++declined;
            check_rows(words,rows);
        }
        choose(6,1);
        choose(3,3);
        visit.Finish();
        Check(talk.TakeFriendsBanner()==false && talk.friends_reset_contact_timer() &&
              !talk.TakeVisitorContact() && !talk.TakeIntroductionReturn() && !talk.choosing_visitor() &&
              !talk.word_entry_requested() && talk.last_answer()==3 && CountIntroductionFriends(words)==2,
              "Friend request did not release its owner");
        for(unsigned i=0;i<2;++i)
            Check(EncodeKscSaveGraph(words.FriendCard(601+i))==EncodeKscSaveGraph(cards[i]),
                  "Friend request changed another card field");
        check_rows(words,rows);
        if(pass<4) {
            dictionary=words.DictionarySaveTable();
            questions=words.QuestionSaveTable();
            saved=rows;
        } else if(!answered) {
            Check(EncodeKscSaveGraph(words.QuestionSaveTable().children.at(0))==
                  EncodeKscSaveGraph(questions.children.at(0)),"Closing the request list changed the saved rows");
        }
    }
    Check(picks==7 && asks==44 && created==6 && reused==6 && declined==1 && retried==1,
          "Incomplete friend request sequence");
    std::cout<<"Actor "<<actor<<" friend requests picks "<<picks<<" asks "<<asks<<" created "<<created
             <<" reused "<<reused<<" restored 6 cancelled 1 answer fixture declined "<<declined
             <<" retried "<<retried<<std::endl;
}
