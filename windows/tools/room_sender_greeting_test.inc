// Cold action 6 and the direct lesson in each actor's own KSC. The sites
// below are MSG offsets, including the MSG immediately preceding each ASK.
namespace sender_greeting {
struct Sites {
    unsigned nickname, introduction_question, lesson;
    unsigned plain_begin, letter_begin, end;
    std::array<unsigned,2> plain_questions, letter_questions;
    std::array<unsigned,3> mentions;
    unsigned letter_messages;
};
constexpr Sites scripts[]{
    {0x7bcb0,0x7be42,0x8dba,0x454f,0x468c,0x47be,
     {0x457f,0x45e4},{0x46d3,0x4732},{0x46b3,0x4704,0x476a},8},
    {0x5ac96,0x5adf5,0x8e05,0x4585,0x46b3,0x47c9,
     {0x45aa,0x460d},{0x46ea,0x4747},{0x46ca,0x4719,0x4775},7},
    {0x5f96b,0x5faea,0x8e05,0x4557,0x46c2,0x4819,
     {0x459e,0x4603},{0x4716,0x4784},{0x46f6,0x4747,0x47c2},8},
    {0x63773,0x639a3,0x8da4,0x4466,0x45be,0x471b,
     {0x449c,0x44ff},{0x460f,0x4679},{0x45f2,0x4642,0x46b9},9},
    {0x627b8,0x628cf,0x8d2d,0x4427,0x4591,0x46e0,
     {0x4468,0x44cf},{0x45e5,0x4652},{0x45c5,0x4616,0x4690},8},
};

gameplay::AcceptedProfile Profile(unsigned actor,std::string_view name,std::string_view player,unsigned day) {
    gameplay::ProfileText nick,user,phone;
    Check(nick.Assign(name) && user.Assign(player),"Sender test profile name did not fit");
    return gameplay::AdoptProfile(actor,nick,user,1,1990,1,1,1,phone,{0,0,0,12,day,11,2026});
}

// The first gift belongs to the new resident, including when a previous
// resident left a letter. Inspect both branches at the actual modal.
struct OpeningGift {
    unsigned draw;
    bool discard;
    int item=-1;
    std::vector<unsigned> reaction;
    std::shared_ptr<const gameplay::RoomScriptVisits> visits;

