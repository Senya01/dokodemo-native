// Include after room_friend_request_test.inc. The same incoming card
// occupies different rows on the two installations.
void CheckQuestionRouting(const std::filesystem::path& media) {
    using namespace gameplay;
    recovered::RngNativeOwner rng;
    rng.ImportCurrentState64(8675309,1,"Addressed question routing");
    const auto load=[&](const char* player) {
        ProfileText nickname,name,phone;
        Check(nickname.Assign("POKE") && name.Assign(player),"Invalid mail test name");
        const auto profile=AdoptProfile(0,nickname,name,2,1980,1,1,1,phone,{0,0,0,12,19,11,2026});
        std::string error;
        RoomVocabulary words;
        if(!words.Load(media,profile,error)) throw std::runtime_error(error);
        words.SetCalendarMinute(10);
        words.StartActorScript(rng.NextC3234(),&rng);
        return words;
    };
    auto sender=load("HANA"),peer=load("SORA");
    const auto peer_zero=peer.OfferFriendCard(false,0), peer_one=peer.OfferFriendCard(false,1);
    Check(sender.ReceiveFriendCard(peer_one)==601 && sender.ReceiveFriendCard(peer_zero)==602 &&
          peer.ReceiveFriendCard(sender.OfferFriendCard(false,2))==601,"Wrong test card order");
    const auto freeze=[](const RoomVocabulary& words) {
        return EncodeKscSaveGraph(words.QuestionSaveTable().children.front());
    };
    const auto queue=[&](unsigned i,unsigned slot,unsigned flags) {
        sender.WriteQuestionField(i,0,flags);
        sender.WriteQuestionField(i,1,0x20000000u|slot);
        sender.WriteQuestionField(i,2,0x30000001u);
    };
    queue(0,602,0x20200402);
    queue(1,602,0x20200802);
    queue(2,601,0x20220004); // Incoming, so even the correct friend gets nothing.
    queue(3,603,0x20220002); // An unused row does not establish an identity.
    const auto initial=freeze(sender);
    const auto untouched=freeze(peer);
    auto control=rng;
    for(const auto& stranger:{peer_one,peer.OfferFriendCard(false,3)}) {
        const auto empty=sender.OfferCardQuestion(stranger,rng);
        Check(empty.word==0x90000007u && empty.children.size()==7,"Invalid empty question");
        peer.ReceiveCardQuestion(601,empty);
        Check(freeze(sender)==initial && freeze(peer)==untouched &&
              rng.Snapshot().seed==control.Snapshot().seed,"Leaked a question or spent an extra draw");
    }
    const auto i=control.NextC3234()%2;
    const auto note=sender.OfferCardQuestion(peer_zero,rng);
    Check(rng.Snapshot().seed==control.Snapshot().seed && note.children[1].word==0x2000025au &&
          note.children[0].word==(i?0x20200803u:0x20200403u) &&
          sender.QuestionField(i,0)==note.children[0].word && sender.QuestionField(i,2)==0x3000000au &&
          sender.QuestionField(1-i,2)==0x30000001u,"Wrong send mark, target, time or random selection");
    sender.WriteQuestionField(i,0,0);
    (void)control.NextC3234();
    const auto single=sender.OfferCardQuestion(peer_zero,rng);
    Check(rng.Snapshot().seed==control.Snapshot().seed &&
          single.children[0].word==(i?0x20200403u:0x20200803u),"Single choice did not consume one draw");

    unsigned rejected=0;
    const auto reject=[&](KscSaveValue bad) {
        try {
            peer.ReceiveCardQuestion(601,bad);
        } catch(const std::runtime_error&) {
            Check(freeze(peer)==untouched,"Invalid message modified the queue");
            ++rejected;
            return;
        }
        throw std::runtime_error("Invalid message reached the recipient");
    };
    auto bad=note;
    bad.children.pop_back();
    reject(bad);
    bad=note;
    bad.children[4].children.push_back({});
    reject(bad);
    for(const auto flags:{0x20000003u,0x20200402u,0x20200603u,0x20200407u}) {
        bad=note;
        bad.children[0].word=flags;
        reject(bad);
    }
    for(const auto slot:{0u,0x20000258u,0x200002bcu}) {
        bad=note;
        bad.children[1].word=slot;
        reject(bad);
    }
    bad=note;
    bad.children[2].word=0x2000000a;
    reject(bad);
    for(const auto flags:{0x20200803u,0x20600013u}) {
        bad=note;
        bad.children[0].word=flags;
        bad.children[4]={0x50000000u,"123",{}};
        reject(bad);
    }
    bad=note;
    bad.children[0].word=0x20200213u;
    for(unsigned k=3;k<7;++k) bad.children[k]={0x50000000u,std::to_string(k),{}};
    reject(bad);
    bad.children[6]=bad.children[3];
    for(const auto* raw:{"","\x16" "1\x16","\n","\x82"}) {
        bad.children[5].text=raw;
        reject(bad);
    }
    bad=note;
    bad.children[0].word=0x20200413u;
    bad.children[3]={0x50000000u,"DOB",{}};
    bad.children[4]={0x50000000u,"YES",{}};
    bad.children[5].word=0x20800230u;
    reject(bad);
    Check(rejected==18,"Missing refusal cases");

    // A nonempty incoming note uses the receiver's row and time, including
    // when it must replace one of two equally old entries in a full table.
    peer.SetCalendarMinute(25);
    for(unsigned row=0;row<20;++row) {
        peer.ReceiveCardQuestion(601,note);
        Check(peer.QuestionField(row,0)==((note.children[0].word&~3u)|4u) &&
              peer.QuestionField(row,1)==0x20000259u && peer.QuestionField(row,2)==0x30000019u,
              "Wrong local recipient, time, flags or free slot");
    }
    for(unsigned row:{4,17}) {
        peer.WriteQuestionField(row,2,0x30000003u);
        peer.WriteQuestionText(row,6,"old");
    }
    peer.SetCalendarMinute(26);
    // Keep the tied oldest entries intact until a readable question arrives.
    const auto full=freeze(peer);
    auto damaged=single;
    damaged.children[0].word=0x20200103u;
    damaged.children[3]={0x50000000u,"A",{}};
    for(const auto* raw:{"\x7f","\xa0\x40","\x82\x16","\x82\x7f","\x82\xfd"}) {
        damaged.children[5]={0x50000000u,raw,{}};
        bool refused=false;
        try { peer.ReceiveCardQuestion(601,damaged); }
        catch(const std::runtime_error&) { refused=true; }
        Check(refused && freeze(peer)==full,"Unreadable question displaced a pending entry");
    }
    peer.ReceiveCardQuestion(601,single);
    Check(peer.QuestionField(4,2)==0x3000001au && !peer.QuestionField(4,6) && peer.QuestionText(4,6).empty() &&
          peer.QuestionField(17,2)==0x30000003u && peer.QuestionText(17,6)=="old",
          "Full mailbox chose the wrong victim or retained old text");
    std::cout<<"Question routing draws 2 empty 2 local 601 remote 602 full 20 rejected "<<rejected<<'\n';
}
