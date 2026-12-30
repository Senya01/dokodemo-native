#include "gameplay/nickname_owner.h"

// The menu uses the absolute row after sorting. A protected contact has
// no Delete command. If the owner protects it while SELECT is closing,
// the later protection check must also prevent the question.
void FriendMenuTests(dokodemo::gameplay::RoomVocabulary words) {
    using namespace dokodemo::gameplay;
    RoomFriendNotebook book;
    const auto rest=[&](unsigned ticks) { while(ticks--) book.Step(0,true,nullptr); };
    const auto press=[&](unsigned key) { book.Step(key,true,nullptr); rest(1); };
    const auto effects=[&](std::initializer_list<unsigned> expected) {
        Require(book.TakeEffects()==std::vector<unsigned>(expected),"Unexpected friend action sounds");
    };
    words.WriteNumber(699,11,4);
    book.Open(0,&words);
    rest(1); effects({12});
    press(0x80);
    Require(book.tab()==3 && book.selected_row()==699 && book.count()==99,"Bad friend order on last tab");
    effects({6});
    press(0x2000); rest(9);
    Require(book.actions_ready() && book.action_count()==2 && !book.action_cursor(),
            "Protected contact offered a removal");
    effects({4,10});
    press(0x10); effects({6});
    Require(book.action_cursor()==1,"Up did not wrap to Cancel");
    press(0x2000); rest(9); effects({4,11});
    Require(book.ready() && !book.detail() && !book.deletion_pending() && book.selected_row()==699,
            "Protected contact opened a deletion question");
    words.WriteNumber(699,11,0);
    press(0x2000); rest(9); effects({4,10});
    Require(book.actions_ready() && book.action_count()==3,"Missing removal after protection ended");
    press(0x40); effects({6});
    press(0x2000); effects({4,11});
    words.WriteNumber(699,11,4);
    rest(9);
    Require(book.ready() && !book.delete_visible() && !book.deletion_pending() && book.count()==99,
            "Protection changed while SELECT was closing");
    words.WriteNumber(699,11,0);
    press(0x2000); rest(9); effects({4,10});
    press(0x40); effects({6});
    // Stay on the same Delete row through each decline. The question must
    // inherit both horizontal ages from the closing action list.
    constexpr unsigned right=0x20, left=0x80, circle=0x2000, cross=0x4000;
    struct Attempt { unsigned arrows; bool late; unsigned extra; };
    constexpr Attempt attempts[]{{right,false,0},{right,true,0},{right|left,false,cross}};
    const auto step=[&](unsigned buttons) { book.Step(buttons,true,nullptr); };
    for(const auto& attempt:attempts) {
        step(circle | (attempt.late ? 0u : attempt.arrows));
        // Ten closing steps, one prepare step, ten opening steps.
        for(unsigned n=0;n<21;++n) step(attempt.arrows);
        effects({4,11,10});
        Require(book.active_delete_choice()==0,"Delete prompt did not open on Yes");
        if(attempt.late) {
            step(right|cross); // Age 21. Cross does not answer a Yes/No question.
            effects({});
            Require(book.active_delete_choice()==0,"Right repeated before its due sample");
        }
        // At age 22 Right takes priority over Left and a fresh Circle.
        step(attempt.arrows|circle|attempt.extra);
        effects({6});
        Require(book.active_delete_choice()==1 && !book.deletion_pending(),
                "Held Right confirmed contact deletion instead of moving to No");
        rest(1);
        press(circle); rest(19); effects({4,11,10});
        Require(book.actions_ready() && book.action_cursor()==1 && book.selected_row()==699 &&
                !book.deletion_pending() && book.count()==99 && words.HasField(699,1),
                "Declining deletion lost the selected friend or its Delete row");
    }
    press(0x2000); rest(20); effects({4,11,10});
    Require(book.active_delete_choice()==0,"No active confirmation for contact 699");
    press(0x2000); effects({4,11});
    Require(!book.deletion_pending() && book.count()==99,"Premature contact removal before TRC closed");
    rest(12);
    Require(book.deletion_pending() && book.selected_row()==699 &&
            words.EraseFriendCard(unsigned(book.selected_row()-600)),"Lost sorted contact on confirmation");
    book.FinishDeletion();
    Require(book.ready() && book.count()==98 && book.selected_row()==698 && book.selection()==0 &&
            words.HasField(698,1) && !words.HasField(699,1),"Wrong row retained after sorted deletion");
}

