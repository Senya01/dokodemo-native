// A fresh local guest has no birthday, telephone or blood type on file.
// The script builds a five-entry list from that card. Only the public
// draw interface, editor and buttons supply inputs to the running script.
struct GuestTrial {
    unsigned gender, greeting, topic, answer, trait, ask_again;
};

struct GuestTotals {
    unsigned visits=0, answers=0, messages=0, retries=0, trait_draws=0, contacts=0;
};

void CheckGuestPlay(const gameplay::RoomTalkState& original,const recovered::PackageView& font,
                    const GuestTrial& test,GuestTotals& totals) {
    auto talk=original;
    talk.SetOutingEnvironment(false,false,2,0);
    Check(talk.BeginFriendsIntroduction(),"Missing guest invitation");
    unsigned questions=0,editors=0,updates=0,last=0,lines=0,resumed=0;
    bool called=false,selected=false,picked_trait=false;
    const auto topic=test.topic;
    constexpr unsigned counts[]{6,8,4,4,3};
    std::vector<std::pair<unsigned,unsigned>> menus{
        {3,0},{2,0},{2,test.gender},{2,test.greeting},{counts[topic],test.ask_again?2:test.answer}
    };
    if(test.ask_again) menus.emplace_back(2,test.answer);
    menus.emplace_back(2,1); // Decline the lesson.
    menus.emplace_back(2,1); // Say goodbye.
    for(unsigned tick=0;tick<15000 && !talk.finished();++tick) {
        if(auto bound=talk.random_requested()) {
            unsigned draw=0;
            Check(*bound>0,"Empty guest draw");
            if(called && questions==3 && !selected) {
                Check(*bound==5,"Wrong eligible topic count");
                draw=topic;
                selected=true;
            } else if(called && questions==3 && topic==4 && !picked_trait) {
                Check(*bound==19,"Wrong unanswered player trait count");
                draw=test.trait;
                picked_trait=true;
            }
            talk.SupplyRandom(draw);
        }
        if(talk.TakeVisitorContact()) {
            Check(questions==menus.size(),"Visitor counted before farewell");
            ++updates;
        }
        if(updates && talk.waiting_for_introduction()) ++resumed;
        if(talk.visible() && talk.message_revealed() && last!=talk.message_pc()) {
            last=talk.message_pc();
            ++lines;
        }
        unsigned button=0;
        if(talk.word_entry_requested()) {
            Check(questions==2 && !editors,"Unexpected editor in new guest topic");
            ++editors;
            talk.FinishWordEntry("A","A");
            continue;
        }
        if(talk.answer_interactive()) {
            Check(questions<menus.size(),"Unexpected extra guest choice");
            const auto [count,index]=menus[questions];
            Check(talk.answer_options().size()==count && !talk.answer_options().at(index).empty(),
                  "Wrong automatic question menu");
            button=talk.answer_cursor()==index?0x2000:0x40;
        }
        const auto open=talk.TakeScheduledNavigation();
        const bool request=!called && open && *open;
        talk.TakeFriendsBanner();
        talk.Step(button,true,true,&font,false,request);
        if(button==0x2000) {
            Check(talk.answer_closing() && talk.last_answer()==int(menus[questions].second+1),
                  "Guest answer not accepted");
            ++questions;
        }
        if(button) talk.Step(0,true,true,&font);
        if(request) {
            Check(talk.TakeIntroductionReturn() && talk.BeginFriendsIntroduction(),"Missing guest return");
            called=true;
        }
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Missing operation "+std::to_string(*pc));
    }
    Check(talk.finished() && talk.ordinary_source_return() && called && selected && picked_trait==(topic==4) &&
          updates==1 && resumed>=3600 && questions==menus.size() && editors==1 && lines>0,
          "Incomplete first visit");
    const auto& vocab=talk.vocabulary();
    const auto saved=vocab.FriendCard(601);
    const auto& guest=saved.children;
    constexpr unsigned relation[]{4,12,16,32,1,1},status[]{256,32,64,128};
    constexpr unsigned flags[]{8,16,32,64,0},categories[]{0x4000,0x2000,0x8000,0x20000,0x10000};
    const auto link=topic==0?relation[test.answer]:topic==3 && test.answer==3?32u:0u;
    const auto rank=topic==2?status[test.answer]:0u;
    const unsigned opinion=topic==1?(test.answer+1)%8:0;
    const auto player=vocab.OwnFriendCard();
    const bool male=(player.children.at(9).word&1)!=0;
    const unsigned gender=(test.gender?1u:2u)|(male==bool(test.gender)?4u:8u);
    Check(guest.size()==30 && guest[1].text=="A" && guest[2].text=="A" &&
          guest[8].word==(0x20000002|link) && guest[9].word==(0x20000000|rank|gender) &&
          guest[20].word==0x20000001 && guest[27].word==(topic==1?0x20000000|opinion:0u) &&
          guest[29].word==(flags[topic]?0x20000000|flags[topic]:0u),"Wrong guest card");
    Check(vocab.QuestionField(0,0)==(0x20000014|categories[topic]) &&
          vocab.QuestionField(0,1)==0x20000259 && !vocab.QuestionText(0,3).empty() &&
          !vocab.QuestionText(0,4).empty() && !vocab.QuestionField(1,0),"Wrong guest answer");
    const auto bit=topic==4?1u<<(test.trait<3?test.trait:test.trait+3):0u;
    Check(unsigned(vocab.FieldInt(600,15))==bit && unsigned(vocab.FieldInt(600,14))==(test.answer?0u:bit),
          "Wrong player trait after guest answer");
    ++totals.visits;
    totals.answers+=questions;
    totals.messages+=lines;
    totals.contacts+=updates;
    totals.retries+=test.ask_again;
    totals.trait_draws+=picked_trait;
}

void CheckGuestTopics(const gameplay::RoomTalkState& original,const recovered::PackageView& font,unsigned actor) {
    constexpr unsigned answers[]{6,8,4,4,2};
    for(unsigned topic=0;topic<5;++topic) {
        GuestTotals totals;
        for(unsigned gender=0;gender<2;++gender) for(unsigned greeting=0;greeting<2;++greeting)
        for(unsigned answer=0;answer<answers[topic];++answer) for(unsigned trait=0;trait<(topic==4?19u:1u);++trait)
        for(unsigned retry=0;retry<=(topic==4?1u:0u);++retry) {
            try {
                CheckGuestPlay(original,font,{gender,greeting,topic,answer,trait,retry},totals);
            } catch(const std::exception& e) {
                std::cout<<"Guest case actor "<<actor<<" topic "<<topic<<" gender "<<gender<<" prompt "<<greeting
                         <<" answer "<<answer<<" trait "<<trait<<" retry "<<retry<<std::endl;
                throw;
            }
        }
        std::cout<<"Guest topic actor "<<actor<<" topic "<<topic<<" visits "<<totals.visits<<" answers "<<totals.answers
                 <<" messages "<<totals.messages<<" trait draws "<<totals.trait_draws<<" retries "<<totals.retries
                 <<" contacts "<<totals.contacts<<std::endl;
    }
}
