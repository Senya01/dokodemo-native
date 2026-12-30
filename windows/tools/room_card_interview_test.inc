// The component takes over the transport at GAME49. The offer comes from
// another initialized vocabulary. Both questionnaires and the nickname
// keyboard use their normal input handlers.
std::string EditCardSuffix(const std::filesystem::path& dir,const recovered::PackageView& font,
                           gameplay::RoomTalkState& talk,bool cancel,bool with_draft,bool long_name) {
    using Editor=gameplay::RoomWordEntry;
    Check(talk.word_entry_requested() && !talk.keyboard_initial_reading() && !talk.visitor_phone_requested(),
          "Wrong card suffix keyboard mode");
    Editor editor;
    std::string error;
    if(!editor.Load(dir.parent_path()/"title",error)) throw std::runtime_error(error);
    editor.Open(0);
    auto advance=[&](unsigned frames) { while(frames--) editor.Step(0,&font); };
    auto tap=[&](unsigned button) { editor.Step(button,&font); advance(6); };
    advance(10);
    Check(editor.phase()==Editor::Phase::editing,"Card suffix editor did not open");
    std::string suffix;
    if(cancel) {
        constexpr unsigned up=0x10,right=0x20,left=0x80,triangle=0x1000,circle=0x2000,cross=0x4000,square=0x8000;
        if(with_draft) {
            tap(circle); tap(circle); tap(right);
            const auto kana=editor.composition();
            editor.Step(right,&font); // Switch to the alphabet.
            for(unsigned i=0;i<6;++i) editor.Step(square,&font);
            Check(editor.page()==1 && editor.row()==1 && editor.column()==0 &&
                  kana.size()==2 && editor.composition()==kana,"Held Square escaped the page turn");
            advance(1);
            for(unsigned key:{right,up,circle,circle}) tap(key);
            Check(editor.composition()==kana+"A","Alphabet switch lost the pending suffix");
        }
        tap(square); tap(left); tap(left); // DONE to CANCEL.
        Check(editor.row()==4 && editor.column()==0,"Card suffix cancellation not selected");
        if(with_draft) {
            const auto draft=editor.composition();
            tap(triangle); tap(right);
            Check(editor.choosing_candidate() && editor.candidate_count()==2 &&
                  editor.candidate_index()==1 && editor.candidate_texts()[1]==draft,"Wrong suffix candidate");
            editor.Step(cross|left,&font);
            editor.Step(cross,&font);
            Check(!editor.choosing_candidate() && editor.page()==1 && editor.column()==0 && editor.row()==4 &&
                  editor.composition()==draft && editor.written().empty() && editor.SaveHistory().empty(),
                  "Dismissing candidates also moved focus, erased or learned the suffix");
            tap(cross|circle); // Only Circle is fresh on CANCEL.
        } else tap(circle);
    } else {
        if(long_name) {
            // Seven full-width waves from group 9, then the center kana.
            constexpr unsigned up=0x10,right=0x20,down=0x40,left=0x80,circle=0x2000;
            for(unsigned key:{down,down,left}) tap(key);
            std::string marks;
            for(unsigned i=0;i<7;++i) {
                for(unsigned key:{circle,right,right,right,circle}) tap(key);
                marks+="\x81\x60";
            }
            Check(editor.composition()==marks,"Missing card suffix marks");
            for(unsigned key:{up,up,right}) tap(key);
        }
        tap(0x2000);
        Check(editor.picking(),"Missing card suffix kana picker");
        tap(0x2000);
        suffix=editor.composition();
        Check(!editor.picking() && !suffix.empty(),"Missing card suffix kana");
        tap(0x8000); tap(0x8000); tap(0x8000); // Select DONE, commit, close.
    }
    advance(10);
    Check(editor.phase()==(cancel?Editor::Phase::closed_empty:Editor::Phase::closed_word) &&
          editor.written()==suffix && editor.reading().empty()==cancel,"Wrong card suffix editor result");
    talk.FinishWordEntry(editor.written(),editor.reading());
    return suffix;
}