// Exercise the dictionary side of event 30 independently of the notebook UI.
// 2AD44 and 2AE14 check vertical repeats before 2AECC and 2AF40
// consider changing tabs. A fresh edge wraps, a held repeat stops.
void CheckFriendArrows(const std::filesystem::path& game, const dokodemo::gameplay::RoomVocabulary& words,
                       unsigned actor) {
    using namespace dokodemo::gameplay;
    RoomFriendNotebook book;
    std::string error;
    if(!book.Load(game/"assets/game/notebook",error)) throw std::runtime_error(error);
    const auto font=RoomFont(game);
    std::vector<std::uint8_t> vram(surface);
    auto step=[&](unsigned mask) { book.Step(mask,true,nullptr); };
    auto image=[&] {
        std::fill(vram.begin(),vram.end(),0);
        Require(book.Draw(AcceptedProfile{},"",font,vram,0),"Cannot render the friend list");
        const auto frame=Visible(vram,0);
        Require(frame.visible,"Blank friend list");
        return frame.hash;
    };
    unsigned changes=0;
    for (bool reverse:{false,true}) {
        book.Open(0,&words,reverse?RoomFriendNotebook::Purpose::choose_guest:RoomFriendNotebook::Purpose::browse);
        step(0);
        step(0x80);
        step(0);
        Require(book.tab()==3 && book.count()==99 && book.selected_row()==699,"Wrong initial friend");
        if(reverse) {
            step(0x10);
            step(0);
            Require(book.selected_row()==601,"Fresh Up did not wrap");
        }
        book.TakeEffects();
        const auto first=image();
        const auto first_frame=vram;
        float expected=reverse?float(93*22)*15.f/64.f:0.f;
        Require(book.scroll()==expected,"Incorrect starting paper position");
        unsigned first_visible=reverse?93:0;
        unsigned index=reverse?98:0;
        const unsigned mask=reverse?0x10:0x40;
        for(unsigned n=0;n<222;++n) {
            step(mask);
            const bool pulse=!n || (n>=10 && n%2==0);
            const bool moved=pulse && (reverse ? index>0:index<98);
            if(moved) {
                index=reverse?index-1:index+1;
                ++changes;
            }
            if(index<first_visible) first_visible=index;
            if(index>first_visible+5) first_visible=index-5;
            expected+=(float(first_visible*22)-expected)/8.f;
            Require(book.scroll()==expected,"Incorrect friend paper movement");
            if(!reverse && (n==0 || n==10 || n==22 || n==221)) {
                const auto drawn=image();
                Require(std::equal(first_frame.begin(),first_frame.begin()+89*2048,vram.begin()) &&
                        std::equal(first_frame.begin()+249*2048,first_frame.end(),vram.begin()+249*2048),
                        "Moving rows escaped the notebook");
                if(n==0 || n==10) Require(drawn!=first,"First two moves did not change the list");
            }
            if(book.selection()!=index) std::cout<<"Wrong friend at "<<n<<" got "<<book.selection()
                                                 <<" expected "<<index<<'\n';
            Require(book.selected_row()==int(699-index) && book.selection()==index,
                    "Friend list did not follow vertical repeats");
            const auto cues=book.TakeEffects();
            Require(moved ? cues==std::vector<unsigned>{6}:cues.empty(),"Wrong friend selection cue");
        }
        for(unsigned n=0;n<128;++n) step(0);
        const float delta=book.scroll()-float(first_visible*22);
        Require(delta<.001f && delta>-.001f,"Paper stopped moving before the last friend was visible");
        step(mask);
        Require(book.selected_row()==(reverse?601:699),"Release did not permit wrap");
        step(0);
        step(mask|0x20);
        Require(book.tab()==3 && book.selected_row()==(reverse?602:698),"Horizontal input stole vertical movement");
        if(reverse) {
            step(0);
            step(0x2000);
            Require(book.closing() && book.ChosenGuest()==602,"Wrong guest after a long hold");
        }
    }
    for(unsigned duration=1;duration<=37;++duration) {
        DirectionRepeats room;
        for(unsigned n=0;n<duration;++n) room.Tick(0x20);
        book.Open(0x20,&words,RoomFriendNotebook::Purpose::browse,room.samples());
        for(unsigned n=0;n<10;++n) book.Step(0x20,n==9,nullptr);
        Require(book.ready() && book.tab()==0,"Friend tab changed during entry");
        step(0x20);
        Require(book.tab()==unsigned(duration%2==0),"First tab repeat lost during entry");
        step(0x20);
        Require(book.tab()==1,"Missing tab repeat after entry");
        for(unsigned n=0;n<24;++n) step(0x20);
        Require(book.tab()==3,"Horizontal repeat wrapped");
        step(0);
        step(0x20);
        Require(book.tab()==0,"Fresh Right did not wrap");
    }
    // Keep distinct meeting times, with two kana visitors after the Latin
    // names in player order. The last name is neither the last slot nor newest.
    auto mixed=words;
    NicknameEditor keys;
    for(unsigned slot:{50u,57u}) {
        keys.Open(slot==50?4u:3u,0);
        const int time=mixed.FieldInt(600+slot,5);
        Require(mixed.EraseFriendCard(slot) && mixed.IntroduceVisitor(keys.text(),time)==600+slot,
                "Could not register the sorted visitors");
    }
    const auto visible=[&](unsigned row) {
        Require(book.ready() && !book.detail() && book.selected_row()==int(row),"Wrong selected visitor");
        image();
        // NOTE node 92 starts at (69,95). Look for the selected name's
        // opaque strokes anywhere inside the six unobstructed rows.
        std::vector<std::uint8_t> mask(surface);
        DrawUiText(mixed.FieldText(row,1),0,0,font,mask,0,{255,255,255},1.f,{0,0,480,272},0.f);
        std::vector<unsigned> ink;
        for(unsigned y=0;y<16;++y) for(unsigned x=0;x<80;++x)
            if(mask[4*(y*512+x)]==255) ink.push_back(4*(y*512+x));
        Require(!ink.empty(),"Visitor name has no opaque strokes");
        for(unsigned y=95;y<=205;++y) {
            const auto* at=vram.data()+4*(y*512+69);
            if(std::all_of(ink.begin(),ink.end(),[&](unsigned p) {
                return at[p]==253 && at[p+1]==253 && at[p+2]==253;
            })) return;
        }
        throw std::runtime_error("Selected visitor is off the paper or behind the footer");
    };
    // Put the two surviving local visitors last in date order, in distinct slots.
    mixed.WriteNumber(657,5,int(calendar_diary_checks::Minute(4,8)));
    mixed.WriteNumber(602,5,int(calendar_diary_checks::Minute(4,7)));
    mixed.SetVisitorPhone(657,"657");
    mixed.SetVisitorPhone(602,"602");
    book.Open(0,&mixed);
    step(0);
    visible(602);
    step(0x10);
    Require(book.selection()==98 && book.count()==99,"Up did not reach the last name");
    visible(650);
    const auto actions=[&] {
        step(0x2000);
        for(unsigned n=0;n<10;++n) step(0);
        Require(book.actions_ready() && book.action_count()==3 && !book.action_cursor(),
                "Missing visitor actions or wrong initial command");
    };
    const auto erase=[&](int row) {
        actions();
        step(0x40);
        step(0x2000);
        for(unsigned n=0;n<30 && book.active_delete_choice()<0;++n) step(0);
        Require(book.active_delete_choice()==0,"No active visitor deletion prompt");
        step(0x2000);
        for(unsigned n=0;n<15 && !book.deletion_pending();++n) step(0);
        Require(book.deletion_pending() && book.selected_row()==row &&
                mixed.EraseFriendCard(unsigned(book.selected_row()-600)),"Delete lost the sorted visitor");
        book.FinishDeletion();
    };
    erase(650);
    Require(book.count()==98 && book.selection()==97 && !mixed.HasField(650,0),"Wrong cursor after deletion");
    visible(657);
    step(0x40);
    visible(602);
    step(0x80);
    Require(book.tab()==3 && book.selected_row()==699,"Date sort lost the newest contact");
    step(0x20);
    step(0x10);
    Require(!book.tab() && book.selection()==97,"Re-sorting restored a deleted name");
    visible(657);

    ProfileText player,nickname,phone;
    Require(player.Assign(words.FieldText(600,1)) && nickname.Assign(words.FieldText(600,21)) &&
            phone.Assign(words.FieldText(600,25)),"Cannot prepare own card");
    const auto profile=AdoptProfile(actor,nickname,player,2,1980,1,1,1,phone,{0,0,30,14,1,1,2026});
    dokodemo::recovered::RngNativeOwner rng;
    rng.ImportCurrentState64(1,actor+1,"own card seal");
    const auto inspect=[&](unsigned row,bool own) {
        const auto cursor=book.selection(),tab=book.tab(),count=book.count();
        Require(book.selected_row()==int(row) && book.scroll()>0,"Lost scrolled contact");
        if(own) book.Step(0x1000,true,&rng);
        else {
            actions();
            step(0x2000);
            for(unsigned n=0;n<10;++n) step(0);
        }
        std::fill(vram.begin(),vram.end(),0);
        Require(book.detail() && book.Draw(profile,mixed.player_saying(),font,vram,0),
                "Missing scrolled contact or player card");
        const auto field=[&](std::string_view text,int x,int y) {
            std::vector<std::uint8_t> mask(surface);
            DrawUiText(text,x,y,font,mask,0,{255,255,255});
            unsigned strokes=0;
            for(int j=y;j<y+16;++j) for(int i=0;i<480;++i) {
                const auto p=4*(512*j+i);
                if(mask[p]!=255) continue;
                Require(vram[p]==85 && vram[p+1]==47 && vram[p+2]==13,
                        "Wrong name or phone on scrolled card");
                ++strokes;
            }
            Require(strokes>0,"Expected visible card text");
        };
        // NOTE 211 centers the player name. NOTE 217 starts the phone field.
        const auto name=own ? player.text() : mixed.FieldText(row,1);
        field(name,int(186-MeasureUiText(name,font)*.5f),99);
        field(own ? "123" : std::to_string(row),124,224);
        step(0x4000);
        Require(book.tab()==tab && book.selection()==cursor && book.count()==count && book.scroll()>0,
                "Leaving card detail changed the sorted list");
        visible(row);
    };
    inspect(657,false);
    inspect(657,true);
    step(0x80);
    Require(book.tab()==3 && book.selected_row()==699,"Wrong newest contact after card return");
    step(0x10);
    visible(602);
    step(0);
    step(0x10);
    visible(657);
    Require(book.selection()==96,"Did not reach the penultimate date");
    inspect(657,false);
    inspect(657,true);
    erase(657);
    Require(book.tab()==3 && book.count()==97 && book.selection()==96 &&
            !mixed.HasField(657,0) && mixed.HasField(602,0),"Wrong survivor after scrolled deletion");
    visible(602);
    inspect(602,false);
    inspect(602,true);
    inspect(602,false);

    book.Open(0);
    step(0);
    step(0x60);
    Require(book.ready() && !book.tab() && !book.count(),"Empty list passed Down through to its tab");
    step(0);
    step(0x20);
    Require(book.tab()==1,"Cannot leave an empty friend tab");
    Require(changes==196,"Missing a friend list position");
    std::cout<<"Input friends "<<actor<<" rows 99 moves "<<changes<<" modes 2\n";
}