    void Open(gameplay::RoomInventory& bag,unsigned actor,int slot) {
        const auto* gift=bag.slot_item(slot);
        Check(item<0 && slot==0 && bag.count()==1 && gift && unsigned(gift->id)<208 &&
              !gift->name.empty() && !gift->description.empty(),"Wrong first gift");
        item=gift->id;
        if(discard) {
            DiscardNewSouvenir(bag,slot,1);
        } else {
            const auto before=*gift;
            bag.Open(slot,0);
            bag.Step(0);
            Check(bag.list_ready() && bag.selected_item() && bag.selected_item()->slot==slot,
                  "Missing first gift in inventory");
            bag.Step(0x4000);
            bag.Step(0);
            gift=bag.slot_item(slot);
            Check(gift && gift->id==item && gift->fields==before.fields &&
                  gift->name==before.name && gift->description==before.description,
                  "Keeping the opening gift changed its record");
        }
        Check(bag.closed() && bag.count()==unsigned(!discard) && (bag.slot_item(slot)==nullptr)==discard,
              "Opening inventory did not close on the chosen outcome");
    }
    void Observe(unsigned actor,unsigned pc) {
        constexpr unsigned at[][3]={
            {0x89304,0x8930d},{0x6721e,0x67227},{0x6313b,0x6314a},
            {0x6734f,0x6735a,0x67363},{0x67156,0x6715f}};
        if(!pc) return;
        for(auto site:at[actor]) if(site==pc) {
            Check(item>=0 && discard && reaction.size()<3 && site==at[actor][reaction.size()],
                  "Unexpected opening gift reaction");
            reaction.push_back(pc);
        }
    }
    void Finish(unsigned actor,bool letter,const gameplay::RoomTalkState& talk) const {
        Check(item>=0 && reaction.size()==(discard?(actor==3?3u:2u):0u) &&
              (!discard || talk.mood()==1),"Missing first gift reaction or mood");
        std::cout<<"Opening gift actor "<<actor<<" letter "<<letter<<" draw "<<draw
                 <<" item "<<item<<" discard "<<discard<<" lines "<<reaction.size()
                 <<" kept "<<!discard<<" diary 1"<<std::endl;
    }
};

void Run(const std::filesystem::path& dir,const recovered::PackageView& font,unsigned actor,bool letter,
         unsigned previous_actor,std::shared_ptr<const gameplay::RoomScriptVisits>* trace=nullptr,
         OpeningGift* trial=nullptr) {
    OpeningGift normal{0,false};
    auto& gift=trial?*trial:normal;
    const auto& sites=scripts[actor];
    // The old Toro is actor 0 for the ROBO run. With no GAME75, the
    // zero-initialized actor cell and the absent nickname must still mean NIL.
    const auto old=Profile(previous_actor,"Sora","Aki",5);
    const auto current=Profile(actor,"Moko","Nana",19);
    gameplay::RetailSaveProfile save;
    {
        gameplay::RetailSaveProfile previous;
        previous.Adopt(old);
        Check(!previous.ReadLetterSender(),"Adoption created a letter sender");
        if(letter) previous.RememberLetterSender();
        previous.StampForSave({0,0,0,12,18,11,2026});
        Check(save.RestoreFromUtility(previous.bytes().data(),previous.bytes().size()),
              "Failed to restore the previous profile");
    }
    Check(save.FarewellFlag()==unsigned(letter),"Wrong profile flag before re-adoption");
    save.AdoptReplacing(current);
    Check(save.FarewellFlag()==0,"Re-adoption kept the farewell flag");
    const auto prior=save.ReadLetterSender();
    const auto active=save.ReadProfile();
    Check(prior.has_value()==letter && (!prior || (prior->actor==old.actor && prior->nickname==old.nickname.text() &&
          prior->player==old.player.text())),"Replacement lost or invented a letter sender");
    Check(active.actor==actor && active.nickname.text()==current.nickname.text() &&
          active.player.text()==current.player.text(),"Replacement retained the wrong active profile");

    gameplay::RoomTalkState talk;
    gameplay::ColdRoomActor body;
    gameplay::RoomInventory bag;
    std::string error;
    if(!talk.Load(dir,active,error) || !body.Load(dir.parent_path().parent_path().parent_path(),actor,2,error) ||
       !bag.Load(dir.parent_path(),error)) throw std::runtime_error(error);
    talk.SetLetterSender(save);
    Check(talk.has_letter_sender()==letter && !talk.progress_flags() && talk.lesson_entry()==sites.lesson,
          "Wrong initial sender, progress or lesson");
    const auto minute=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,12,0}));
    talk.SetCalendarMinute(minute);
    talk.SetRoomDay(1);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"Sender greeting fixture");
    talk.vocabulary().StartActorScript(rng.NextC3234(),&rng);
    if(trial) trial->visits=talk_sweep::Track(talk,true);
    const auto step=[&](unsigned buttons) {
        if(!body.Advance(minute)) throw std::runtime_error(body.error());
        talk.SetActorField50(int(body.source_field50()));
        talk.Step(buttons,body.talk_ready(),body.command_ready(),&font,body.invitation_expired(),{},&rng);
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Unhandled sender PC "+std::to_string(*pc));
        body.SetMood(talk.mood());
        if(auto command=talk.actor_command(); command && !body.Request(*command))
            throw std::runtime_error("Unhandled sender ASC "+std::to_string(*command));
    };
    for(unsigned tick=0;tick<1024 && !talk.prompt_visible();++tick) step(0);
    Check(talk.prompt_visible() && body.talk_ready(),"Missing initial invitation");
    step(0x2000);
    Check(talk.consumed(),"Sender introduction did not consume Circle");

    std::vector<unsigned> introduction;
    if(letter) {
        introduction.push_back(sites.introduction_question);
        if(actor==0) introduction.push_back(0x7bf7a);
    }
    // A zero draw at ROBO 5AEA4 takes a separate question with either profile.
    if(actor==1) introduction.push_back(0x5aec2);
    // The first spelling normalizes to its reading. 8BB0 and its counterparts
    // bypass that check when 204C/204D/2062 supplies a previous nickname.
    const std::string na="\x82\xc8",kanji="\x96\xbc";
    const std::array<std::string,3> written{"\x83\x69",kanji+na,kanji+na+na};
    const std::array<std::string,3> reading{na,na+na,na+na+na};
    const unsigned memo_lesson=letter?1u:2u;
    unsigned name_lines=0;
    for(unsigned stage=0;stage<=written.size();++stage) {
        const bool memo=stage==memo_lesson;
        // Start after the real greeting returned. Only the three complete
        // lesson calls below contribute to the lesson command map.
        if(stage==1 && trace) *trace=talk_sweep::Track(talk,true);
        if(stage) Check(talk.BeginTeaching(),"Lesson did not acquire the room after greeting");
        unsigned buttons=0,editors=0,plain=0,named=0,gifts=0,modals=0,active_names=0;
        unsigned last=stage?talk.message_pc():0;
        // Take ROBO's second follow-up reply on both gift outcomes for one
        // draw after a farewell. Keep the sender question itself unchanged.
        const bool robo_followup=!stage && actor==1 && letter;
        const bool second_reply=robo_followup && trial && trial->draw==0;
        std::vector<unsigned> answers,robo_lines;
        for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
            const unsigned pc=talk.message_pc();
            if(last!=pc) {
                last=pc;
                if(!stage) gift.Observe(actor,pc);
                if(robo_followup && pc==0x5aec2)
                    Check(talk.text().find(active.player.text())!=std::string_view::npos &&
                          talk.text().find(active.nickname.text())!=std::string_view::npos &&
                          talk.text().find(old.player.text())==std::string_view::npos,
                          "ROBO follow-up did not use the new player and companion");
                if(robo_followup && (pc==0x5af0d || pc==0x5af29 || pc==0x5af55))
                    robo_lines.push_back(pc);
                if(pc==sites.nickname) {
                    Check(!stage && talk.text().find(active.nickname.text())!=std::string_view::npos,
                          "Greeting lost the new companion's nickname");
                    ++active_names;
                }
                if(pc>=sites.plain_begin && pc<sites.end) {
                    Check(memo && talk.progress_flags()==1,"Repeated or prematurely completed memo");
                    if(pc<sites.letter_begin) ++plain;
                    else ++named;
                }
                if(talk.text().find(old.nickname.text())!=std::string_view::npos) {
                    Check(memo && letter && name_lines<sites.mentions.size() && pc==sites.mentions[name_lines],
                          "Previous nickname escaped its three source lines");
                    ++name_lines;
                }
            }
            if(auto bound=talk.random_requested()) {
                Check(*bound>0,"Invalid sender draw");
                talk.SupplyRandom(0);
            }
            if(talk.gift_requested()) {
                Check(!stage && ++gifts==1,"Unexpected first gift");
                const int slot=bag.AwardGift(actor,gift.draw,active.nickname.text(),2026,11,19);
                Check(slot==0,"Initial gift did not occupy the first slot");
                talk.SupplyGift(slot);
            }
            if(auto slot=talk.inventory_requested()) {
                Check(!stage && ++modals==1 && *slot==0,"Unexpected gift inventory request");
                gift.Open(bag,actor,*slot);
                talk.FinishInventory(!bag.slot_item(*slot));
            }
            if(talk.word_entry_requested()) {
                Check(stage && ++editors==1,"Unexpected sender word editor");
                talk.FinishWordEntry(written[stage-1],reading[stage-1]);
            }
            unsigned next=0,choice=1;
            if(talk.answer_interactive() && !buttons) {
                const auto& options=talk.answer_options();
                if(stage && answers.empty()) {
                    Check(options.size()==19,"Missing lesson categories");
                    choice=17;
                } else if(!stage || answers.size()>=3) {
                    Check(options.size()==2 && !options[0].empty() && !options[1].empty(),
                          "Missing greeting or memo options");
                    if((second_reply && pc==0x5aec2) || (stage && answers.size()==4)) choice=2;
                }
                Check(choice<=options.size(),"Invalid lesson choice");
                if(talk.answer_cursor()+1!=choice) next=0x40;
                else {
                    next=0x2000;
                    answers.push_back(pc);
                }
            }
            buttons=next;
            step(buttons);
            if(buttons==0x2000)
                Check(talk.answer_closing() && talk.last_answer()==int(choice),"Lost sender answer");
        }
        Check(talk.finished(),"Sender conversation timed out");
        if(!stage) {
            Check(body.entrance_finished() && active_names==1 && answers==introduction && gifts==1 && modals==1 &&
                  talk.wide_camera_requested() && talk.TakeFirstDayDiaryRequest() &&
                  !talk.TakeFirstDayDiaryRequest() && talk.progress_flags()==1,
                  "Wrong introduction branch, gift or diary return");
            if(robo_followup)
                Check(robo_lines==(second_reply?std::vector<unsigned>{0x5af55}:
                                               std::vector<unsigned>{0x5af0d,0x5af29}),
                      "Wrong ROBO follow-up after changing companion");
            if(trial) return gift.Finish(actor,letter,talk);
            continue;
        }
        const unsigned row=162+stage;
        const auto& words=talk.vocabulary();
        Check(talk.ordinary_source_return() && !talk.ordinary_active() && talk.counted_contact() &&
              editors==1 && talk.learned_word_serial()==stage && talk.learned_word_row()==row &&
              words.FieldText(row,1)==written[stage-1] && words.FieldText(row,2)==reading[stage-1] &&
              words.FieldInt(row,7)==65536 && bool(words.FieldInt(row,0)&0x2000)==(stage==1),
              "Sender lesson did not register the expected spelling and reading");
        const auto& expected=letter?sites.letter_questions:sites.plain_questions;
        const unsigned flags=stage>=memo_lesson?0x41u:1u;
        Check(plain==(memo && !letter?9u:0u) && named==(memo && letter?sites.letter_messages:0u) &&
              answers.size()==(memo?5u:3u) && (!memo || (answers[3]==expected[0] && answers[4]==expected[1])) &&
              talk.progress_flags()==flags && talk.ProgressFlagWords()[0].word==(0x20000000u|flags) &&
              name_lines==(letter?3u:0u),
              "Wrong memo branch, name, questions or one-time flag");
    }
    std::cout<<(trace?"sender-lessons actor=":"sender-greeting actor=")
             <<actor<<" sender="<<(prior?int(prior->actor):-1)
             <<" greeting_answers="<<introduction.size()<<" gifts=1 diaries=1 lessons=3 memo_lesson="<<memo_lesson
             <<" memo_answers=2 name_lines="<<name_lines<<" repeats=0 flags="<<talk.progress_flags()<<'\n';
}
} // namespace sender_greeting

void CheckSenderGreeting(const std::filesystem::path& dir,const recovered::PackageView& font,unsigned actor) {
    Check(actor<std::size(sender_greeting::scripts),"Invalid sender greeting actor");
    delivery_program::ObservedProgram observed;
    for(bool letter:{false,true}) {
        try {
            sender_greeting::Run(dir,font,actor,letter,(actor+4)%5);
            for(unsigned draw=0;draw<5;++draw) for(bool discard:{false,true}) {
                sender_greeting::OpeningGift trial{draw,discard};
                sender_greeting::Run(dir,font,actor,letter,(actor+4)%5,nullptr,&trial);
                Check(trial.visits && !trial.visits->program.empty(),"Missing opening gift script");
                delivery_program::RecordProgram(observed,*trial.visits);
            }
        } catch(const std::exception& e) {
            throw std::runtime_error("Sender greeting actor "+std::to_string(actor)+" letter "+
                                     std::to_string(letter)+": "+e.what());
        }
    }
    delivery_program::roster_sweep::WriteCommands(
        observed,actor,delivery_program::roster_sweep::Profile::arrival_gift);
}
