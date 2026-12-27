// Included in shiritori_board_checks after Connect.
void CheckIntroduction(const KscSaveValue& card) {
    using Intro=ShiritoriIntroduction;
    using Status=Intro::State;
    const auto own=ShiritoriPlayer::FromCard(card);
    Require(own.has_value(),"The restored player has no Shiritori display fields");
    // Neither a private contact field nor bytes after the two strings may
    // enter this exchange. Vary them independently of the visible fields.
    auto private_card=card;
    private_card.children.at(19)={0x20000011u,{},{}};
    private_card.children.at(25)={0x50000000u,"555-0123",{}};
    const auto local=ShiritoriPlayer::FromCard(private_card);
    Require(local && Identity(*local)==Identity(*own),"Private fields changed the player labels");
    for (unsigned field:{1u,21u,22u}) {
        auto missing=card;
        missing.children.at(field)={};
        Require(!ShiritoriPlayer::FromCard(missing),"Missing identity field became a default");
    }

    const ShiritoriPlayer other{2,"AI","\x82\xa0\x82\xa2"};
    const std::vector<Packet> bad_versions{
        {},Play(first_word),{2},{3},Greeting(0),{0x53,0,1},{0x53,1},{0x53,1,1,0},Identity(other)};
    const std::vector<Packet> bad_players{
        {},Greeting(1),{0x54},{0x54,5,1,1,'A','B'},
        Identity({0,"","B"}),Identity({0,"A",""}),Identity({0," ","B"}),Identity({0,"A","\x81\x40"}),
        Identity({0,"\x82","B"}),Identity({0,"A","\x82"}),Identity({0,"\x81\x7f","B"}),
        Identity({0,"A","\x81\xad"}),Identity({0,"\x80\xe0","B"}),Identity({0,"A",std::string("\0B",2)}),
        Identity({0,std::string(16,'A'),"B"}),Identity({0,"A",std::string(16,'B')}),
        {0x54,0,1,1,'A','B','C'},{0x54,0,1,2,'A','B'},{0x54,0,1,1,'A',9},{0x54,0,1,1,0x82,0xa0}};
    Require(bad_versions.size()==9 && bad_players.size()==20,"Incomplete Shiritori input matrix");
    for (bool checking_names:{false,true}) for (const auto& packet:checking_names ? bad_players : bad_versions) {
        Link link;
        Intro intro(std::make_unique<Channel>(link),*local);
        std::vector<Packet> expected{Greeting(0)};
        if (checking_names) {
            link.incoming=Greeting(1);
            Require(intro.Poll()==Status::waiting && !intro.Release(),"Started the game before receiving names");
            expected.push_back(Identity(*own));
        }
        link.incoming=packet;
        Require(intro.Poll()==Status::incompatible && !intro.Release(),"Accepted a bad identity packet");
        const auto polls=link.polls;
        Require(intro.Poll()==Status::incompatible && link.polls==polls &&
                link.sent==expected && link.attempts==expected,"Retried a rejected participant or leaked an identity");
    }
    Link link;
    Intro intro(std::make_unique<Channel>(link),*local);
    link.writable=false;
    link.incoming=Greeting(1);
    Require(intro.Poll()==Status::waiting && link.sent.empty(),"Blocked greeting escaped");
    link.writable=true;
    Require(intro.Poll()==Status::waiting && link.sent==std::vector<Packet>{Greeting(0)},
            "Greeting retry sent anything except the version");
    link.writable=false;
    link.incoming=Identity(other);
    Require(intro.Poll()==Status::waiting && !intro.Release(),"Blocked descriptor advanced the match");
    link.writable=true;
    link.pending=true;
    Require(intro.Poll()==Status::waiting && !intro.Release(),"Undelivered descriptor advanced the match");
    link.pending=false;
    Require(intro.Poll()==Status::ready && Identity(intro.peer())==Identity(other) &&
            link.sent==std::vector<Packet>{Greeting(0),Identity(*own)} &&
            link.attempts==std::vector<Packet>{Greeting(0),Greeting(0),Identity(*own),Identity(*own)},
            "Shiritori retried or forwarded an unexpected field");
    const auto released=intro.Release();
    Require(released && !intro.Release(),"One registered channel was handed to two matches");

    Link changed;
    Intro second(std::make_unique<Channel>(changed),*local);
    changed.incoming=Greeting(1);
    Require(second.Poll()==Status::waiting && !second.Release(),"A new session inherited the previous identity");
    changed.first=false;
    Require(second.Poll()==Status::incompatible && changed.sent==std::vector<Packet>{Greeting(0)},
            "A changed seat acquired the local player descriptor");

    // Delivery of the final identity and receipt of the first word can
    // share a transport poll. Only the match should read the word.
    Link early;
    early.first=false;
    Intro delayed(std::make_unique<Channel>(early),*local);
    early.incoming=Greeting(0);
    Require(delayed.Poll()==Status::waiting,"Missing version stage");
    early.incoming=Identity(other);
    early.pending=true;
    Require(delayed.Poll()==Status::waiting,"Pending descriptor released the word game");
    early.pending=false;
    early.incoming=Play(first_word);
    Require(delayed.Poll()==Status::ready && early.incoming,"Final introduction consumed the first word");
    const RoomVocabulary empty;
    RoomShiritori match(delayed.Release(),empty,local->actor);
    std::vector<RoomSound> effects;
    Require(match.Poll(effects)==State::playing && match.turns()==1 && !match.last_word_local() &&
            match.last_word().text==first_word && !early.incoming && early.sent.size()==2,
            "The waiting player lost or echoed the first word");
    CheckEffects(effects,{1});
}