// Use a single live card and vary one input at a time. The header, other
// columns and bottom controls must survive each replacement unchanged.
void CheckFriendColumns(const std::filesystem::path& game,
                        const dokodemo::gameplay::RoomVocabulary& empty,
                        const dokodemo::gameplay::RoomVocabulary& peer,
                        unsigned actor) {
    using namespace dokodemo::gameplay;
    RoomFriendNotebook book;
    std::string error;
    if(!book.Load(game/"assets/game/notebook",error)) throw std::runtime_error(error);
    const auto font=RoomFont(game);
    const auto card=peer.OfferFriendCard(true,42);
    const auto render=[&](auto offer,unsigned minute,bool guest=false) {
        auto words=empty;
        words.SetCalendarMinute(minute);
        Require(words.ReceiveFriendCard(offer)==601,"Bad column fixture");
        book.Open(0,&words,guest?RoomFriendNotebook::Purpose::choose_guest:RoomFriendNotebook::Purpose::browse);
        book.Step(0,true,nullptr);
        std::vector<std::uint8_t> image(surface+32,71);
        Require(book.Draw(AcceptedProfile{},"",font,image,16),"Cannot draw friend fields");
        Require(std::all_of(image.begin(),image.begin()+16,[](auto x){ return x==71; }) &&
                std::all_of(image.end()-16,image.end(),[](auto x){ return x==71; }),"Friend surface overrun");
        return image;
    };
    const auto base=render(card,0);
    const auto changed=[&](const auto& frame,int left,int top,int right,int bottom) {
        unsigned pixels=0;
        for(int y=0;y<272;++y) for(int x=0;x<480;++x) {
            const unsigned pos=16+4*(512*y+x);
            if(std::equal(base.begin()+pos,base.begin()+pos+3,frame.begin()+pos)) continue;
            Require(left<=x && x<right && top<=y && y<bottom,"Friend field overprinted another region");
            ++pixels;
        }
        Require(pixels>5,"Missing friend card field");
    };
    auto variant=card;
    variant.children.at(1).text="AYA";
    changed(render(variant,0),47,89,151,115);
    variant=card;
    variant.children.at(22).word=0x20000000u|actor;
    changed(render(variant,0),152,89,212,115);
    variant=card;
    variant.children.at(21).text="TAMA";
    changed(render(variant,0),213,89,328,115);
    changed(render(card,31*1440),329,89,388,115); // Feb 1
    changed(render(card, 9*1440),388,89,434,115); // Jan 10
    changed(render(card,0,true),175,230,480,272);
}

