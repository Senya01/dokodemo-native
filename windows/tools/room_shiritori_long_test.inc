// Included inside shiritori_cue_checks. The two real game owners share only
// packets. Both use the normal vocabulary selection and final acknowledgement.
enum class LateReplay { none, written, reading };

void LongChain(const RoomVocabulary& source,unsigned length,LateReplay replay,
               unsigned change,unsigned elimination) {
    std::array<RoomVocabulary,2> books{source,source};
    std::vector<std::string> chain;
    for (unsigned i=0;i<length;++i) {
        // Unique kana with matching first and last sounds keep every link eligible.
        chain.push_back(std::string("\x82\xe0\x82")+char(0xa0+i)+"\x82\xe0");
        Learn(books[i%2],chain.back());
    }
    const unsigned loser=length%2, winner=1-loser;
    // The losing side also knows the peer's first play. Only the full shared
    // history prevents it from reusing that word when the fresh rows run out.
    Learn(books[loser],chain.at(winner));
    Session first(books[0],true),second(books[1],false);
    Session* peers[]{&first,&second};
    RoomExchangeSave scores[2];
    auto models=std::make_unique<RoomSceneModels>();
    constexpr unsigned date=0x261119;
    unsigned count_due[2]{},change_due[2]{},counts[2]{},slots[2]{},changes[2]{};
    unsigned passes=0,receipts=0,flush=0;
    bool retried=false;
    for (unsigned tick=1;tick<=6000;++tick) {
        if (tick==flush) {
            peers[winner]->link.pending=false;
            peers[loser]->link.incoming=Packet{3};
        }
        for (unsigned side=0;side<2;++side) {
            auto& s=*peers[side];
            auto& other=*peers[1-side];
            const unsigned before=s.match.turns();
            const auto sent=s.link.sent.size(),attempts=s.link.attempts.size();
            if (side==0 && before==30 && !retried) s.link.writable=false;
            const bool receive_pass=s.link.incoming==Packet{2};
            if (receive_pass) s.link.pending=true;
            std::vector<RoomSound> effects;
            const auto result=s.match.Poll(effects);
            const bool wrote=s.link.sent.size()!=sent;
            const bool sent_pass=wrote && s.link.sent.back()==Packet{2};
            if (!s.link.writable && s.link.attempts.size()!=attempts) {
                Require(!wrote && s.match.turns()==30 && s.link.attempts.back()==Play(chain.at(30)),
                        "A refused 31st play changed the history");
                s.link.writable=retried=true;
            }
            if (result==State::failed) {
                Require(replay!=LateReplay::none && side==1 && before==30 && counts[side]==30 &&
                        s.match.turns()==30 && s.match.last_word().text==chain.at(29) && !wrote &&
                        effects.empty() && retried,"Wrong rejection at the late replay boundary");
                other.link.connection=MeetingConnection::disconnected;
                Require(other.match.Poll(effects)==State::failed,"The rejected peer was awarded a win");
                for (unsigned i=0;i<2;++i)
                    Require(!peers[i]->match.CommitScore(scores[i],*models,date) && !scores[i].points(),
                            "A rejected chain earned a score");
                return;
            }
            std::vector<unsigned> expected;
            if (change && tick==change_due[side]) {
                expected.push_back(change);
                ++changes[side];
            }
            if (tick==count_due[side]) {
                expected.push_back(3);
                ++counts[side];
                change_due[side]=tick+30;
            }
            if (s.match.turns()!=before) {
                const bool local=side==before%2;
                Require(before<length && s.match.turns()==before+1 && s.match.last_word_local()==local &&
                        s.match.last_word().text==chain.at(before) && s.match.last_word().reading==chain.at(before) &&
                        result==State::playing && s.match.can_cancel() && wrote==local,
                        "Wrong sender, word or premature end of a long Shiritori game");
                expected.push_back(1);
                ++slots[side];
                count_due[side]=tick+((before && !local) ? 31 : 1);
            }
            if (sent_pass || receive_pass) {
                Require(before==length && counts[side]==length && (sent_pass ? side==loser : side==winner),
                        "A player passed before all legal words were used");
                expected.push_back(1);
                ++slots[side];
                if (elimination) expected.insert(expected.end(),2,elimination);
            }
            CheckEffects(effects,expected);
            if (wrote) {
                auto packet=s.link.sent.back();
                Require(!other.link.incoming,"Undelivered long-game packet");
                if (packet==Packet{3}) {
                    Require(receive_pass && ++receipts==1,"Unexpected Shiritori acknowledgement");
                    flush=tick+3; // Neither score can commit until delivery.
                } else {
                    if (sent_pass) ++passes;
                    else {
                        Require(packet==Play(chain.at(before)),"Wrong long-game play packet");
                        if (before==30 && replay!=LateReplay::none) {
                            const auto& original=chain.front();
                            const auto offset=replay==LateReplay::written ? 2u : 2u+original.size();
                            std::copy(original.begin(),original.end(),packet.begin()+offset);
                        }
                    }
                    other.link.incoming=std::move(packet);
                }
            }
            if (!flush || tick<flush) {
                Require(result==State::playing && !s.match.CommitScore(scores[side],*models,date) &&
                        !scores[side].points(),"A word or unflushed receipt ended the match");
            }
        }
        if (tick!=flush) continue;
        Require(replay==LateReplay::none && retried && passes==1 && receipts==1,
                "The long match bypassed a retry or the final handshake");
        for (unsigned side=0;side<2;++side) {
            auto& s=*peers[side];
            const auto result=side==winner ? State::won : State::lost;
            Require(s.match.state()==result && s.match.turns()==length && counts[side]==length &&
                    slots[side]==length+1 && changes[side]==(change ? length : 0u) &&
                    s.match.used_rows().size()==(length+1-side)/2,
                    "The two players disagreed on the final count or elimination");
            const auto& rows=s.match.used_rows();
            for (std::size_t j=0;j<rows.size();++j)
                Require(books[side].FieldText(rows[j],1)==chain.at(2*j+side),
                        "A replay or a peer's word was marked as a local play");
            s.Finished(result);
            const int total=int(length)+(side==winner ? 2 : 0);
            Require(s.match.CommitScore(scores[side],*models,date) &&
                    !s.match.CommitScore(scores[side],*models,date) && scores[side].points()==total &&
                    scores[side].rank()==(length<50 ? 0 : 1),"Wrong long-game result or a repeated award");
        }
        return;
    }
    throw std::runtime_error("The paired Shiritori game never reached elimination");
}

void CheckLongChains(const RoomVocabulary& words,unsigned change,unsigned elimination) {
    LongChain(words,31,LateReplay::none,change,elimination);
    LongChain(words,62,LateReplay::none,change,elimination);
    LongChain(words,31,LateReplay::written,change,elimination);
    LongChain(words,31,LateReplay::reading,change,elimination);
}
