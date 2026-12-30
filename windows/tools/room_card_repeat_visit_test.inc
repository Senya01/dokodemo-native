// Each pair of replies starts from the same saved notebook. GAME49 is
// the handoff point to the existing vocabulary transfer in this component.
// The presentation and script run here without a socket. The two
// participants own independent cards and the test supplies events 32/33.
void CheckRepeatHandoff(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor body,
                        const recovered::PackageView& font,recovered::RngNativeOwner& rng,
                        unsigned actor,unsigned seat,const gameplay::KscSaveValue& offer,unsigned row,
                        bool stop_at_consent=false) {
    using namespace gameplay;
    using Phase=RoomTalkState::CardPhase;
    constexpr unsigned exchanges[]{0x8a16b,0x6808b,0x63fb3,0x681d1,0x67fab};
    const unsigned actions[]{266,66,267+seat,273,269+seat,271,41};
    const unsigned start=exchanges[actor];
    const int x=seat ? -600 : 600;
    const auto room=body;
    bool opened=false,approved=false,closing=false;
    unsigned next=0,lines=0;
    talk.BeginCardPreview();
    for(unsigned tick=0;tick<4000;++tick) {
        if(!body.Advance()) throw std::runtime_error(body.error());
        Check(!talk.random_requested() && !talk.answer_interactive(),"Unexpected card presentation choice");
        talk.Step(0,true,body.command_ready(),&font,false,{},&rng);
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Card handoff stopped at "+std::to_string(*pc));
        if(auto command=talk.actor_command()) {
            if(!closing) {
                if(next>=7 || *command!=actions[next])
                    throw std::runtime_error("Card action "+std::to_string(next)+" was "+std::to_string(*command));
                const auto point=body.position();
                if(next) Check(point[0]==(next<=2 || next==6 ? 0 : x) && !point[1],"Card position");
                ++next;
            }
            Check(body.Request(*command),"Missing presentation action");
        }
        if(talk.card_phase()==Phase::preview && !opened) {
            Check(next==1 && body.command_ready() && !body.position()[0] && !body.position()[1],
                  "Card displayed before the actor was ready");
            talk.SignalCardView(32);
            opened=true;
        }
        if(talk.card_phase()==Phase::consent) {
            Check(opened && !approved && next==2,"Card registration before the phone decision");
            if(stop_at_consent) return;
            RoomCardSeats seats(talk.vocabulary().OfferFriendCard(false,0x1000u+actor));
            seats.Pair(offer,!seat);
            Check(seats.local()==seat && seats.other()==1-seat,"Incorrect participant order");
            Check(talk.vocabulary().ReceiveFriendCard(offer)==row,"Wrong repeat card recipient");
            talk.ApproveCard(row,seats,false);
            approved=true;
        }
        if(talk.card_phase()==Phase::approved && talk.visible() && talk.message_revealed()) {
            const unsigned pc=talk.message_pc();
            if(pc==start+2 && !lines) {
                Check(next==5 && talk.message_style()==(seat?0:3),"Mismatched greeting side");
                // The card is committed before either greeting. A late cancellation
                // must leave this line, the second greeting and the interview intact.
                bool refused=false;
                try { talk.FinishPeerMeeting(false); }
                catch(const std::logic_error&) { refused=true; }
                Check(refused && talk.card_phase()==Phase::approved && talk.approved_card()==row &&
                      talk.meeting_request() && talk.message_pc()==pc,"Cancellation escaped the first greeting");
                ++lines;
            }
            if(pc==start+0x1f && lines==1) {
                Check(next==5 && talk.message_style()==(seat?0:3) &&
                      !talk.vocabulary().FieldText(600,1).empty() && !talk.vocabulary().FieldText(0,1).empty() &&
                      talk.text().find(talk.vocabulary().FieldText(600,1))!=std::string_view::npos &&
                      talk.text().find(talk.vocabulary().FieldText(0,1))!=std::string_view::npos,"Wrong card greeting names");
                ++lines;
            }
        }
        if(talk.card_phase()==Phase::showing)
            Check(lines==2 && next==7 && !talk.message_style(),"Announcement before the local greetings");
        if(talk.card_phase()==Phase::closing && !closing) {
            Check(lines==2 && next==7 && approved,"Missing card handoff");
            body=room;
            talk.SignalCardView(33);
            closing=true;
        }
        if(talk.card_phase()==Phase::returned) {
            Check(closing && talk.approved_card()==row,"Missing card close or incorrect row");
            return;
        }
    }
    throw std::runtime_error("Repeat card presentation did not finish");
}

