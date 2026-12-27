// End-to-end identity transfer from each live vocabulary to every local diary.
void CardDiaryTests(const std::filesystem::path& game) {
    using namespace dokodemo::gameplay;
    using namespace calendar_diary_checks;
    const auto media=game/"assets/game/post-profile";
    const RetailSaveProfile::Calendar calendar{0,0,30,14,1,1,2026};
    const auto owner=[&](unsigned actor,bool visitor) {
        ProfileText nickname,player,phone;
        Require(nickname.Assign(visitor?"KUMA":"POKO") && player.Assign(visitor?"MINA":"AKI") &&
                phone.Assign(visitor?"789":"123"),"Cannot initialize exchange profile");
        const auto profile=AdoptProfile(actor,nickname,player,2,1980,1,1,1,phone,calendar);
        std::string error;
        RoomVocabulary words;
        Require(words.Load(media,profile,error),"Cannot load card vocabulary");
        RngNativeOwner init;
        init.ImportCurrentState64(1,actor+1,"calendar meeting setup");
        words.SetCalendarMinute(Minute(4,9));
        words.StartActorScript(0,&init);
        return words;
    };
    std::array<KscSaveValue,5> cards;
    for(unsigned other=0;other<5;++other) {
        const auto partner=owner(other,true);
        cards[other]=partner.OwnFriendCard();
        const auto& row=cards[other].children;
        Require(row.at(22).word==0x20000000u+other && row.at(1).text=="MINA" && row.at(21).text=="KUMA",
                "The sender card does not identify its actual companion");
    }
    unsigned pairs=0,kept=0,replaced=0;
    for(unsigned actor=0;actor<5;++actor) {
        const auto source=ReadCatalog(media,actor);
        const auto own=owner(actor,false);
        RoomMessages clean;
        std::string error;
        Require(clean.LoadDiary(media,actor,0,own,error),"Cannot load card diary");
        for(unsigned other=0;other<5;++other) {
            auto words=own;
            const auto row=words.ReceiveFriendCard(cards[other]);
            const auto peer=words.FriendCard(row);
            Require(row==601 && peer.children[22].word==0x20000000u+other,"Received actor was lost");
            auto saved=words.DictionarySaveTable();
            // The earlier Windows release always wrote a Toro identity here.
            saved.children[0].children[600].children[0].children[22].word=0x20000000;
            const auto cold=own.WithSaveTables(saved,words.QuestionSaveTable());
            Require(Same(cold.OwnFriendCard(),own.OwnFriendCard()) && Same(cold.FriendCard(row),peer),
                    "Restoring a previous card affected either participant");
            auto messages=clean;
            RngNativeOwner rng;
            rng.ImportCurrentState64(1+other,actor+5,"calendar meeting participant");
            auto expected=rng;
            expected.NextC3234();
            auto ref=clean;
            SetFriend(ref,other);
            Require(messages.RememberCardMeeting(peer,rng) && Seed(rng)==Seed(expected) &&
                    Same(messages.SaveTable(),ref.SaveTable()),"Meeting selected the wrong participant");
            const auto meeting=messages.SaveTable();
            messages.Clear();
            messages.RestoreSaveTable(meeting);
            words.BeginConversation();
            auto reference=words;
            const auto& family=source.friends[other];
            const unsigned id=family.at(expected.NextC3234()%family.size());
            Coverage counts;
            const auto text=ExpectedText(source,id,reference,expected,counts);
            const auto selected=messages.SelectCalendarDiary(0x260409,{words,rng,"POKO","AKI",{}});
            const auto diary=messages.SaveTable();
            Require(selected && *selected==id && diary.children.at(0).children.at(2).text==text &&
                    text.find("$_")==text.npos && Seed(rng)==Seed(expected),
                    "Meeting did not supply the actor pair and names for the diary");
            ++pairs;

            unsigned seen=0;
            for(unsigned trial=0;trial<1000 && seen!=1023;++trial) {
                rng.ImportCurrentState64(trial+1,19,"keep or replace a meeting");
                expected=rng;
                expected.NextC3234();
                const unsigned draw=expected.NextC3234()%10;
                if(seen&(1u<<draw)) continue;
                seen|=1u<<draw;
                auto repeated=clean;
                repeated.RestoreSaveTable(meeting);
                const auto next=(other+1)%5;
                const bool changed=repeated.RememberCardMeeting(cards[next],rng);
                auto final=clean;
                SetFriend(final,draw<=6?other:next);
                Require(changed==(draw>6) && Seed(rng)==Seed(expected) && Same(final.SaveTable(),repeated.SaveTable()),
                        "Wrong replacement decision or RNG consumption after another meeting");
                if(changed) ++replaced; else ++kept;
            }
            Require(seen==1023,"Missing repeat meeting decision");
        }
    }
    std::cout<<"Card diaries actors 5 pairs "<<pairs<<" retained "<<kept<<" replaced "<<replaced<<"\n";
}
