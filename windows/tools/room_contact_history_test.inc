void CheckContactHistory(const Talk& cold,const Talk& yes,const Talk& no,const Font& font) {
    using gameplay::KscSaveValue;
    auto pack=[](const std::array<KscSaveValue,3>& fields) {
        return gameplay::EncodeKscSaveGraph({0x90000003u,{}, {fields.begin(),fields.end()}});
    };
    const auto accepted=yes.ContactHistoryTables(), declined=no.ContactHistoryTables();
    auto field=[](const auto& history,unsigned bank,unsigned index)->const KscSaveValue& {
        return history.at(bank).children.at(0).children.at(index);
    };
    const auto initial=cold.ContactHistoryTables();
    Require(field(initial,1,3).word==0 && field(initial,2,3).word==0 &&
            field(accepted,1,3).word==0x20000004 && field(accepted,2,3).word==0x20000004 &&
            field(declined,1,3).word==0x20000004 && field(declined,2,3).word==0x20000000,
            "86 must occupy bit 2 in word 3 with NIL distinct from the cleared integer");
    Require(field(accepted,0,0).word==0x60000000 && !field(accepted,0,0).text.empty(),
            "The affirmative contact lost its note");
    // A genuine affirmative answer supplied the contact note. Review only
    // consumes the draw. A cancelled card keeps the original history.
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,1,"Review a story");
    auto control=draws;
    Require(!cold.HasCardStory() && !cold.PreviewCardStory(draws) &&
            draws.Snapshot().seed==control.Snapshot().seed,"Empty history consumed a draw");
    auto available=yes;
    auto selection=available.PreviewCardStory(draws);
    control.NextC3234();
    Require(available.HasCardStory() && selection && !selection->slot && selection->text==field(accepted,0,0).text &&
            available.MatchesCardStory(*selection) && draws.Snapshot().seed==control.Snapshot().seed &&
            pack(available.ContactHistoryTables())==pack(accepted),"Review changed the story or draw count");

    KscSaveValue question{0x90000007u,{},std::vector<KscSaveValue>(7)};
    const auto original=gameplay::EncodeKscSaveGraph(question);
    using Note=gameplay::VisitingCardNote;
    const auto plain=Note{question,{}}.Record();
    Require(gameplay::EncodeKscSaveGraph(plain)==original && Note::Read(plain).story.empty(),
            "Default question packet changed");
    const auto extra=Note{question,selection->text}.Record();
    const auto encoded=gameplay::EncodeKscSaveGraph(extra);
    std::size_t consumed=0;
    const auto decoded_note=Note::Read(gameplay::DecodeKscSaveGraph(encoded.data(),encoded.size(),consumed));
    Require(consumed==encoded.size() && decoded_note.story==selection->text &&
            gameplay::EncodeKscSaveGraph(decoded_note.question)==original,"Story lost the original question");
    auto invalid=[](const auto& action) {
        try { action(); } catch(const std::invalid_argument&) {return true;}
        return false;
    };
    std::string kana;
    for(unsigned i=0;i<64;++i) kana+="\x82\xa0";
    Require(Note::Read(Note{question,kana}.Record()).story==kana,"A 64-character story must fit");
    for(const std::string& bad:{std::string("\x81"),std::string("\x81\x30"),std::string("\x81\x40 "),
                                std::string("A\0B",3),std::string("\t"),std::string(65,'A'),kana+"A"}) {
        auto wrong=extra;
        wrong.children.back().text=bad;
        Require(invalid([&]{Note{question,bad}.Record();}) && invalid([&]{Note::Read(wrong);}),
                "Invalid story passed a card boundary");
    }
    for(unsigned i=0;i<5;++i) {
        auto wrong=extra;
        if(!i) wrong.children.pop_back();
        if(i==1) wrong.children.back().word=0x20000000u;
        if(i==2) wrong.children.back().children.push_back({});
        if(i==3) wrong.children.back().text.clear();
        if(i==4) wrong.word=0x90000007u;
        Require(invalid([&]{Note::Read(wrong);}),"Malformed card story packet accepted");
    }
    auto changed=*selection;
    changed.text+="!";
    bool stale=false;
    try { available.CommitCardStory(changed); } catch(const std::logic_error&) { stale=true; }
    Require(stale && !available.MatchesCardStory({5,"X"}) &&
            pack(available.ContactHistoryTables())==pack(accepted),"Stale preview consumed a story");
    available.CommitCardStory(*selection);
    auto after=accepted;
    auto& notes=after[0].children.front().children;
    notes[0]={};
    Require(pack(available.ContactHistoryTables())==pack(after) && !available.MatchesCardStory(*selection),
            "Consuming the reviewed story changed another field");
    notes[4]={0x60000000u,"LATE"};
    available.RestoreContactHistory(after,yes.ProgressFlagWords());
    control.NextC3234();
    Require(available.HasCardStory() && !available.PreviewCardStory(draws) &&
            control.Snapshot().seed==draws.Snapshot().seed && pack(available.ContactHistoryTables())==pack(after),
            "A gap in the five contact slots must remain a gap");

    auto bytes=pack(accepted);
    std::size_t used=0;
    auto decoded=gameplay::DecodeKscSaveGraph(bytes.data(),bytes.size(),used);
    Require(used==bytes.size(),"Incomplete history round trip");
    std::array<KscSaveValue,3> restored{decoded.children.at(0),decoded.children.at(1),decoded.children.at(2)};
    Talk owner=no;
    auto damaged=restored;
    damaged[2].children.front().children.back().word=0x70000000;
    bool refused=false;
    try { owner.RestoreContactHistory(damaged,yes.ProgressFlagWords()); } catch(const std::exception&) { refused=true; }
    Require(refused && pack(owner.ContactHistoryTables())==pack(declined),
            "A malformed final flag changed earlier contact tables");
    auto progress=yes.ProgressFlagWords();
    Require(progress[0].word>>28==2 && (progress[1].word & 0x20001000u)==0x20001000u,
            "First-day room lost its tagged source progress flags");
    owner.RestoreContactHistory(restored,progress);
    Require(owner.ProgressFlagWords()[0].word==progress[0].word &&
            owner.ProgressFlagWords()[1].word==progress[1].word,"Restored room flags changed");
    Require(pack(owner.ContactHistoryTables())==bytes,"Contact restore changed the saved word or note");
    RepeatVisit(owner,font,true);
}