void CheckCardRepeatVisit(const std::filesystem::path& dir,const recovered::PackageView& font,
                          unsigned actor,ObservedProgram& meetings) {
    using namespace gameplay;
    constexpr unsigned greetings[]{0x8a1f9,0x6811d,0x64050,0x6826c,0x6803c};
    constexpr unsigned closings[]{0xbb4a,0xc68e,0xba8d,0xc7ee,0xc4a3};
    Check(actor<5,"Unknown repeat card actor");
    const unsigned row=602,identity=0x08000000u+actor;
    const std::string alias="MINA-K";
    ProfileText nick,player,other,phone;
    Check(nick.Assign("KUMA") && player.Assign("NANA") && other.Assign("MINA"),"Cannot name repeat card profiles");
    const std::array<std::uint32_t,7> date{0,0,0,12,19,11,2026};
    RoomTalkState talk;
    RoomInventory bag;
    RoomVocabulary peer;
    ColdRoomActor body;
    std::string error;
    const auto game=dir.parent_path().parent_path().parent_path();
    if(!talk.Load(dir,AdoptProfile(actor,nick,player,1,1980,1,1,1,phone,date),error) ||
       !peer.Load(dir,AdoptProfile((actor+1)%5,nick,other,2,1980,1,1,1,phone,date),error) ||
       !bag.Load(dir.parent_path(),error) || !body.Load(game,actor,2,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"Repeat card visits");
    talk.SetCalendarMinute(600);
    peer.SetCalendarMinute(600);
    auto& words=talk.vocabulary();
    words.StartActorScript(rng.NextC3234(),&rng);
    peer.StartActorScript(rng.NextC3234(),&rng);
    talk.EnterWithoutIntroduction();
    talk.SetRoomDay(1);
    talk.EnablePeerMeetings();
    body.EnterWithoutInvitation();
    for(unsigned i=0;i<512 && !body.entrance_finished();++i)
        if(!body.Advance()) throw std::runtime_error(body.error());
    Check(body.entrance_finished(),"Missing repeat card actor entrance");

    // Keep an earlier card of the same name with a different ID. Only
    // the second row has the saved alias and the reciprocal relationship.
    const auto offer=peer.OfferFriendCard(false,identity);
    auto history=words;
    Check(history.ReceiveFriendCard(peer.OfferFriendCard(false,actor))==601 &&
          history.ReceiveFriendCard(offer)==row,"Missing distinct repeat card identities");
    history.WriteText(row,13,alias);
    history.WriteNumber(row,12,66);
    history.BeginConversation();
    auto snapshot=[&](const RoomVocabulary& vocabulary) {
        return KscSaveValue{0x90000003u,{},{vocabulary.DictionarySaveTable(),vocabulary.QuestionSaveTable(),bag.SaveTable()}};
    };
    unsigned prior=1,numbered=0,short_form=0,choices[2]{},returns=0;
    std::string other_reply;
    const auto script=talk_sweep::Track(talk,true);
    for(unsigned visit:{2u,10u,11u,20u}) {
        while(prior<visit-1) {
            history.SetCalendarMinute(600+prior);
            Check(history.ReceiveFriendCard(offer)==row,"Repeat card moved during setup");
            ++prior;
        }
        const auto saved=EncodeKscSaveGraph(snapshot(history));
        // Only the two meeting timestamps and local visit count change.
        const unsigned minute=700+visit;
        auto expected=snapshot(history);
        auto& fields=expected.children.at(0).children.at(0).children.at(row).children.at(0).children;
        fields.at(5).word=fields.at(6).word=0x30000000u|minute;
        fields.at(20).word=0x20000000u|visit;
        const auto after=EncodeKscSaveGraph(expected);
        for(unsigned choice=0;choice<2;++choice) {
            std::size_t used=0;
            const auto restored=DecodeKscSaveGraph(saved.data(),saved.size(),used);
            words.RestoreSaveTables(restored.children.at(0),restored.children.at(1));
            bag.RestoreSaveTable(restored.children.at(2));
            talk.SetCalendarMinute(minute);
            Check(used==saved.size() && words.FriendCardSlot(offer)==row && CountIntroductionFriends(words)==2 &&
                  words.FriendCard(row).children.at(20).word==(0x20000000u|prior) &&
                  words.FieldText(row,1)==other.text() && words.FieldText(row,13)==alias &&
                  words.FieldInt(row,12)==66 && !talk.TakeCardInterviewReturn() &&
                  talk.BeginFriendsExchange(7,bag),"Repeat card history did not restore");
            bool pressed=false,received=false,greeted=false,closed=false,returned=false;
            unsigned asks=0;
            int farewell=-1;
            for(unsigned tick=0;tick<12000 && !talk.finished();++tick) {
                if(!body.Advance()) throw std::runtime_error(body.error());
                if(auto bound=talk.random_requested()) {
                    Check(*bound>0,"Empty repeat card draw");
                    talk.SupplyRandom(rng.NextC3234()%*bound);
                }
                if(auto ticket=talk.meeting_request()) {
                    Check(!received && asks==1 && ticket->mode==MeetingMode::cards && ticket->venue==0,
                          "Wrong repeat meeting request");
                    CheckRepeatHandoff(talk,body,font,rng,actor,choice,offer,row);
                    Check(EncodeKscSaveGraph(snapshot(words))==after,
                          "Repeat exchange changed another card or reset its history");
                    received=true;
                    talk.FinishPeerMeeting(true,row);
                }
                unsigned keys=0;
                if(talk.answer_interactive()) {
                    const auto& options=talk.answer_options();
                    if(!asks) Check(!received && options==places,"Repeat card venue list changed");
                    else {
                        Check(asks==1 && received && greeted && !closed && options.size()==2,
                              "Unexpected first interview or extra repeat card question");
                        if(other_reply.empty()) other_reply=options[1];
                        Check(other_reply==options[1],"Changed second repeat card option");
                        // The long inline label has nine bytes on either side of L6.
                        // At visit 11 the short label omits the counter altogether.
                        const auto number=std::to_string(visit);
                        Check(visit==11 ? options[0].size()==14 && options[0].find_first_of("0123456789")==std::string::npos :
                              options[0].size()==18+number.size() && options[0].compare(9,number.size(),number)==0,
                              "Incorrect repeat meeting count or greeting branch");
                    }
                    if(!pressed) keys=talk.answer_cursor()==(asks?choice:0)?0x2000:0x40;
                }
                talk.Step(keys,true,body.command_ready(),&font,false,{},&rng);
                if(!talk.error().empty()) throw std::runtime_error(talk.error());
                if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Repeat card stopped at "+std::to_string(*pc));
                Check(!talk.word_entry_requested() && !talk.gift_requested() && !talk.inventory_requested(),
                      "Repeat card reopened the editor or gift flow");
                if(auto command=talk.actor_command()) Check(body.Request(*command),"Missing repeat card motion");
                body.SetMood(talk.mood());
                pressed=keys!=0;
                if(keys==0x2000) {
                    Check(talk.answer_closing() && talk.last_answer()==int(asks?choice+1:1),"Lost repeat card answer");
                    if(asks) {
                        ++choices[choice];
                        if(visit==11) ++short_form; else ++numbered;
                    }
                    ++asks;
                }
                if(talk.visible() && talk.message_pc()==greetings[actor]) {
                    const auto& parts=talk.message_word_operands();
                    Check(received && parts.size()==1 && parts[0].row==int(row) && parts[0].field==13 &&
                          talk.text().substr(parts[0].offset,parts[0].length)==alias,"Repeat greeting lost the saved alias");
                    greeted=true;
                }
                if(talk.visible() && talk.message_pc()==closings[actor]) {
                    Check(greeted && asks==2,"Repeat card closed before its question");
                    closed=true;
                }
                if(returned && talk.visible() && talk.message_pc()!=closings[actor]) {
                    for(const auto& part:talk.message_word_operands()) {
                        Check(part.row>0 && part.row<600 && (farewell<0 || farewell==part.row),
                              "Unexpected word in the post-interview farewell");
                        farewell=part.row;
                    }
                }
                if(auto result=talk.TakeCardInterviewReturn()) {
                    Check(!returned && closed && *result==row && !talk.TakeCardInterviewReturn() &&
                          !talk.finished() && !talk.counted_contact() && !talk.friends_reset_contact_timer() &&
                          EncodeKscSaveGraph(snapshot(words))==after,"Wrong repeat card return or changed interview data");
                    returned=true;
                    ++returns;
                }
            }
            // The interview is over. The parent can select one farewell
            // word via 128C. Its lookup clears all transient search marks.
            auto finished=expected;
            if(farewell>=0) {
                auto& dictionary=finished.children[0].children[0].children;
                auto& used_word=dictionary.at(farewell).children[0].children;
                ++used_word[4].word;
                used_word[6].word=0x30000000u|minute;
                used_word[11].word|=2;
                for(auto& word:dictionary) word.children[0].children[17].word=0x20000000u;
            }
            Check(returned && asks==2 && talk.finished() && talk.ordinary_source_return() &&
                  talk.counted_contact() && talk.friends_reset_contact_timer() && !talk.TakeVisitorContact() &&
                  !talk.meeting_request() && !talk.TakeCardInterviewReturn() &&
                  EncodeKscSaveGraph(snapshot(words))==EncodeKscSaveGraph(finished),
                  "Repeat card failed to return cleanly to the meeting");
        }
    }
    // A free first visit includes the relationship and suffix questions.
    // The tenth first visit with a notebook prize is tested with the awards.
    const auto fresh_card=peer.OfferFriendCard(false,identity+16);
    for(unsigned path=0;path<9;++path) {
        const bool fresh=path<4,deferred=path==8;
        const unsigned reply=path%4,lead=fresh?4:2;
        const unsigned recipient=fresh?603:row;
        const auto& card=fresh?fresh_card:offer;
        const std::string subject=fresh?std::string(other.text()):alias;
        const auto restored=EncodeKscSaveGraph(snapshot(history));
        std::size_t used=0;
        const auto src=DecodeKscSaveGraph(restored.data(),restored.size(),used);
        words.RestoreSaveTables(src.children.at(0),src.children.at(1));
        bag.RestoreSaveTable(src.children.at(2));
        talk.SetCalendarMinute(930+reply);
        Check(used==restored.size() && !talk.rumors().candidates() && talk.BeginFriendsExchange(7,bag),
              "Card story could not start");
        bool pressed=false,received=false,spoke=false,named=false,returned=false;
        unsigned asks=0;
        for(unsigned tick=0;tick<12000 && !talk.finished();++tick) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(auto bound=talk.random_requested()) {
                Check(*bound>0,"Empty card story draw");
                talk.SupplyRandom(rng.NextC3234()%*bound);
            }
            if(auto ticket=talk.meeting_request()) {
                Check(!received && asks==1 && ticket->mode==MeetingMode::cards && !ticket->venue,
                      "Mismatched story meeting");
                CheckRepeatHandoff(talk,body,font,rng,actor,reply%2,card,recipient);
                if(deferred) {
                    // A phone acknowledgment has priority over the story.
                    KscSaveValue question{0x90000007u,{},std::vector<KscSaveValue>(7)};
                    question.children[0].word=0x20600013u;
                    question.children[1].word=0x20000259u;
                    question.children[2].word=0x300003a6u;
                    words.ReceiveCardQuestion(recipient,question);
                }
                for(const std::string& bad:{std::string(65,'X'),std::string("A\0B",3),std::string("\x81")}) {
                    bool refused=false;
                    try { talk.FinishPeerMeeting(true,recipient,false,bad); }
                    catch(const std::logic_error&) { refused=true; }
                    Check(refused && talk.card_phase()==RoomTalkState::CardPhase::returned,
                          "Invalid story consumed a card handoff");
                }
                talk.FinishPeerMeeting(true,recipient,false,"RAIN");
                received=true;
            }
            unsigned keys=0;
            const unsigned selection=asks>=lead && asks<lead+2 ? (reply>>(asks-lead))&1u : 0u;
            if(talk.answer_interactive()) {
                const auto options=fresh && asks==2?5u:fresh && asks==3?7u:2u;
                Check(asks<(deferred?lead:lead+2) &&
                      (!asks ? talk.answer_options()==places : received && talk.answer_options().size()==options)
                      && (asks!=lead+1 || (named && spoke)),"Unexpected question in card story");
                if(!pressed) keys=talk.answer_cursor()==selection?0x2000:0x40;
            }
            talk.Step(keys,true,body.command_ready(),&font,false,{},&rng);
            pressed=keys!=0;
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto at=talk.ordinary_frontier()) throw std::runtime_error("Card story stopped at "+std::to_string(*at));
            if(auto command=talk.actor_command()) Check(body.Request(*command),"Missing card story motion");
            body.SetMood(talk.mood());
            if(keys==0x2000) {
                Check(talk.answer_closing() && talk.last_answer()==int(selection+1),"Lost story choice");
                ++asks;
            }
            if(talk.visible() && talk.message_revealed() && asks>=lead && !returned &&
               talk.text().find(subject)!=std::string::npos)
                named=true;
            if(talk.visible() && talk.message_revealed() && talk.text().find("RAIN")!=std::string::npos) {
                Check(!deferred && !returned && received && asks==lead+1,"Misplaced story");
                spoke=true;
            }
            if(auto result=talk.TakeCardInterviewReturn()) {
                Check(!returned && *result==recipient && words.FieldText(recipient,13)==subject &&
                      (deferred ? !spoke && asks==lead : named && spoke && asks==lead+2),"Story escaped its interview");
                returned=true;
            }
        }
        if(deferred) {
            RoomRumors restored;
            restored.RestoreSaveTable(talk.rumors().SaveTable());
            Check(restored.candidates()==1 && restored.Take(0)==RoomRumors::Pair{subject,"RAIN"} &&
                  !restored.candidates(),"Missing deferred story after card question");
        }
        Check(returned && talk.finished() && talk.ordinary_source_return() && talk.counted_contact() &&
              talk.friends_reset_contact_timer() && talk.rumors().candidates()==unsigned(deferred) && !talk.TakeCardInterviewReturn(),
              "Story did not return to the meeting");
        std::cout<<"Story interview actor "<<actor<<" row "<<recipient<<" reply "<<(deferred?0:reply+1)
                 <<" stored "<<deferred<<" return 1"<<std::endl;
    }
    Check(numbered==6 && short_form==2 && choices[0]==4 && choices[1]==4 && returns==8,
          "Incomplete repeat card branches");
    RecordProgram(meetings,*script);

    // The last interview left a story for later and two same-name contacts.
    // Retry on this very room after a withdrawal, without restoring any tables.
    const auto kept=[&] {
        auto story=talk.ContactHistoryTables();
        KscSaveValue state{0x90000007u,{},{words.FriendCard(600),words.FriendCard(601),
            words.FriendCard(row),words.QuestionSaveTable(),bag.SaveTable(),
            talk.rumors().SaveTable(),story[0]}};
        // The ordinary farewell can refresh the search and conversation marks.
        for(unsigned i=0;i<3;++i) {
            auto& fields=state.children[i].children;
            fields[11].word&=~2u;
            fields[17]={};
            // FriendCard returns the array body. A nested array needs its reference.
            state.children[i]={0xb0000000u,{},{state.children[i]}};
        }
        return EncodeKscSaveGraph(state);
    };
    const auto baseline=kept();
    for(bool share:{false,true}) {
        using Phase=RoomTalkState::CardPhase;
        Check(talk.BeginFriendsExchange(7,bag),"Cannot reopen cards in the same room");
        bool pressed=false,selected=false,withdrew=false;
        for(unsigned tick=0;tick<12000 && !talk.finished();++tick) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(auto bound=talk.random_requested()) {
                Check(*bound>0,"Empty withdrawal draw");
                talk.SupplyRandom(rng.NextC3234()%*bound);
            }
            if(auto ticket=talk.meeting_request()) {
                Check(selected && !withdrew && ticket->mode==MeetingMode::cards && !ticket->venue,
                      "Unexpected ticket after withdrawal");
                CheckRepeatHandoff(talk,body,font,rng,actor,0,offer,row,true);
                Check(talk.card_phase()==Phase::consent && !talk.approved_card() && kept()==baseline,
                      "Preview changed the local notebook");
                talk.FinishPeerMeeting(false,std::nullopt,share);
                Check(talk.card_phase()==Phase::inactive && !talk.meeting_request() &&
                      !talk.approved_card() && !talk.BeginFriendsExchange(7,bag),
                      "Cancellation did not leave the farewell in control");
                withdrew=true;
            }
            unsigned keys=0;
            if(talk.answer_interactive()) {
                Check(!selected && talk.answer_options()==places,"Unexpected interview on withdrawal");
                if(!pressed) keys=talk.answer_cursor()?0x40:0x2000;
            }
            talk.Step(keys,true,body.command_ready(),&font,false,{},&rng);
            pressed=keys!=0;
            if(keys==0x2000) selected=true;
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            Check(!talk.ordinary_frontier() && !talk.TakeCardInterviewReturn(),
                  "Withdrawal ran an interview or reached an unsupported command");
            if(auto command=talk.actor_command()) Check(body.Request(*command),"Missing withdrawal motion");
            body.SetMood(talk.mood());
        }
        Check(withdrew && talk.finished() && talk.ordinary_source_return() && talk.counted_contact() &&
              talk.friends_reset_contact_timer() && !talk.TakeVisitorContact() && !talk.meeting_request() &&
              !talk.approved_card() && talk.card_phase()==Phase::inactive &&
              CountIntroductionFriends(words)==2 && kept()==baseline,
              "Withdrawing a card changed local data or left the meeting open");
    }
    std::cout<<"Actor "<<actor<<" card handoffs across visits "<<returns<<" seats "
             <<choices[0]<<","<<choices[1]<<" messages "<<returns*2<<std::endl;
    std::cout<<"Actor "<<actor<<" repeat card row "<<row<<" visits 2,10,11,20 numbered "<<numbered
             <<" short "<<short_form<<" choices "<<choices[0]<<","<<choices[1]<<" returns "<<returns<<std::endl;
}