// BOOT 2CDF8..2CF10 re-reads GAME11 before sorting. Fields 1 and 2
// deliberately have different orders. Two cards also share a date or kind.
void CheckFriendOrder(dokodemo::gameplay::RoomVocabulary words,
                      const dokodemo::gameplay::RoomVocabulary& peer) {
    using namespace dokodemo::gameplay;
    RoomFriendNotebook book;
    const auto key=[&](unsigned button) { book.Step(button,true,nullptr); book.Step(0,true,nullptr); };
    const auto add=[&](unsigned slot,const char* player,const char* phonetic,int kind,const char* nick,int minute) {
        auto card=peer.OfferFriendCard(true,42+slot);
        card.children.at(1).text=player;
        card.children.at(2).text=phonetic;
        card.children.at(21).text=nick;
        card.children.at(22).word=0x20000000u|unsigned(kind);
        words.SetCalendarMinute(minute);
        Require(words.ReceiveFriendCard(card)==600+slot,"Wrong friend slot in order test");
    };
    add(1,"TOMO","A",2,"HINA",65);
    add(2,"ERIKA","B",1,"ZOO",90);
    add(3,"NANA","C",0,"KOTO",22);
    add(4,"AKI","D",2,"AYU",90);
    Require(words.IntroduceVisitor("KEI",77)==605,"Wrong local visitor slot");
    add(6,"SEN","F",1,"NICO",3);
    const auto check=[&](unsigned tab,std::array<int,6> order) {
        Require(book.count()==order.size() && book.tab()==tab && !book.selection() && !book.scroll(),
                "Wrong friend page");
        for(unsigned i=0;i<order.size();++i) {
            if(i) key(0x40);
            if(book.selected_row()!=order[i])
                std::cout<<"Wrong friend tab "<<tab<<" position "<<i<<" actual "<<book.selected_row()
                         <<" expected "<<order[i]<<'\n';
            Require(book.selected_row()==order[i],"Wrong sorted friend");
        }
    };
    book.Open(0,&words);
    key(0);
    key(0x80);
    check(3,{604,602,605,601,603,606});
    key(0x20);
    check(0,{604,602,605,603,606,601});
    key(0x20);
    check(1,{605,603,606,602,601,604});
    key(0x20);
    check(2,{604,601,603,606,602,605});
    key(0x20);
    check(3,{604,602,605,601,603,606});
    add(1,"TOMO","A",2,"HINA",135);
    book.Open(0,&words,RoomFriendNotebook::Purpose::choose_guest);
    key(0);
    key(0x80);
    check(3,{601,604,602,605,603,606});
    key(0x40);
    key(0x2000);
    Require(book.ChosenGuest()==601,"Invited the wrong friend after receiving the card again");
}