void CheckPeerSeals(const std::filesystem::path& install,const RetailUtilityContents& saved,int day,
                    const Reference& reference) {
    const auto own=SavedPlayer(saved);
    // The full two-room pair separately checks both packet producers.
    // Isolate each possible received actor and an interrupted introduction.
    for (unsigned actor=0;actor<=5;++actor) {
        const bool cancel=actor==5;
        const unsigned local=actor%2;
        Link link;
        link.first=!local;
        unsigned opens=0;
        ResumeDayRoom run(install,saved,saved.profile.SavedAt());
        Connect(run,link,opens,day,reference);
        link.incoming=Greeting(1-local);
        run.Step();
        Require(!reference.Visible(run) && link.sent==std::vector<Packet>{Greeting(local)},
                "Unconfirmed peer acquired a board or extra data");
        std::vector<Packet> expected{Greeting(local)};
        if (!cancel) {
            const ShiritoriPlayer player{actor,"Guest"+std::to_string(actor),std::string(13,'A')+"\x82\xa2"};
            const auto packet=Identity(player);
            link.incoming=packet;
            run.Step();
            run.Step();
            Require(reference.Visible(run),"Valid peer did not open a board");
            reference.Panel(run,0,90,local ? player : own);
            reference.Panel(run,1,0,local ? own : player);
            expected.push_back(Identity(own));
            link.incoming=actor%2 ? packet : Greeting(1-local);
        }
        run.Step(cancel ? 0x4000 : 0);
        unsigned rejected=0,closed=0;
        for (const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            if (name=="meeting-shiritori-incompatible") ++rejected;
            if (name=="meeting-closed") {
                ++closed;
                Require(event.values.at(0).second==int(cancel),"Mistook rejection for cancellation");
            }
            Require(name!="meeting-shiritori-word" && name!="meeting-shiritori-finished",
                    "Invalid introduction played or scored a move");
        }
        Require(closed==1 && rejected==unsigned(!cancel) && !reference.Visible(run) &&
                link.attempts==expected && link.sent==expected && !run.saves,
                "Incomplete or repeated identity left a board, packet or save behind");
    }
}