void CheckCardInterview(const std::filesystem::path& dir,const recovered::PackageView& font,
                        unsigned actor,gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                        gameplay::RoomInventory& bag,bool disclose=false,bool close_friend=false) {
    // One choice per actor covers all five replies. ROBO 7619 and 751B
    // store the selected direction and its reciprocal on a fresh card.
    struct Path { unsigned prompt,reaction,relation,address; };
    constexpr Path routes[]{
        {0x7755,0xbaa3,132,1}, {0x77a0,0xc5d8,66,3}, {0x77a2,0xb9e7,33,5},
        {0x772d,0xc76d,264,7}, {0x76ba,0xc423,528,7}
    };
    Check(actor<5,"Unknown card interview actor");
    auto route=routes[actor];
    if(close_friend) {
        Check(actor==2,"Unexpected alternate card interview");
        route.relation=132;
    }
    const bool manual=actor==3,cancel=actor==4;
    const unsigned counts[]{5,2,5,7,2}, choices[]{0,actor%2,close_friend ? 0u : actor,route.address-1,0};
    const unsigned expected_asks=manual?5:4;
    gameplay::ProfileText nick,name,phone;
    const bool long_name=manual && !disclose;
    bool preview=false;
    const auto partner=long_name?"\x82\xc8\x81\x60\x81\x60\x81\x60":"MINA";
    Check(nick.Assign("KUMA") && name.Assign(partner),"Cannot name the incoming card");
    if(disclose) Check(phone.Assign("123-4567"),"Cannot enter a phone number");
    const auto profile=gameplay::AdoptProfile((actor+1)%5,nick,name,2,1980,1,1,1,phone,{0,0,0,12,19,11,2026});
    gameplay::RoomVocabulary peer;
    std::string error;
    if(!peer.Load(dir,profile,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"First card interview");
    peer.SetCalendarMinute(613);
    peer.StartActorScript(rng.NextC3234(),&rng);
    const auto offer=peer.OfferFriendCard(disclose,0x08000000u+actor);
    auto& words=talk.vocabulary();
    const auto questions=gameplay::EncodeKscSaveGraph(words.QuestionSaveTable().children.at(0));
    const auto player=gameplay::EncodeKscSaveGraph(words.OwnFriendCard());
    Check(gameplay::CountIntroductionFriends(words)==0 && !talk.TakeCardInterviewReturn() &&
          talk.BeginFriendsExchange(7,bag),"Could not begin the first card interview");
    unsigned row=0,asks=0,returns=0;
    bool pressed=false,prompt=false,reaction=false,edited=false;
    std::string address,default_address;
    gameplay::KscSaveValue expected;
    for(unsigned tick=0;tick<16000 && !talk.finished();++tick) {
        if(!body.Advance()) throw std::runtime_error(body.error());
        if(auto bound=talk.random_requested()) {
            Check(*bound>0,"Empty card interview draw");
            talk.SupplyRandom(rng.NextC3234()%*bound);
        }
        if(auto ticket=talk.meeting_request()) {
            Check(!row && asks==1 && ticket->mode==gameplay::MeetingMode::cards && ticket->venue==0 &&
                  words.FriendCardSlot(offer)==601,"Wrong first card handoff");
            row=words.ReceiveFriendCard(offer);
            expected=words.FriendCard(row);
            Check(row==601 && expected.children.at(19).word==0x28000000u+actor &&
                  expected.children.at(20).word==0x20000001 && !words.FieldInt(row,12) &&
                  !words.HasField(row,13),"Registration pre-answered the card interview");
            default_address=words.ResolveDisplayName(row).text;
            talk.FinishPeerMeeting(true,row);
            Check(!talk.meeting_request() && !talk.TakeCardInterviewReturn(),"Premature card interview return");
        }
        if(talk.word_entry_requested()) {
            Check(asks==4 && !edited && route.address==7,"Unexpected card suffix editor");
            const auto suffix=EditCardSuffix(dir,font,talk,cancel,cancel && !disclose,long_name);
            address=cancel?default_address:std::string(name.text())+suffix;
            edited=true;
        }
        // INU 4AAF calls 42BF. The two adjacent substitutions at 42C7
        // form one group of eleven glyphs before the last kana.
        if(long_name && edited && !preview && talk.message_pc()==0x42c7 && talk.message_revealed()) {
            const float width=16.f*talk.cols();
            Check(width==144.f && address.size()==24 && talk.text().find(address)==0 &&
                  gameplay::MeasureUiText(address.substr(0,22),font)>width,
                  "Missing oversized partner name in the confirmation");
            std::string visible;
            for(const auto& line:talk.lines()) {
                Check(gameplay::MeasureUiText(line,font)<=width,"Partner name clipped by the balloon");
                visible+=line;
            }
            Check(visible.find(address)!=std::string::npos,"Partner name lost glyphs while wrapping");
            preview=true;
        }
        unsigned keys=0;
        if(talk.answer_interactive()) {
            const auto& options=talk.answer_options();
            Check(asks<expected_asks && options.size()==counts[asks],"Wrong card interview ASK sequence");
            if(asks==0) Check(!row && options==places,"Wrong location list for first card interview");
            else Check(row==601 && !returns,"Card interview ASK outside its meeting");
            if(asks==2) Check(prompt && !words.FieldInt(row,12),"Opinion set before the relationship answer");
            if(asks==3) {
                Check(reaction && words.FieldInt(row,12)==int(route.relation) && !words.HasField(row,13),
                      "Wrong relationship or premature nickname");
                if(route.address==1) address=name.text();
                else if(route.address<7) {
                    address=options[choices[asks]];
                    Check(address.find(name.text())==0 && address.size()>name.text().size(),"Missing offered suffix");
                }
            }
            if(asks==4) Check(manual && edited && (!long_name || preview) && !words.HasField(row,13),
                              "Unexpected suffix confirmation");
            if(!pressed) keys=talk.answer_cursor()==choices[asks]?0x2000:0x40;
        }
        talk.Step(keys,true,body.command_ready(),&font,false,{},&rng);
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Card interview stopped at "+std::to_string(*pc));
        if(auto command=talk.actor_command())
            Check(body.Request(*command),"Missing card interview actor command");
        body.SetMood(talk.mood());
        pressed=keys!=0;
        if(keys==0x2000) {
            Check(talk.answer_closing() && talk.last_answer()==int(choices[asks]+1),"Lost card interview button");
            ++asks;
        }
        if(talk.visible() && talk.message_pc()==route.prompt)
            prompt=talk.text().find(default_address)!=std::string_view::npos &&
                   talk.message_word_rows()==std::vector<int>{int(row)};
        if(talk.visible() && talk.message_pc()==route.reaction) reaction=true;
        if(auto returned=talk.TakeCardInterviewReturn()) {
            Check(!returns && *returned==row && row==601 && asks==expected_asks && !address.empty() &&
                  !talk.TakeCardInterviewReturn() && !talk.finished() && !talk.counted_contact() &&
                  !talk.friends_reset_contact_timer(),"Wrong or duplicate card interview return");
            expected.children.at(12)={0x20000000u|route.relation,{},{}};
            expected.children.at(13)={0x50000000u,address,{}};
            Check(gameplay::EncodeKscSaveGraph(words.FriendCard(row))==gameplay::EncodeKscSaveGraph(expected) &&
                  gameplay::EncodeKscSaveGraph(words.QuestionSaveTable().children.at(0))==questions &&
                  gameplay::EncodeKscSaveGraph(words.OwnFriendCard())==player,"Card interview changed unrelated fields");
            ++returns;
        }
    }
    Check(returns==1 && edited==(manual || cancel) && talk.finished() && talk.ordinary_source_return() &&
          talk.counted_contact() && talk.friends_reset_contact_timer() && !talk.meeting_request() &&
          !talk.TakeCardInterviewReturn() && !talk.TakeVisitorContact() && gameplay::CountIntroductionFriends(words)==1 &&
          words.FieldInt(row,12)==int(route.relation) && words.FieldText(row,13)==address,
          "Card interview lost its parent or its recorded answer");
    std::cout<<"Actor "<<actor<<" first card interview row "<<row<<" answer "<<choices[2]+1
             <<" relation "<<words.FieldInt(row,12)<<" address "<<route.address
             <<" keyboard "<<(manual?"manual":cancel?"cancel":"none")
             <<" asks "<<asks<<" returns "<<returns<<std::endl;
}