void FriendEraseTests(const std::filesystem::path& game) {
    using namespace dokodemo::gameplay;
    using calendar_diary_checks::Same;
    const auto minute=calendar_diary_checks::Minute(4,9);
    const auto load=[&](unsigned actor,bool peer) {
        ProfileText nickname,player,phone;
        Require(nickname.Assign(peer?"KUMA":"POKO") && player.Assign(peer?"MINA":"AKI") &&
                phone.Assign(peer?"789":"123"),"Cannot initialize friend deletion profile");
        const RetailSaveProfile::Calendar calendar{0,0,30,14,1,1,2026};
        const auto profile=AdoptProfile(actor,nickname,player,2,1980,1,1,1,phone,calendar);
        RoomVocabulary words;
        std::string error;
        Require(words.Load(game/"assets/game/post-profile",profile,error),"Cannot load friend deletion vocabulary");
        dokodemo::recovered::RngNativeOwner init;
        init.ImportCurrentState64(1,actor+1,"friend deletion setup");
        words.SetCalendarMinute(minute);
        words.StartActorScript(0,&init);
        return words;
    };
    const auto identity=[](unsigned slot) { return slot==1 ? 0u : slot==99 ? 0x0fffffffu : slot; };
    unsigned erased=0,reloaded=0,repeated=0,visitors=0,unlinked=0,cleared=0;
    for (unsigned actor=0;actor<5;++actor) {
        auto full=load(actor,false);
        const auto peer=load((actor+1)%5,true);
        CheckFriendColumns(game,full,peer,actor);
        CheckFriendOrder(full,peer);
        // Fill both ends of GAME11. Keep one local visitor among same-name peers.
        for (unsigned slot=1;slot<=99;++slot) {
            const auto row=slot==2 ? full.IntroduceVisitor("GUEST",int(minute)) :
                full.ReceiveFriendCard(peer.OfferFriendCard(true,identity(slot)));
            Require(row==600+slot,"Unexpected slot while filling the friend notebook");
        }
        // Keep the 99 equal timestamps for the byte comparison after reconnect.
        // Set distinct dates on a separate copy for the long navigation test.
        auto dated=full;
        for(unsigned slot=1;slot<=99;++slot) dated.WriteNumber(600+slot,5,int(minute+slot));
        CheckFriendArrows(game,dated,actor);
        FriendMenuTests(dated);
        const unsigned word=unsigned(full.ReserveWord());
        full.InitializeReserved(word,"WORD","WORD");
        Require(full.AcceptReserved(word) && word<599,"Cannot prepare a learned word for event 30");
        for (unsigned slot:{1u,2u,99u}) {
            auto words=full;
            const unsigned id=600+slot;
            auto fresh=words.FriendCard(id);
            if (slot==2) words.SetVisitorPhone(id,"456");
            else {
                Require(words.ReceiveFriendCard(peer.OfferFriendCard(true,identity(slot)))==id &&
                        words.FriendCard(id).children.at(20).word==0x20000002u,
                        "A repeat meeting did not increment the contact's visit count");
            }
            // These annotations and links are component fixtures. The menu and
            // conversation tests own the inputs that normally create them.
            words.WriteNumber(id,0,words.FieldInt(id,0)|0x100);
            words.WriteNumber(id,11,5);
            words.SetRelationship(id,6);
            words.WriteText(id,13,"ALIAS");
            words.RecordTrait(id,3,true);
            words.WriteNumber(id,16,650);
            words.WriteNumber(id,17,3);
            words.WriteNumber(id,27,2);
            words.WriteNumber(id,29,1);
            words.LinkWordGroup(word,id);
            words.LinkWordGroup(word,650);
            const std::array<unsigned,5> links{0,word,599,600,650};
            for (auto row:links) words.WriteNumber(row,16,int(id));
            words.WriteNumber(651,16,int(slot));
            words.WriteNumber(652,16,650);
            const std::array<unsigned,3> owned{0,9,19};
            for (unsigned q=0;q<RoomVocabulary::question_slots;++q) {
                const bool match=std::find(owned.begin(),owned.end(),q)!=owned.end();
                words.WriteQuestionField(q,0,q==9 ? 0x20000001u : 0x20200212u);
                words.WriteQuestionField(q,1,0x20000000u|(match?id:650u));
                words.WriteQuestionField(q,2,0x30000000u|minute);
                words.WriteQuestionText(q,3,"A");
                words.WriteQuestionText(q,4,"B");
                words.WriteQuestionText(q,5,"PICK");
                words.WriteQuestionText(q,6,q%2?"A":"B");
            }
            const auto group=words.RelationGroupCounter();
            auto dictionary=words.DictionarySaveTable();
            auto questions=words.QuestionSaveTable();
            const auto unchanged=[&] {
                return Same(dictionary,words.DictionarySaveTable()) && Same(questions,words.QuestionSaveTable()) &&
                       Same(group,words.RelationGroupCounter());
            };
            const auto invalid=[&](unsigned index) {
                try { (void)words.EraseFriendCard(index); }
                catch (const std::runtime_error&) { return true; }
                return false;
            };
            Require(invalid(0) && invalid(100) && invalid(id) && !words.EraseFriendCard(slot) && unchanged(),
                    "An invalid or protected deletion changed the notebook");
            words.WriteNumber(id,11,1);
            auto& rows=dictionary.children.at(0).children;
            auto& card=rows.at(id).children.at(0);
            card.children.at(11).word=0x20000001u;
            Require(words.Candidates(0,0,false)==0 && invalid(slot) && words.FinishLookup(0)==-1 && unchanged(),
                    "Deletion interrupted a pending dictionary lookup");

            // Independent expected edits in the two saved tables. This also
            // checks all unrelated rows, surviving word groups and annotations.
            for (auto& field:card.children) field={};
            for (auto row:links) rows.at(row).children.at(0).children.at(16)={};
            for (auto q:owned)
                for (auto& field:questions.children.at(0).children.at(q).children.at(0).children) field={};
            Require(words.EraseFriendCard(slot) && unchanged() && !words.HasField(id,1) &&
                    words.FieldText(id,2).empty() && words.FieldText(id,13).empty(),
                    "Event 30 cleared the wrong fields or retained a live name");
            for (auto q:owned)
                for (unsigned field=0;field<7;++field)
                    Require(words.QuestionText(q,field).empty(),"Cleared question retained live text");
            Require(!words.EraseFriendCard(slot) && unchanged(),"An empty slot accepted another deletion");
            ++erased;
            unlinked+=unsigned(links.size());
            cleared+=unsigned(owned.size());

            const auto bytes=EncodeKscSaveGraph({0x90000003u,{},{dictionary,questions,group}});
            std::size_t used=0;
            const auto graph=DecodeKscSaveGraph(bytes.data(),bytes.size(),used);
            auto cold=full.WithSaveTables(graph.children.at(0),graph.children.at(1));
            cold.RestoreRelationGroupCounter(graph.children.at(2));
            const auto encode=[&] {
                return EncodeKscSaveGraph({0x90000003u,{},{cold.DictionarySaveTable(),cold.QuestionSaveTable(),
                                                           cold.RelationGroupCounter()}});
            };
            Require(used==bytes.size() && encode()==bytes,"Deleted contact or question returned on reload");
            ++reloaded;
            // A fresh registration has no previous alias, visit count, scratch
            // marks or phone disclosure. All other rows must still match.
            fresh.children.at(17)={};
            fresh.children.at(25)={};
            if (slot==2) {
                Require(cold.IntroduceVisitor("GUEST",int(minute))==id,"Visitor slot was not released");
                ++visitors;
            } else {
                const auto offer=peer.OfferFriendCard(false,identity(slot));
                Require(cold.FriendCardSlot(offer)==id && cold.ReceiveFriendCard(offer)==id,
                        "The deleted peer did not receive the vacant slot");
                ++repeated;
            }
            card=std::move(fresh);
            Require(encode()==EncodeKscSaveGraph({0x90000003u,{},{dictionary,questions,group}}),
                    "Registering again inherited deleted data or changed another record");
        }
    }
    std::cout<<"Protected card menus 5 sorted removals 5 deferred checks 5"<<std::endl;
    std::cout<<"Friend deletion actors 5 erased "<<erased<<" links "<<unlinked<<" questions "<<cleared
             <<" reloaded "<<reloaded<<" peer returns "<<repeated<<" visitor returns "<<visitors<<'\n';
}
