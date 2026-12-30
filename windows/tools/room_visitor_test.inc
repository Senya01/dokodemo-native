// The component clock supplies 12:04. The player can prepare a birthday or phone
// question or let the companion ask a first-time guest about the player.
enum class VisitorAnswer {
    already, date, private_answer, no_request,
    phone, phone_private, phone_revise, phone_cancel, phone_withdraw
};

VisitorAnswer VisitorReply(std::string_view value) {
    if(value=="already") return VisitorAnswer::already;
    if(value=="date") return VisitorAnswer::date;
    if(value=="private") return VisitorAnswer::private_answer;
    if(value=="automatic") return VisitorAnswer::no_request;
    if(value=="phone") return VisitorAnswer::phone;
    if(value=="phone-private") return VisitorAnswer::phone_private;
    if(value=="phone-revise") return VisitorAnswer::phone_revise;
    if(value=="phone-cancel") return VisitorAnswer::phone_cancel;
    if(value=="phone-withdraw") return VisitorAnswer::phone_withdraw;
    throw std::invalid_argument("Unknown visitor reply");
}

bool IsPhoneQuestion(VisitorAnswer reply) {
    return reply==VisitorAnswer::phone || reply==VisitorAnswer::phone_private ||
           reply==VisitorAnswer::phone_revise || reply==VisitorAnswer::phone_cancel ||
           reply==VisitorAnswer::phone_withdraw;
}

#include "room_visitor_phone_test.inc"

void CheckVisitorCard(const dokodemo::gameplay::RoomSaveOwners& state,VisitorAnswer reply) {
    const auto& guest=state.dictionary.children.at(0).children.at(601).children.at(0).children;
    const auto minute=state.day_words[1].children.at(0).word+724;
    const bool dated=reply==VisitorAnswer::date,phone=IsPhoneQuestion(reply);
    // 10E24 releases bit 0 and marks this as a first visit. The birthday
    // uses 1999 for the unknown year and the leap year 2000 to enter a day.
    Require(guest.size()==30 && guest[0].word==0x20000d24 && guest[1].text=="A" &&
            guest[2].text=="A" && guest[3].word==0x20000001 && guest[4].word==0x20000000 &&
            guest[5].word==(minute-0x10000000) && guest[6].word==guest[5].word &&
            guest[7].word==0x20000004 && guest[8].word==0x20000002 &&
            guest[9].word==0x20000006 && guest[12].word==0x20000002 &&
            guest[18].word==0x20007383 && guest[20].word==0x20000001 &&
            guest[23].word==(dated?0x29990229u:0u) && guest[29].word==(phone?0x20000002u:0x20000001u),
            "Missing saved identity, visit count or question flags");
    if(phone) {
        const auto answer=visitor_phone::ExpectedAnswer(reply);
        // ROBO FBC5 stores NIL only when the guest chooses privacy up front.
        // Both cancellations pass a tagged empty string through FB91.
        const bool privacy=reply==VisitorAnswer::phone_private;
        Require(guest[25].word==(privacy?0u:0x60000000u) && guest[25].children.empty() &&
                guest[25].text==(privacy?std::string_view{}:answer),"Wrong visitor phone value or tag");
        visitor_phone::CheckRows(state,visitor_phone::Phase::answered,answer);
        return;
    }
    const auto& questions=state.questions.children.at(0).children;
    const auto& answer=questions.at(0).children.at(0).children;
    const auto& next=questions.at(1).children.at(0).children;
    const std::string expected=dated ? "2\x8c\x8e" "29\x93\xfa" :
        reply==VisitorAnswer::already ? "\x82\xe0\x82\xa4 \x82\xa8\x82\xb5\x82\xa6\x82\xbd" :
                                        "\x83\x71\x83\x7e\x83\x63\x85\x40";
    Require(answer.at(0).word==0x20200414 && answer.at(1).word==0x20000259 &&
            answer.at(2).word==minute && answer.at(3).text=="\x92\x61\x90\xb6\x93\xfa" &&
            answer.at(4).text==expected && answer.at(5).word==guest[23].word && !answer.at(6).word &&
            next.at(0).word==0x2020040a && !next.at(1).word && next.at(2).word==minute,
            "Missing answer for visitor 601 or the next question");
    const auto labels=dokodemo::gameplay::FormatFriendCardAnswers(guest[23].word,guest[24].word);
    Require(labels.blood.empty() && (dated ?
            labels.birthday==" "+answer.at(4).text && !labels.zodiac.empty() :
            labels.birthday.empty() && labels.zodiac.empty()),
            "Notebook invented a guest answer or dropped the month and day");
}

void CheckAutomaticQuestion(const dokodemo::gameplay::RoomSaveOwners& state,unsigned actor,
                            const std::string& player,bool restored=false) {
    const auto& guest=state.dictionary.children.at(0).children.at(601).children.at(0).children;
    const auto& questions=state.questions.children.at(0).children;
    const auto& answer=questions.at(0).children.at(0).children;
    const auto minute=state.day_words[1].children.at(0).word+724;
    // At this controlled date the five independent saves exercise three
    // different questions. No draw or card field is supplied by the test.
    const bool relation=actor==0,rank=actor==4;
    const auto bit=relation?8u:rank?32u:16u;
    const auto category=relation?0x4000u:rank?0x8000u:0x2000u;
    const auto name="\x16"+player+"\x16";
    const auto prompt=name+(relation?"\x82\xc6 \x82\xc7\x82\xf1\x82\xc8 \x8a\xd6\x8c\x57\x82\xa9":
                        rank?"\x82\xc6 \x94\xe4\x82\xd7\x82\xbd\x82\xe7 \x82\xc7\x82\xf1\x82\xc8\x90\x6c\x82\xa9":
                             "\x82\xf0 \x82\xc7\x82\xa4 \x8e\x76\x82\xc1\x82\xc4\x82\xe9\x82\xa9");
    const std::string response=relation?"\x83\x67\x83\x82\x83\x5f\x83\x60":
                                rank?name+"\x82\xe6\x82\xe8\x82\xe0 \x83\x47\x83\x89\x83\x43\x90\x6c":
                                     "\x91\xe5\x8d\x44\x82\xab\x82\xc8\x90\x6c";
    Require(guest.size()==30 && guest[0].word==0x20000d24 && guest[1].text=="A" && guest[2].text=="A" &&
            guest[7].word==0x20000004 && guest[8].word==(relation?0x20000012:0x20000002) &&
            guest[9].word==(rank?0x20000106:0x20000006) && guest[20].word==0x20000001 &&
            !guest[23].word && guest[27].word==(bit==16?0x20000002:0) && guest[29].word==(0x20000000|bit),
            "Incorrect relationship, opinion or status after automatic question");
    Require(answer.at(0).word==(0x20000014|category) && answer.at(1).word==0x20000259 &&
            answer.at(2).word==minute && answer.at(3).text==prompt && answer.at(4).text==response &&
            !answer.at(5).word && !answer.at(6).word &&
            !questions.at(1).children.at(0).children.at(0).word,
            "Incorrect automatic answer or unexpected pending question");
    std::cout<<(restored?"Loaded visitor question actor ":"Guest question actor ")<<actor<<" row 601 mask "<<bit<<" category "<<category
             <<" prepared 0 recorded 1"<<std::endl;
}

// A returning visitor can keep the earlier word on their card or replace
// it. Both words belong to the same teacher in either outcome.
void CheckVisitorWords(const dokodemo::gameplay::RoomSaveOwners& state,
                       unsigned actor,unsigned words,bool replace,unsigned visits=0) {
    const auto& rows=state.dictionary.children.at(0).children;
    const auto& guest=rows.at(601).children.at(0).children;
    const auto saying=earned_stay::Spelling(replace?1:0);
    Require(guest.at(1).text=="A" && guest.at(2).text=="A" &&
            guest.at(20).word==0x20000000u+(visits?visits:words) && guest.at(26).text==saying &&
            guest.at(28).text==saying,"Unexpected teacher, visit count or saying on guest card");
    // The four named introduction slots already contain the player's
    // short word. Leave it on the tab alongside both of the visitor's.
    const unsigned start=actor?164:163;
    if(actor) Require(rows.at(163).children.at(0).children.at(1).text=="\x82\xc8",
                      "The visitor overwrote the resident's word");
    for(unsigned index=0;index<words;++index) {
        const auto text=earned_stay::Spelling(index);
        const auto& word=rows.at(start+index).children.at(0).children;
        Require(word.at(1).text==text && word.at(2).text==text && word.at(16).word==0x20000259 &&
                (word.at(0).word&0x41)==64,"Wrong word or teacher on the guest lesson");
    }
    Require(!rows.at(start+words).children.at(0).children.at(1).word,
            "Guest lesson added an unexpected word");
}

// A visitor case uses a separate process for each saved round trip. Observe
// only the restored companion, beginning after the room has taken control.
// The parent validates every child before merging these private traces.
struct VisitorProgram {
    bool enabled;
    unsigned actor=0;
    using Profile=ending_program::roster_sweep::Profile;
    Profile profile=Profile::visitors;
    std::shared_ptr<const dokodemo::gameplay::RoomScriptVisits> visits;

    void Start(dokodemo::gameplay::PostProfile& room,unsigned owner,bool teaching=false) {
        if(!enabled) return;
        Require(!visits,"Duplicate visitor script owner");
        actor=owner;
        profile=teaching?Profile::visitor_lessons:Profile::visitors;
        visits=room.TraceCurrentScript(owner);
    }
    void Phone(const visitor_phone::Dialogue& dialogue) {
        if(!enabled) return;
        using Outcome=dokodemo::gameplay::RoomScriptVisits::Outcome;
        constexpr unsigned calls[]={0xef8f,0xfae1,0xeed7,0xfd54,0xf945};
        Require(visits && actor<std::size(calls),"Missing phone visit owner");
        const auto call=calls[actor],line=visitor_phone::sites[actor].review;
        const auto& program=visits->program;
        unsigned entries=0,spoken=0;
        for(std::size_t n=0;n<program.size();++n) {
            if(program[n].site==line) ++spoken;
            if(program[n].site!=call) continue;
            // Each confirmation echoes the current draft. The header, three
            // pose commands, message and return are adjacent in all five scripts.
            Require(n+7<program.size() && program[n].opcode==0x20 &&
                    program[n].outcome==Outcome::target_frame &&
                    program[n+1].opcode==0x30 && program[n+1].site==line-8 &&
                    program[n+5].opcode==0x48 && program[n+5].site==line &&
                    program[n+6].opcode==0x31 && program[n+7].site==call+5 &&
                    program[n+7].opcode==0x91,"Incomplete guest number confirmation");
            ++entries;
        }
        Require(entries==dialogue.reviews && spoken==entries,"Guest review differs from the displayed number");
        profile=dialogue.answer==VisitorAnswer::phone || dialogue.answer==VisitorAnswer::phone_private ?
            Profile::visitor_phone : Profile::visitor_phone_revise;
    }
    int Finish(int result) const {
        if(!enabled || result) return result;
        Require(visits && !visits->program.empty(),"Missing guest script commands");
        using namespace ending_program;
        ObservedProgram seen;
        RecordProgram(seen,*visits);
        roster_sweep::WriteCommands(seen,actor,profile);
        return result;
    }
};

void CheckReportedGuest(const dokodemo::gameplay::RoomSaveOwners& state) {
    const auto& rows=state.dictionary.children.at(0).children;
    const auto& guest=rows.at(601).children.at(0).children;
    Require(guest.at(0).word==0x20000124 && guest.at(13).text=="A\x82\xb3\x82\xf1" &&
            !rows.at(602).children.at(0).children.at(0).word,
            "The player lost the guest's name or left an unreported visitor");
}

// Press Circle again while the banner is still up. The same conversation
// now belongs to the player. The first guest taught a word but left no
// new question for the player, so both totals should be announced.
int TakeBackIntroduction(ResumeDayRoom& run,const std::filesystem::path& game,
                         const dokodemo::gameplay::RoomSaveOwners& before,
                         unsigned actor,unsigned old,unsigned serial) {
    using namespace dokodemo::gameplay;
    constexpr unsigned people[]{0xbea5,0xc9bf,0xbd99,0xcb10,0xc7e6};
    constexpr unsigned words[]{0xbf15,0xca2b,0xbe07,0xcb76,0xc84e};
    unsigned answers=0,last=0;
    bool counted=false,learned=false;
    run.Key(0x2000);
    for(unsigned tick=1;tick<=9000;++tick) {
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("Player stopped at "+std::to_string(view.boundary_pc));
        Require(view.serial==serial && view.argument==2 && !view.word_entry_interactive,
                "The introduction lost its player");
        for(const auto& event:run.room.departure_events())
            Require(std::string_view(event.name)!="visitor-contact","The player was recorded as a guest");
        if(view.message_revealed && view.message_pc!=last && !view.displayed_lines.empty()) {
            last=view.message_pc;
            if(last==people[actor] || last==words[actor]) {
                Require(view.message.find("1")!=std::string::npos && SpeechPanelDrawn(run),
                        "Missing visitor totals in the room");
                if(last==people[actor]) {
                    Require(!counted && !learned,"Repeated guest total");
                    counted=true;
                } else {
                    Require(counted && !learned,"Wrong lesson total order");
                    learned=true;
                }
            }
        }
        if(view.option_count) {
            constexpr unsigned sizes[]{3,2,5,7,2,2,2};
            Require(answers<std::size(sizes) && view.option_count==sizes[answers],
                    "Wrong player interview question");
            if(answers==5 || answers==6) {
                Require(last==(answers==5?people[actor]:words[actor]) &&
                        view.displayed_options.at(1).find(answers==5?"1\x90\x6c":"1\x8c\xc2")==0,
                        "The reply label did not match the visible count");
            }
            const auto cursor=answers==0?2u:answers==3?1u:0u;
            Require(view.option_count>cursor && !view.displayed_options.at(cursor).empty(),"Missing player choice");
            for(unsigned n=0;n<cursor;++n) run.Key(0x40);
            run.Key(0x2000);
            Require(run.room.conversation_snapshot().chosen_option==int(cursor+1),"Player choice not accepted");
            ++answers;
            continue;
        }
        if(view.completed) break;
        run.Step();
    }
    const auto done=run.room.conversation_snapshot();
    Require(done.completed && answers==7 && counted && learned && !done.introduction_title && !done.introduction_navigation,
            "The player did not close the invitation after the two reports");
    run.Until([&]{
        const auto current=run.room.activity_snapshot();
        return current.serial>old && current.started_command.has_value() && current.inputs.scene==0;
    },"Home did not resume after the player took over");
    const auto command=*run.room.activity_snapshot().started_command;
    run.Save();
    const auto fresh=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto after=RoomSaveOwners::FromActorGraph(fresh->actor);
    CheckVisitorWords(after,actor,1,false);
    CheckReportedGuest(after);
    Require(after.contact_count.children.at(0).word==before.contact_count.children.at(0).word+2,
            "Guest and player must count once each");
    std::cout<<"Visitor handoff actor "<<actor<<" row 601 guest 1 word 1 answers "<<answers
             <<" contacts 2 ASC "<<command<<std::endl;
    return 0;
}

int CheckNewVisitor(VisitorProgram& script,const std::filesystem::path& game,const std::filesystem::path& input,std::string_view mode) {
    using namespace dokodemo::gameplay;
    const bool report=mode=="report",teach=report || mode=="lesson";
    const auto reply=VisitorReply(teach?"automatic":mode);
    const bool automatic=reply==VisitorAnswer::no_request,phone=IsPhoneQuestion(reply);
    const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(input),RetailSaveProfile{});
    const auto actor=saved.profile.ReadProfile().actor;
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const auto day=owners.day_words.at(0).children.at(0).word&0x0fffffffu;
    const auto& prior=owners.dictionary.children.at(0).children;
    Require(!prior.at(601).children.at(0).children.at(0).word &&
            owners.questions.children.at(0).children.at(0).children.at(0).children.at(0).word==
                (automatic?0:phone?0x2020080a:0x2020040a),
            "Unexpected guest or pending question in the starting slot");
    if(phone) visitor_phone::CheckRows(owners,visitor_phone::Phase::pending);
    auto clock=saved.profile.SavedAt();
    clock[1]=0;
    clock[2]=4;
    clock[3]=12;
    ResumeDayRoom run(game,saved,clock);
    run.keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    if(!run.keyboard->LoadSoftkey(game/"assets/game/title",error)) throw std::runtime_error(error);
    run.Start(day,day);
    script.Start(run.room,actor,teach);
    const auto activity=run.room.activity_snapshot().serial;
    const auto next=run.room.conversation_snapshot().serial+1;
    run.OpenMenu();
    for(unsigned n=0;n<3;++n) run.Key(0x40);
    Require(run.room.teaching_snapshot().menu_cursor==4,"Friends row was not selected");
    run.Key(0x2000); run.Rest(30);
    run.Key(0x2000);
    struct Choice { unsigned count,cursor; std::string label; };
    std::vector<Choice> menu{
        {3,0,"\x82\xb2\x8f\xd0\x89\xee \x8e\x6e\x82\xdf\x82\xe9"},
        {2,0,"\x82\xcd\x82\xb6\x82\xdf\x82\xc4\x82\xcc\x90\x6c"},
        {2,0,"\x8f\x97"},
        {2,1,"\x89\xbd\x82\xa9\x82\xc8\x81\x48"}
    };
    if(automatic) {
        if(actor==0) menu.push_back({6,2,"\x83\x67\x83\x82\x83\x5f\x83\x60"});
        else if(actor==4) menu.push_back({4,0,"\x83\x47\x83\x89\x83\x43\x90\x6c"});
        else menu.push_back({8,1,"\x91\xe5\x8d\x44\x82\xab"});
    } else if(phone && reply!=VisitorAnswer::phone_private) {
        menu.push_back({3,0,"\x82\xa2\x82\xa2\x82\xe6"});
        // ROBO FAF5. The second choice repeats the editor from FAA4.
        // The third returns an empty string. A keypad cancellation skips ASK.
        if(reply==VisitorAnswer::phone_revise)
            menu.push_back({3,1,"\x82\xe2\x82\xe8\x82\xc8\x82\xa8\x82\xb5"});
        if(reply==VisitorAnswer::phone_withdraw)
            menu.push_back({3,2,"\x82\xe2\x82\xc1\x82\xcf\x83\x84\x83\x81"});
        else if(reply!=VisitorAnswer::phone_cancel)
            menu.push_back({3,0,"\x82\xbb\x82\xa4"});
    } else if(reply==VisitorAnswer::date) {
        menu.push_back({3,0,"\x82\xa2\x82\xa2\x82\xe6"});
        menu.push_back({12,1,"2\x8c\x8e"});
        menu.push_back({29,28,"29"});
        menu.push_back({2,0,"\x82\xbb\x82\xa4"});
    } else if(reply==VisitorAnswer::already) {
        menu.push_back({3,2,"\x82\xe0\x82\xa4 \x82\xa8\x82\xb5\x82\xa6\x82\xbd"});
    } else {
        menu.push_back({3,1,"\x83\x71\x83\x7e\x83\x63\x85\x40"});
    }
    if(teach) {
        menu.push_back({2,0,"\x82\xa6\x81\x5b\x82\xc1\x82\xc6\x82\xcb"});
        menu.insert(menu.end(),{{19,12,{}},{4,0,{}},{2,0,{}},{5,0,{}},{6,5,{}}});
    } else menu.push_back({2,1,"\x82\xa8\x82\xb5\x82\xa6\x82\xc8\x82\xa2"});
    menu.push_back({2,1,"\x83\x6f\x83\x43\x83\x6f\x83\x43"});
    unsigned waiting=0,press=0,editor=0,last=0;
    unsigned press_frame=0,confirm_delay=0,confirms=0,confirm_volume=0;
    unsigned asked=0,lines=0,mentions=0,updates=0,resumed=0;
    visitor_phone::Dialogue phone_dialogue{reply};
    bool complete=false,visible=false,entered=false;
    for(unsigned tick=1;tick<=12000;++tick) {
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("Visitor stopped at "+std::to_string(view.boundary_pc));
        Require(view.serial==next && view.argument==2,"Visitor lost the room controller");
        if(press && !editor) {
            // Read the effects from the completed update before Step clears them.
            // Event (12,5) posts on the press. On the next update 8DA7B calls
            // 8D4CC(2,0), reaching the scaled GAME73 confirmation at 8D507.
            const auto delay=run.frames-press_frame;
            for(const auto& cue:run.room.requested_effects()) {
                if(cue.bank!=5 || cue.group!=0 || cue.sequence!=4) continue;
                Require(delay==1 && !confirms && cue.scaled && cue.volume==128,
                        "Wrong or repeated visitor confirmation");
                Require(dokodemo::audio::Win32Player::UsesNullOutput(),"Visitor confirmation needs null output");
                TitleEffects effects(game/"assets/audio");
                effects.SetVolumeSetting(unsigned(run.room.options_snapshot().values[1]));
                Require(effects.Play(cue) && effects.Error().empty() && !effects.CharacterVoicePlaying(),
                        "Visitor confirmation was rejected or used the character voice");
                ++confirms;
                confirm_delay=delay;
                confirm_volume=cue.volume;
            }
            Require(confirms==(delay?1u:0u),"Missing visitor confirmation on the update after Circle");
        }
        for(const auto& event:run.room.departure_events())
            if(std::string_view(event.name)=="visitor-contact") {
                Require(asked==menu.size() && !updates,"Unexpected visitor count update");
                ++updates;
            }
        if(view.word_entry_interactive) {
            if(teach && editor) {
                Require(!entered && asked==6 && view.introduction_title,
                        "Unexpected word editor during the first visit");
                earned_stay::TypeWord(run,earned_stay::Spelling(0),8);
                entered=true;
                continue;
            }
            if(phone && editor) {
                Require(!view.introduction_navigation && view.introduction_title,
                        "Unexpected phone editor in the introduction");
                phone_dialogue.EnterNumber(run,asked);
                last=0; // A corrected number is read back at the same message PC.
                continue;
            }
            Require(asked==2 && !editor && !view.introduction_navigation && view.introduction_title,
                    "Unexpected name editor for visitor");
            Require(!run.room.EditingVisitorPhone() && !run.room.CommitVisitorPhone("0") &&
                    !run.room.BackspaceVisitorPhone(),"Visitor name editor received phone input");
            editor=tick;
            const auto tap=[&](unsigned key){ run.Step(); run.Step(key); run.Step(); };
            tap(0x10); tap(0x20); tap(0x20);
            run.Rest(4);
            tap(0x20);
            tap(0x2000); run.Rest(4); tap(0x2000);
            tap(0x8000); tap(0x8000);
            Require(run.room.teaching_snapshot().written=="A","Name entry did not match visitor");
            tap(0x8000);
            continue;
        }
        if(view.introduction_navigation && !view.message_pc) {
            if(updates) ++resumed;
            if(report && resumed==12) {
                Require(asked==menu.size() && updates==1 && entered && mentions && confirms==1 && visible,
                        "First guest did not finish before returning control to the player");
                return TakeBackIntroduction(run,game,owners,actor,activity,next);
            }
            if(++waiting==12) {
                press=tick;
                run.Step(0x2000);
                press_frame=run.frames;
                continue;
            }
        }
        if(view.message_revealed && view.message_pc!=last && !view.displayed_lines.empty()) {
            last=view.message_pc;
            if(phone) phone_dialogue.Observe(actor,view,asked);
            ++lines;
            visible|=SpeechPanelDrawn(run);
            for(const auto& use:view.word_operands)
                if(use.row==601 && use.field==1 && use.length==1) {
                    Require(view.message.find("A\x82\xb3\x82\xf1")!=std::string::npos,"Wrong visitor name in speech");
                    ++mentions;
                }
        }
        if(view.option_count) {
            Require(asked<menu.size(),"Too many visitor questions");
            const auto& choice=menu[asked++];
            if(choice.count!=view.option_count || view.displayed_options.at(choice.cursor).empty() ||
               (!choice.label.empty() && view.displayed_options.at(choice.cursor)!=choice.label))
                throw std::runtime_error("Unexpected option at visitor choice "+std::to_string(asked));
            if(choice.count==29) for(unsigned i=0;i<29;++i)
                Require(view.displayed_options.at(i)==std::to_string(i+1),"Incorrect day list");
            for(unsigned n=0;n<choice.cursor;++n) run.Key(0x40);
            run.Key(0x2000);
            Require(run.room.conversation_snapshot().chosen_option==int(choice.cursor)+1,
                    "The introduction did not accept the requested option");
            continue;
        }
        if(view.completed) {
            complete=true;
            break;
        }
        // Hold Circle through delivery, then release during the approach.
        run.Step(press && run.frames==press_frame ? 0x2000u : 0u);
    }
    Require(complete && visible && press && editor>press+2 && confirms==1 && asked==menu.size() && lines && mentions &&
            updates==1 && resumed>3600 && !run.room.conversation_snapshot().introduction_title,
            "Visitor did not finish, resume the invitation or close the menu");
    run.Until([&]{
        const auto current=run.room.activity_snapshot();
        return current.serial>activity && current.started_command.has_value();
    },"Room activity did not resume after the introduction");
    const auto command=*run.room.activity_snapshot().started_command;
    run.Save();
    const auto actual=DecodeRetailUtilityRequest(ReadRetailSlot(game/"savedata"/"UCJS10002000"),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(actual.actor);
    if(teach) {
        Require(entered,"Guest did not use the lesson editor");
        CheckVisitorWords(after,actor,1,false);
    }
    if(automatic) CheckAutomaticQuestion(after,actor,std::string(saved.profile.ReadProfile().player.text()));
    else CheckVisitorCard(after,reply);
    if(phone) {
        Require(actual.profile.ReadProfile().actor==actor &&
                actual.profile.ReadProfile().phone.text()==saved.profile.ReadProfile().phone.text(),
                "The introduction changed the player's profile");
        phone_dialogue.Check(actor,mode);
        script.Phone(phone_dialogue);
    }
    Require(after.contact_count.children.at(0).word==owners.contact_count.children.at(0).word+1,
            "First visitor was not one counted contact");
    for(unsigned i=600;i<700;++i)
        if(i!=601) Require(EncodeKscSaveGraph(prior.at(i).children.at(0))==
                           EncodeKscSaveGraph(after.dictionary.children.at(0).children.at(i).children.at(0)),
                           "Visitor changed a different card");
    std::cout<<"First visitor actor "<<actor<<" reply "<<mode<<" choices "<<asked<<" lines "<<lines
             <<" mentions "<<mentions<<" updates "<<updates<<" resumed "<<resumed<<" contacts 1 ASC "
             <<command<<std::endl;
    std::cout<<"Guest confirm actor "<<actor<<" reply "<<mode<<" delay "<<confirm_delay
             <<" count "<<confirms<<" volume "<<confirm_volume<<'\n';
    return 0;
}

// A component-only copy puts the second guest at the last possible row.
// Check the returned row after a sort, a fresh cancellation and a normal
// notebook visit. Neither the live room nor the save uses the sparse copy.
void CheckVisitorListOrder(const std::filesystem::path& game,
                           const dokodemo::gameplay::AcceptedProfile& profile,
                           const dokodemo::gameplay::RoomSaveOwners& state) {
    using namespace dokodemo::gameplay;
    auto dictionary=state.dictionary;
    auto& rows=dictionary.children.at(0).children;
    Require(!rows.at(699).children.at(0).children.at(0).word,"Last guest row was occupied");
    rows.at(699)=rows.at(601);
    auto& guest=rows.at(699).children.at(0).children;
    guest.at(1).text=guest.at(2).text="B";
    RoomVocabulary words;
    std::string error;
    if(!words.Load(game/"assets/game/post-profile",profile,error)) throw std::runtime_error(error);
    words.RestoreSaveTables(dictionary,state.questions);
    RoomFriendNotebook book;
    const auto key=[&](unsigned button) { book.Step(button,true,nullptr); book.Step(0,true,nullptr); };
    book.Open(0x2000,&words,RoomFriendNotebook::Purpose::choose_guest);
    book.Step(0x2000,true,nullptr);
    key(0x2000);
    Require(book.ready() && book.count()==2 && book.selected_row()==601,"Held confirm opened a guest");
    key(0x80);
    Require(book.tab()==3 && book.selection()==0 && book.selected_row()==699,"Sorted visitor identity lost");
    key(0x2000);
    Require(book.closing() && book.ChosenGuest()==699,"Visitor selection used the displayed index");
    book.Open(0,&words,RoomFriendNotebook::Purpose::choose_guest);
    book.Step(0,true,nullptr);
    key(0x4000);
    Require(book.closing() && book.ChosenGuest()==-1,"Cancel reused a previous result");
    book.Open(0,&words);
    book.Step(0,true,nullptr);
    key(0x2000);
    for (unsigned i=0;i<9;++i) book.Step(0,true,nullptr);
    Require(book.actions_ready() && book.action_cursor()==0,"No friend actions in the regular notebook");
    key(0x2000);
    for (unsigned i=0;i<9;++i) book.Step(0,true,nullptr);
    Require(book.detail() && !book.closing() && book.selected_row()==601,"Notebook no longer opens a card");
}

// The modal visitor list and the notebook opened from the room share a
// renderer. Only the script prompt can return a guest to the introduction.
// Continue with the selected guest after sorting the list. Choose the second
// visit greeting, open a custom question, back out at the preset list, ask
// about the player and keep the answer private before saying goodbye.
int CheckReturningVisit(ResumeDayRoom& run,const std::filesystem::path& game,
                     const dokodemo::gameplay::RoomSaveOwners& owners,unsigned actor,unsigned old,
                     unsigned serial,const std::string& player,unsigned repeat) {
    using namespace dokodemo::gameplay;
    const unsigned visit=repeat?repeat:2;
    const unsigned counts[]{2,visit>2?4u:3u,3,7,2,2,2};
    constexpr unsigned closing[]{0xe975,0xf4c7,0xe8bd,0xf73a,0xf32b};
    unsigned answers=0,lines=0,mentions=0,last=0,updates=0,resumed=0,replies=0;
    bool visible=false,complete=false;
    run.Key(0x2000);
    for(unsigned tick=1;tick<=10000;++tick) {
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("Returning visitor stopped at "+std::to_string(view.boundary_pc));
        Require(view.serial==serial && view.argument==2 && !view.word_entry_interactive,
                "Returning guest opened a name editor or lost the introduction");
        for(const auto& event:run.room.departure_events())
            if(std::string_view(event.name)=="visitor-contact") {
                Require(answers==std::size(counts) && !updates,"Unexpected repeat visit update");
                ++updates;
            }
        if(view.introduction_navigation && !view.message_pc && updates) ++resumed;
        if(view.message_revealed && view.message_pc!=last && !view.displayed_lines.empty()) {
            last=view.message_pc;
            ++lines;
            visible|=SpeechPanelDrawn(run);
            if(last==closing[actor]) ++replies;
            for(const auto& use:view.word_operands)
                if(use.row==601 && use.field==(repeat?13:1) && use.length==1) {
                    Require(view.message.find(repeat?"A":"A\x82\xb3\x82\xf1")!=std::string::npos,"Wrong returning guest");
                    ++mentions;
                }
        }
        if(view.option_count) {
            Require(answers<std::size(counts) && view.option_count==counts[answers],
                    "Unrecognized repeat visit menu");
            if(!answers)
                Require(view.displayed_options.at(1)==
                        "\x89\xef\x82\xc1\x82\xbd\x82\xcc"+std::to_string(visit)+"\x89\xf1\x96\xda\x82\xbe\x82\xcb",
                        "Wrong visit number in the greeting");
            if(answers==1) Require(view.displayed_options.at(2).find(player)!=std::string::npos,
                                   "Wrong player in the custom question");
            if(answers==4) Require(view.displayed_options.front()==player+"\x82\xcc\x97\x6c\x8e\x71\x81\x48",
                                   "Missing follow-up about the player");
            if(answers==6) Require(view.displayed_options.at(1)=="\x83\x6f\x83\x43\x83\x6f\x83\x43",
                                   "Missing goodbye option");
            // Ask the same question in each visit and back out before saving it.
            // From visit three onward a fourth, unrelated action is available.
            const auto choice=answers==1?3u:view.option_count;
            for(unsigned n=1;n<choice;++n) run.Key(0x40);
            run.Key(0x2000);
            Require(run.room.conversation_snapshot().chosen_option==int(choice),
                    "The repeat visit did not accept the requested option");
            ++answers;
            continue;
        }
        if(view.completed) {
            complete=true;
            break;
        }
        run.Step();
    }
    Require(complete && visible && answers==std::size(counts) && lines>=15 && mentions && replies==1 &&
            updates==1 && resumed>3600 && !run.room.conversation_snapshot().introduction_title,
            "The repeat meeting did not finish and release the invitation");
    run.Until([&]{
        const auto current=run.room.activity_snapshot();
        return current.serial>old && current.started_command.has_value();
    },"Room activity did not resume after the repeat visit");
    const auto command=*run.room.activity_snapshot().started_command;
    run.Save();
    const auto actual=DecodeRetailUtilityRequest(ReadRetailSlot(game/"savedata"/"UCJS10002000"),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(actual.actor);
    Require(after.contact_count.children.at(0).word==owners.contact_count.children.at(0).word+1 &&
            EncodeKscSaveGraph(after.questions.children.at(0))==EncodeKscSaveGraph(owners.questions.children.at(0)),
            "Wrong visit count or changed question after cancellation");
    const auto& prior=owners.dictionary.children.at(0).children;
    const auto& cards=after.dictionary.children.at(0).children;
    for(unsigned i=600;i<700;++i) {
        auto expected=prior.at(i).children.at(0);
        auto& fields=expected.children;
        if(i==601) {
            // 10E24 stamps the visit minute in both fields. An intervening
            // conversation can have changed the last-use field to a date.
            Require(fields.at(20).word==0x20000000u+visit-1,"Unexpected prior visit count");
            fields.at(0).word|=0x400;
            fields.at(5).word+=(repeat==2?6:2);
            fields.at(6).word=fields.at(5).word;
            fields.at(20).word+=1;
        }
        // A successful word draw clears scratch marks on every row, including empty cards.
        if(actor>=2) fields.at(17).word=0x20000000;
        Require(EncodeKscSaveGraph(expected)==EncodeKscSaveGraph(cards.at(i).children.at(0)),
                "Unexpected field changed during repeat visit");
    }
    std::cout<<(repeat?"Follow-up visit actor ":"Second visit actor ")<<actor<<" row 601 count "<<visit
             <<" choices "<<answers<<" lines "<<lines
             <<" mentions "<<mentions<<" replies "<<replies<<" updates "<<updates<<" resumed "<<resumed
             <<" cards 100 ASC "<<command<<std::endl;
    return 0;
}

// Second visit, ordinary report, third visit. Each phase starts in a new
// process with the six files from the preceding System save.
std::string GuestAdjective() { return "\x92\x6d\x82\xc1\x82\xc4\x82\xe9"; }

std::string GuestQuestion(bool kaeru=false) {
    return "A\x82\xc1\x82\xc4\x81\x63\n"+GuestAdjective()+(kaeru?"\x83\x50\x83\x8d":"")+"\x81\x48";
}

void CheckTemplateCard(const dokodemo::gameplay::RoomSaveOwners& owners,unsigned phase) {
    const auto& rows=owners.questions.children.at(0).children;
    const auto& question=rows.at(0).children.at(0).children;
    Require(rows.size()==20 && question.size()==7,"Lost guest question fields");
    if(!phase) {
        for(const auto& item:question)
            Require(!item.word && item.text.empty(),"Guest question did not clear");
        return;
    }
    const auto& guest=owners.dictionary.children.at(0).children.at(601).children.at(0).children;
    Require((phase==1 || phase==2) && question[0].word==(phase==1?0x20200104u:0x20200112u) &&
            question[1].word==0x20000259 && question[2].word==(guest.at(5).word|0x10000000u) &&
            question[3].text=="A" && !question[4].word && question[5].text==GuestAdjective() &&
            (phase==1?!question[6].word:question[6].text==GuestAdjective()),
            "Guest exchange did not preserve the subject, question and reply");
}

void CheckTemplateNeighbors(const dokodemo::gameplay::RoomSaveOwners& before,
                            const dokodemo::gameplay::RoomSaveOwners& after,unsigned changed=0) {
    for(unsigned i=0;i<20;++i) if(i!=changed)
        Require(dokodemo::gameplay::EncodeKscSaveGraph(before.questions.children.at(0).children.at(i).children.at(0))==
                dokodemo::gameplay::EncodeKscSaveGraph(after.questions.children.at(0).children.at(i).children.at(0)),
                "Guest exchange changed an unrelated question");
}

int CheckGuestTemplate(ResumeDayRoom& run,const std::filesystem::path& game,
                       unsigned actor,unsigned old,unsigned serial,unsigned visit,
                       const dokodemo::gameplay::RoomSaveOwners& before) {
    using namespace dokodemo::gameplay;
    const bool compose=visit==2;
    constexpr unsigned actions[]{2,3,2,3,1,2,1,2,2,2};
    constexpr unsigned close[]{2,3,3,7,2,2,2};
    constexpr unsigned compose_counts[]{2,3,3,3,7,4,3,2,2,2};
    constexpr unsigned delivery_counts[]{2,4,3,7,2,2,2};
    constexpr unsigned prompts[]{0xb19d,0xbc85,0xb0d2,0xbdd2,0xbaa9};
    constexpr unsigned questions[]{0xb56d,0xc05c,0xb495,0xc1d1,0xbe8b};
    constexpr unsigned deliveries[]{0xb65e,0xc158,0xb595,0xc2ce,0xbf7b};
    Require(actor<5 && (compose || visit==3),"Unexpected question exchange");
    CheckTemplateCard(before,compose?0:2);
    unsigned answered=0,last=0,editors=0,updates=0,lines=0,shown=0,delivered=0;
    run.Key(0x2000);
    for(unsigned tick=1;tick<=10000;++tick) {
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("Template stopped at "+std::to_string(view.boundary_pc));
        Require(view.serial==serial && view.argument==2,"Lost the template owner");
        for(const auto& event:run.room.departure_events()) if(std::string_view(event.name)=="visitor-contact") ++updates;
        if(view.message_revealed && view.message_pc!=last && !view.displayed_lines.empty()) {
            last=view.message_pc;
            ++lines;
            if(last==(compose?prompts:questions)[actor]) {
                Require(!shown && answered==(compose?6u:1u) && view.message==GuestQuestion()+"\n",
                        "Wrong guest question or unexpected prompt order");
                ++shown;
            }
            if(last==deliveries[actor]) {
                const std::string quoted="\x81\x75"+GuestAdjective()+"\x81\x76";
                Require(!compose && shown==1 && !delivered && answered==1 &&
                        view.message.find(quoted)==0,"Guest did not receive the stored reply");
                ++delivered;
            }
        }
        if(view.word_entry_interactive) {
            Require(compose && !editors++,"Unexpected guest subject editor");
            const auto tap=[&](unsigned key){ run.Step(); run.Step(key); run.Step(); };
            tap(0x10); tap(0x20); tap(0x20);
            run.Rest(4);
            tap(0x20);
            tap(0x2000); run.Rest(4); tap(0x2000);
            tap(0x8000); tap(0x8000);
            Require(run.room.teaching_snapshot().written=="A","Unexpected guest question subject");
            tap(0x8000);
            continue;
        }
        if(view.option_count) {
            Require(answered<(compose?std::size(actions):std::size(close)),"Extra option");
            const unsigned choice=(compose?actions:close)[answered];
            Require(view.option_count==(compose?compose_counts:delivery_counts)[answered] &&
                    choice<=view.option_count,"Wrong guest exchange options");
            if(compose && answered==4)
                Require(view.displayed_options.at(0)=="\x16"+GuestAdjective()+"\x16\x81\x48",
                        "The first preset did not ask about recognition");
            for(unsigned n=1;n<choice;++n) run.Key(0x40);
            run.Key(0x2000);
            Require(run.room.conversation_snapshot().chosen_option==int(choice),"Wrong guest menu choice");
            ++answered;
            continue;
        }
        if(view.completed) break;
        run.Step();
    }
    Require(run.room.conversation_snapshot().completed && updates==1 &&
            answered==(compose?std::size(actions):std::size(close)) && shown==1 &&
            delivered==!compose && editors==compose && lines==(compose?18u:22u)-(actor==0),
            "Incomplete question exchange");
    run.Until([&]{
        const auto current=run.room.activity_snapshot();
        return current.serial>old && current.started_command.has_value();
    },"No activity after visit");
    run.Save();
    const auto fresh=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto owners=RoomSaveOwners::FromActorGraph(fresh->actor);
    CheckTemplateCard(owners,compose?1:0);
    CheckTemplateNeighbors(before,owners);
    const auto& guest=owners.dictionary.children.at(0).children.at(601).children.at(0).children;
    Require(guest.at(0).word==0x20000524 && guest.at(20).word==0x20000000u+visit,
            "Guest exchange did not update the visit count");
    std::cout<<"Guest template actor "<<actor<<" row 601 visit "<<visit<<" choices "<<answered
             <<" lines "<<lines<<" editors "<<editors<<" questions "<<shown<<" delivered "<<delivered
             <<" pending "<<compose<<" other rows 19 saved 1\n";
    return 0;
}

// On the third visit the script offers a choice between two subjects.
// The next ordinary contact answers it. The fourth visit delivers the
// answer before the usual menu and clears the seven fields.
std::string ComparisonLabel() { return "\x8d\x44\x82\xab"; }
std::string ComparisonPrompt() {
    return "\x81\x75" "A\x81\x76\x82\xc6\n\x81\x75" "B\x81\x76\x81\x41\n"
           "\x82\xc7\x82\xc1\x82\xbf\x82\xcc\x95\xfb\x82\xaa\n";
}

void CheckComparisonCard(const dokodemo::gameplay::RoomSaveOwners& owners,unsigned answer) {
    const auto& guest=owners.dictionary.children.at(0).children.at(601).children.at(0).children;
    const auto& rows=owners.questions.children.at(0).children;
    // The abandoned draft occupied the first row until the introduction closed.
    CheckTemplateCard(owners,0);
    const auto& q=rows.at(1).children.at(0).children;
    Require(answer<=2 && rows.size()==20 && q.size()==7 &&
            q[0].word==(answer?0x20200212u:0x20200204u) && q[1].word==0x20000259 &&
            q[2].word==(guest.at(5).word|0x10000000u) && q[3].text=="A" && q[4].text=="B" &&
            q[5].text==ComparisonLabel() && (answer?q[6].text==q[2+answer].text:!q[6].word),
            "Wrong comparison owner, alternatives, label or answer");
}

int CheckGuestComparison(ResumeDayRoom& run,const std::filesystem::path& game,
                         unsigned actor,unsigned old,unsigned serial,unsigned visit,
                         const dokodemo::gameplay::RoomSaveOwners& before) {
    using namespace dokodemo::gameplay;
    const bool compose=visit==3;
    Require(actor<5 && (compose || visit==4),"Unexpected comparison visit");
    unsigned answer=0;
    if(compose) CheckTemplateCard(before,0);
    else {
        const auto& value=before.questions.children.at(0).children.at(1).children.at(0).children.at(6);
        answer=value.text=="A"?1:2;
        CheckComparisonCard(before,answer);
    }
    const std::string choice=answer==1?"A":"B";
    struct Menu { unsigned rows,selection; };
    constexpr Menu edit[]{{2,2},{4,4},{4,2},{4,3},{4,4},{6,1},{5,2},{3,1},{2,2},{2,2},{2,2}};
    constexpr Menu receive[]{{2,2},{2,1},{4,3},{3,3},{7,7},{2,2},{2,2},{2,2}};
    constexpr unsigned preview[]{0xb6dd,0xc1dc,0xb614,0xc34d,0xc003};
    constexpr unsigned prompt[]{0xb7b2,0xc2c8,0xb6e9,0xc427,0xc0e4};
    constexpr unsigned reply[]{0xb7f8,0xc312,0xb72f,0xc47d,0xc12d};
    constexpr unsigned reaction[]{0xb77f,0xc28a,0xb6b6,0xc3f7,0xc0af};
    const auto count=compose?std::size(edit):std::size(receive);
    unsigned answered=0,last=0,editors=0,updates=0,lines=0,seen=0,retries=0;
    run.Key(0x2000);
    for(unsigned tick=1;tick<=10000;++tick) {
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("Comparison stopped at "+std::to_string(view.boundary_pc));
        Require(view.serial==serial && view.argument==2,"Lost comparison owner");
        for(const auto& event:run.room.departure_events())
            if(std::string_view(event.name)=="visitor-contact") ++updates;
        if(view.message_revealed && view.message_pc!=last && !view.displayed_lines.empty()) {
            last=view.message_pc;
            ++lines;
            if(last==preview[actor]) {
                Require(compose && !seen && answered==7 && view.message.find(ComparisonLabel())==0,
                        "Wrong comparison preview");
                ++seen;
            }
            if(last==prompt[actor]) {
                Require(!compose && !seen && answered==1 &&
                        view.message.find(ComparisonPrompt()+"\x16"+ComparisonLabel()+"\x16")==0,
                        "Lost comparison prompt");
                ++seen;
            }
            if(last==reply[actor]) {
                Require(!compose && seen==1 && answered==1 && view.message.find("\x81\x75"+choice)==0,
                        "Wrong answer delivered");
                ++seen;
            }
            if(last==reaction[actor]) {
                Require(!compose && seen==2 && answered==2 &&
                        view.message.find("\x16"+choice+"\x16\x94\x68")!=std::string::npos,
                        "Wrong reaction after delivery");
                ++seen;
            }
        }
        if(view.word_entry_interactive) {
            Require(compose && editors<2 && answered==3+editors,"Unexpected editor in comparison");
            const auto tap=[&](unsigned key){ run.Step(); run.Step(key); run.Step(); };
            tap(0x10); tap(0x20); tap(0x20);
            run.Rest(4);
            tap(0x20); tap(0x2000); run.Rest(4);
            if(editors) tap(0x20);
            tap(0x2000); tap(0x8000); tap(0x8000);
            Require(run.room.teaching_snapshot().written==(editors?"B":"A"),"Incorrect subject draft");
            ++editors;
            tap(0x8000);
            continue;
        }
        if(view.option_count) {
            if(compose && answered==5 && !retries) {
                // A sixth selection reopens the prior panel. The fifth or a timeout
                // transfers control back to the guest identity menu.
                for(unsigned n : {6u,4u,5u}) {
                    Require(run.room.conversation_snapshot().option_count==(n==4?4u:6u),
                            "Unexpected comparison panel on retry");
                    if(n==5 && actor==4) {
                        run.Until([&]{return !run.room.conversation_snapshot().option_count;},
                                  "Comparison label did not time out",5401);
                    } else {
                        for(unsigned i=1;i<n;++i) run.Key(0x40);
                        run.Key(0x2000);
                    }
                    run.Until([&]{return run.room.conversation_snapshot().option_count!=0;},
                              "Guest comparison did not recover",500);
                }
                const auto picker=run.room.conversation_snapshot();
                Require(picker.option_count==3 && picker.displayed_options.at(1)=="\x91\x4f\x82\xc9\x89\xef\x82\xc1\x82\xc4\x82\xe9\x90\x6c" &&
                        !updates && !run.saves && !seen && editors==2,"Back did not reopen the guest menu");
                run.Key(0x40); run.Key(0x2000);
                run.Until([&]{return run.room.notebook_snapshot().list_ready;},"No guest list after retry",500);
                const auto card=run.room.notebook_snapshot();
                Require(card.resource==9 && card.row==601 && card.count==1 && card.written=="A" &&
                        card.reading=="A","Back changed the visitor list");
                run.Key(0x2000);
                ++retries;
                answered=last=editors=lines=0;
                continue;
            }
            Require(answered<count,"Extra comparison menu");
            const Menu row=compose?edit[answered]:receive[answered];
            Require(view.option_count==row.rows,"Wrong comparison menu size");
            if(compose && answered==1)
                Require(view.displayed_options.at(3).find("\x81\x9b\x81\x9b\x82\xc6\x81\x7e\x81\x7e")!=std::string::npos,
                        "Missing two-subject action");
            if(compose && answered==6)
                Require(view.displayed_options.at(2).find("\x16" "A\x16")!=std::string::npos &&
                        view.displayed_options.at(3).find("\x16" "B\x16")!=std::string::npos &&
                        view.displayed_options.at(4).find(ComparisonLabel())!=std::string::npos,
                        "Incomplete comparison after both edits");
            for(unsigned n=1;n<row.selection;++n) run.Key(0x40);
            run.Key(0x2000);
            Require(run.room.conversation_snapshot().chosen_option==int(row.selection),"Wrong guest menu choice");
            ++answered;
            continue;
        }
        if(view.completed) break;
        run.Step();
    }
    Require(run.room.conversation_snapshot().completed && updates==1 && answered==count &&
            seen==(compose?1:3) && editors==(compose?2:0) && lines==(compose?19u:23u)-(actor==0),
            "Incomplete comparison");
    run.Until([&]{return run.room.activity_snapshot().serial>old && run.room.activity_snapshot().started_command.has_value();},
              "No new activity after comparison");
    run.Save();
    const auto fresh=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto owners=RoomSaveOwners::FromActorGraph(fresh->actor);
    if(compose) CheckComparisonCard(owners,0);
    else {
        const auto& cleared=owners.questions.children.at(0).children.at(1).children.at(0).children;
        Require(cleared.size()==7,"Wrong comparison extent after delivery");
        for(const auto& item:cleared) Require(!item.word && item.text.empty(),"Comparison not cleared");
    }
    CheckTemplateNeighbors(before,owners,1);
    const auto& guest=owners.dictionary.children.at(0).children.at(601).children.at(0).children;
    Require(guest.at(0).word==0x20000524 && guest.at(20).word==0x20000000u+visit,
            "Guest comparison did not update the visit count");
    Require(retries==unsigned(compose) &&
            owners.contact_count.children.at(0).word==before.contact_count.children.at(0).word+1,
            "Missing comparison retry or an extra contact");
    if(compose) std::cout<<"Guest comparison retry actor "<<actor<<" row 601 labels 2 back "<<int(actor!=4)
                        <<" timeout "<<int(actor==4)<<" contacts 0 saves 0\n";
    std::cout<<"Guest comparison actor "<<actor<<" row 601 visit "<<visit<<" choices "<<answered
             <<" lines "<<lines<<" editors "<<editors<<" selected "<<answer<<" shown "<<seen
             <<" pending "<<compose<<" other rows 19 saved 1\n";
    return 0;
}

int CheckReturningLesson(ResumeDayRoom& run,const std::filesystem::path& game,
                         const dokodemo::gameplay::RoomSaveOwners& before,unsigned actor,
                         unsigned old,unsigned serial,bool replace) {
    using namespace dokodemo::gameplay;
    CheckVisitorWords(before,actor,1,false);
    const unsigned counts[]{2,3,19,4,2,5,2,2,2,2};
    const unsigned choices[]{2,2,13,1,1,1,replace?2u:1u,2,2,2};
    const auto first=earned_stay::Spelling(0),second=earned_stay::Spelling(1);
    unsigned answers=0,editors=0,updates=0,resumed=0;
    bool compared=false;
    run.Key(0x2000);
    for(unsigned tick=1;tick<=12000;++tick) {
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("Returning lesson stopped at "+std::to_string(view.boundary_pc));
        Require(view.serial==serial && view.argument==2,"Lost the returning lesson owner");
        for(const auto& event:run.room.departure_events())
            if(std::string_view(event.name)=="visitor-contact") {
                Require(answers==std::size(counts) && !updates,"Unexpected visitor count update after lesson");
                ++updates;
            }
        if(view.introduction_navigation && !view.message_pc && updates) ++resumed;
        if(view.word_entry_interactive) {
            Require(answers==2 && !editors && view.introduction_title,"Unexpected returning word editor");
            earned_stay::TypeWord(run,second,8);
            ++editors;
            continue;
        }
        if(view.option_count) {
            if(answers>=std::size(counts) || counts[answers]!=view.option_count)
                throw std::runtime_error("Unexpected returning lesson choice "+std::to_string(answers+1)+
                                         " count "+std::to_string(view.option_count));
            const auto choice=choices[answers];
            Require(!view.displayed_options.at(choice-1).empty(),"Missing guest choice text");
            if(answers==6) {
                Require(view.displayed_options.at(0).find(first)!=std::string::npos &&
                        view.displayed_options.at(1).find(second)!=std::string::npos,
                        "Guest was not offered the old and new spelling in that order");
                compared=true;
            }
            if(answers==7)
                Require(view.displayed_options.at(1)=="\x82\xa8\x82\xb5\x82\xa6\x82\xc4\x81\x48",
                        "Missing report about the player");
            if(answers==8)
                Require(view.displayed_options.at(1)=="\x94\xe9\x96\xa7\x82\xbe\x82\xcb",
                        "Missing guest privacy option");
            if(answers==9)
                Require(view.displayed_options.at(1)=="\x83\x6f\x83\x43\x83\x6f\x83\x43","Missing guest farewell");
            for(unsigned n=1;n<choice;++n) run.Key(0x40);
            run.Key(0x2000);
            Require(run.room.conversation_snapshot().chosen_option==int(choice),"Visitor lesson answer was not accepted");
            ++answers;
            continue;
        }
        if(view.completed) break;
        run.Step();
    }
    Require(run.room.conversation_snapshot().completed && answers==std::size(counts) &&
            editors==1 && compared && updates==1 && resumed>3600 && !run.room.conversation_snapshot().introduction_title,
            "Returning lesson did not finish and release the invitation");
    run.Until([&]{
        const auto current=run.room.activity_snapshot();
        return current.serial>old && current.started_command.has_value();
    },"Room activity did not resume after the second lesson");
    const auto command=*run.room.activity_snapshot().started_command;
    run.Save();
    const auto fresh=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto after=RoomSaveOwners::FromActorGraph(fresh->actor);
    CheckVisitorWords(after,actor,2,replace);
    Require(after.contact_count.children.at(0).word==before.contact_count.children.at(0).word+1 &&
            EncodeKscSaveGraph(after.questions.children.at(0))==EncodeKscSaveGraph(before.questions.children.at(0)),
            "Unexpected contact count or question after second lesson");
    std::cout<<"Visitor lesson actor "<<actor<<" row 601 choice "<<(replace?2:1)<<" answers "<<answers
             <<" words 2 saying "<<(actor?164:163)+unsigned(replace)<<" updates "<<updates<<" resumed "<<resumed
             <<" ASC "<<command<<std::endl;
    return 0;
}

// Read the word from the visitor's fourth save. The regular home lesson
// must recognize the teacher even after the guest has left the room.
int RepeatSavedGuestWord(VisitorProgram& script,const std::filesystem::path& game,const std::filesystem::path& input) {
    using namespace dokodemo::gameplay;
    const auto saved=DecodeTestSlot(ReadRetailSlot(input));
    const auto actor=saved->profile.ReadProfile().actor;
    const auto before=RoomSaveOwners::FromActorGraph(saved->actor);
    CheckVisitorWords(before,actor,2,false,4);
    constexpr unsigned named[]{0x47ee,0x47f6,0x4846,0x474b,0x470d};
    constexpr unsigned prompt[]{0x7755,0x77a0,0x77a2,0x772d,0x76ba};
    const unsigned row=actor?164:163;
    const auto& original=before.dictionary.children.at(0).children.at(row).children.at(0).children;
    const auto& text=original.at(1).text;
    const auto day=before.day_words.at(0).children.at(0).word&0x0fffffffu;
    ResumeDayRoom run(game,*saved,saved->profile.SavedAt());
    run.keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    if(!run.keyboard->LoadSoftkey(game/"assets/game/title",error)) throw std::runtime_error(error);
    run.Start(day,day);
    script.Start(run.room,actor,true);
    const auto serial=run.room.conversation_snapshot().serial+1;
    const auto initial=run.room.teaching_snapshot().learned_serial;
    run.OpenMenu();
    run.Step(0x2000);
    unsigned last=0,editors=0,mentions=0,answers=0,old=0;
    bool asked=false,credited=false;
    for(unsigned tick=1;tick<=12000;++tick) {
        run.Step();
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("Repeat guest word stopped at "+std::to_string(view.boundary_pc));
        if(view.serial<serial) continue;
        Require(view.serial==serial && view.argument==1,"Lost free lesson after guest left");
        if(view.word_entry_interactive) {
            Require(!editors++,"Unexpected repeat editor");
            old=run.room.activity_snapshot().serial;
            earned_stay::TypeWord(run,text);
            continue;
        }
        if(view.message_pc && last!=view.message_pc && view.message_revealed && !view.displayed_lines.empty()) {
            last=view.message_pc;
            if(last==named[actor]) credited=SpeechPanelDrawn(run);
            for(const auto& item:view.word_operands) {
                if(item.row==601) {
                    Require(credited && !asked && item.field==1 && view.message.substr(item.offset,item.length)=="A",
                            "Lost visitor name in a saved lesson");
                    ++mentions;
                }
                if(last==prompt[actor] && item.row==int(row) && item.field==1 &&
                   view.message.substr(item.offset,item.length)==text)
                    asked=SpeechPanelDrawn(run);
            }
        }
        if(view.option_count) {
            Require(view.option_count==5 && credited && asked && mentions==2 && !answers &&
                    view.displayed_options.at(1)=="\x8d\x44\x82\xab","Wrong question after guest lesson");
            earned_stay::Tap(run,0x40);
            run.Step(0x2000);
            Require(run.room.conversation_snapshot().chosen_option==2,"Repeat opinion refused");
            ++answers;
        }
        if(view.completed) break;
    }
    const auto result=run.room.teaching_snapshot();
    Require(run.room.conversation_snapshot().completed && answers==1 && editors==1 && !result.word_open &&
            result.learned_serial==initial,"Guest word registered a second time");
    run.Until([&]{
        const auto activity=run.room.activity_snapshot();
        return activity.serial>old && activity.started_command && activity.inputs.scene==0;
    },"Room did not resume after the saved lesson",6400);
    const auto command=*run.room.activity_snapshot().started_command;
    run.Save();
    const auto fresh=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto after=RoomSaveOwners::FromActorGraph(fresh->actor);
    CheckVisitorWords(after,actor,2,false,4);
    const auto& word=after.dictionary.children.at(0).children.at(row).children.at(0).children;
    Require(original.at(12).word==0x20000004 && word.at(12).word==0x20000042 &&
            after.contact_count.children.at(0).word==before.contact_count.children.at(0).word+1,
            "Wrong saved opinion or repeat lesson contact count");
    std::cout<<"Visitor repeat actor "<<actor<<" row "<<row<<" from 601 mentions "<<mentions
             <<" words 2 visits 4 opinion 4/66 contacts 1 ASC "<<command<<std::endl;
    return 0;
}

int CheckGuestLessonMemo(const std::filesystem::path& game,const std::filesystem::path& input,bool replace,unsigned visits=2) {
    const unsigned words=visits==1?1u:2u;
    using namespace dokodemo::gameplay;
    const auto saved=DecodeTestSlot(ReadRetailSlot(input));
    const auto actor=saved->profile.ReadProfile().actor;
    const auto owners=RoomSaveOwners::FromActorGraph(saved->actor);
    CheckVisitorWords(owners,actor,words,replace,visits);
    if(words==1) CheckReportedGuest(owners);
    const auto day=owners.day_words.at(0).children.at(0).word&0x0fffffffu;
    ResumeDayRoom run(game,*saved,saved->profile.SavedAt());
    run.Start(day,day);
    const auto previous=run.room.activity_snapshot().serial;
    run.OpenSection(1,8);
    for(unsigned n=0;n<4;++n) run.Key(0x20);
    unsigned seen=0;
    const int count=int(words)+int(actor!=0);
    for(int i=0;i<count;++i) {
        if(i) run.Key(0x40);
        const auto memo=run.room.notebook_snapshot();
        Require(memo.list_ready && memo.tab==5 && memo.count==count && memo.row>=163 && memo.row<163+count,
                "Unrecognized entry or tab in the restored notebook");
        const auto text=actor && memo.row==163 ? std::string("\x82\xc8") :
            earned_stay::Spelling(memo.row-(actor?164:163));
        Require(memo.written==text && memo.reading==text,
                "Guest words were not restored on the same reading tab");
        seen|=1u<<(memo.row-163);
    }
    Require(seen==(1u<<count)-1,"Missing a visitor entry in the memo");
    run.CloseSection();
    run.Until([&]{
        const auto activity=run.room.activity_snapshot();
        return activity.serial>previous && activity.started_command.has_value();
    },"No new activity after the guest memo");
    const auto command=*run.room.activity_snapshot().started_command;
    run.Save();
    const auto fresh=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto after=RoomSaveOwners::FromActorGraph(fresh->actor);
    CheckVisitorWords(after,actor,words,replace,visits);
    if(words==1) CheckReportedGuest(after);
    Require(after.contact_count.children.at(0).word==owners.contact_count.children.at(0).word,
            "Reading the guest memo counted as another visit");
    std::cout<<(words==1?"Visitor readback actor ":"Visitor memo actor ")<<actor
             <<" row 601 saying "<<(actor?164:163)+unsigned(replace)
             <<" restored "<<words<<" tab 5 mask "<<seen<<" visits "<<visits<<" ASC "<<command<<std::endl;
    return 0;
}

int NextGuestTopic(ResumeDayRoom& run,const std::filesystem::path& game,
                   const dokodemo::gameplay::RoomSaveOwners& before,unsigned actor,unsigned old,
                   unsigned serial,unsigned visit) {
    using namespace dokodemo::gameplay;
    const auto& original=before.dictionary.children.at(0).children.at(601).children.at(0).children;
    CheckVisitorWords(before,actor,2,false,visit-1);
    // Same calendar and initializer as the two lessons. The guest picks
    // the topic. Match a line of each response after the relevant answer.
    constexpr unsigned reply[][2]={{0xc433,0xa88b},{0xcd78,0xcf65},{0xc165,0xc329},
                                    {0xd9b3,0xd9b3},{0xcd7a,0xb195}};
    const bool quiz=actor==3, retry=visit==4 && (actor==0 || actor==4);
    const std::string_view menus=quiz?"243222":retry?"24232222":"2424222";
    Require(visit==3 || visit==4,"Wrong follow-up visit");
    unsigned answers=0,updates=0,idle=0,navigation=0,lines=0,last=0;
    bool reacted=false,visible=false;
    run.Key(0x2000);
    for(unsigned tick=1;tick<=12000;++tick) {
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("Guest stopped at "+std::to_string(view.boundary_pc));
        Require(view.serial==serial && view.argument==2 && !view.word_entry_interactive,
                "Unexpected editor or guest command");
        for(const auto& event:run.room.departure_events())
            if(std::string_view(event.name)=="visitor-contact") {
                Require(answers==menus.size() && reacted && !updates,"Unexpected teacher contact");
                ++updates;
            }
        // The script clock runs while the banner slides into view. Test
        // the controller's waiting state and the visible prompt separately.
        if(updates && view.introduction_waiting) {
            ++idle;
            if(view.introduction_navigation && view.introduction_title && !view.message_pc) ++navigation;
        }
        if(last!=view.message_pc && view.message_revealed && !view.displayed_lines.empty()) {
            last=view.message_pc;
            if(last==reply[actor][visit-3]) {
                Require(!reacted && answers==menus.size()-3,"Unexpected automatic guest reply");
                reacted=true;
            }
            if(reacted && !updates) visible|=SpeechPanelDrawn(run);
            ++lines;
        }
        if(view.option_count) {
            Require(answers<menus.size() && view.option_count==unsigned(menus[answers]-'0'),
                    "Unexpected teacher choices");
            const auto choice=answers==1?1u:view.option_count;
            Require(!view.displayed_options.at(choice-1).empty(),"Missing guest choice text");
            for(unsigned n=1;n<choice;++n) run.Key(0x40);
            run.Key(0x2000);
            Require(run.room.conversation_snapshot().chosen_option==int(choice),"Visitor response refused");
            ++answers;
            continue;
        }
        if(view.completed) break;
        run.Step();
    }
    const auto closed=run.room.conversation_snapshot();
    std::cout<<"Visitor follow-up actor "<<actor<<" row 601 visit "<<visit<<" choices "<<menus
             <<" reply "<<std::hex<<reply[actor][visit-3]<<std::dec<<" visible "<<visible<<" lines "<<lines
             <<" updates "<<updates<<" idle "<<idle<<" prompt "<<navigation<<std::endl;
    Require(closed.completed && answers==menus.size() && visible && reacted && lines>=answers &&
            updates==1 && idle>3600 && navigation && !closed.introduction_title && !closed.introduction_navigation,
            "Visitor did not release control");
    run.Until([&]{
        const auto current=run.room.activity_snapshot();
        return current.serial>old && current.started_command.has_value();
    },"Room activity did not resume after the guest's question");
    const auto command=*run.room.activity_snapshot().started_command;
    run.Save();
    const auto fresh=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto after=RoomSaveOwners::FromActorGraph(fresh->actor);
    CheckVisitorWords(after,actor,2,false,visit);
    Require(after.contact_count.children.at(0).word==before.contact_count.children.at(0).word+1,
            "Automatic visitor question did not count as one contact");
    const auto& fields=after.dictionary.children.at(0).children.at(601).children.at(0).children;
    const unsigned added=quiz || retry?0u:((actor==1 || actor==2) && visit==3?32u:64u);
    Require(fields.at(29).word==(original.at(29).word|added),"Wrong follow-up topic on the visitor card");
    std::cout<<"Visitor follow-up save actor "<<actor<<" visit "<<visit<<" words 2 flags "
             <<(fields.at(29).word&0xffff)<<" ASC "<<command<<std::endl;
    return 0;
}

enum class GuestNotebookMode { read, select, repeat, exchange, comparison, keep, replace, automatic };

int CheckVisitorNotebook(VisitorProgram& script,const std::filesystem::path& game,const std::filesystem::path& input,GuestNotebookMode mode) {
    const bool select=mode!=GuestNotebookMode::read;
    const bool preset=mode==GuestNotebookMode::exchange;
    const bool comparison=mode==GuestNotebookMode::comparison;
    const bool lesson=mode==GuestNotebookMode::keep || mode==GuestNotebookMode::replace;
    const bool automatic=mode==GuestNotebookMode::automatic;
    const bool returning=preset || comparison || lesson || automatic || mode==GuestNotebookMode::repeat;
    using namespace dokodemo::gameplay;
    const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(input),RetailSaveProfile{});
    const auto actor=saved.profile.ReadProfile().actor;
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    unsigned repeat=0;
    if(returning) {
        const auto& guest=owners.dictionary.children.at(0).children.at(601).children.at(0).children;
        repeat=guest.at(20).word-0x20000000u+1;
        Require(select && repeat>=2 && repeat<=4,"Unexpected guest count");
    } else CheckVisitorCard(owners,VisitorAnswer::date);
    if(!select) CheckVisitorListOrder(game,saved.profile.ReadProfile(),owners);
    const auto day=owners.day_words.at(0).children.at(0).word&0x0fffffffu;
    auto clock=saved.profile.SavedAt();
    clock[1]=0;
    clock[2]=repeat?6+2*repeat:6;
    clock[3]=12;
    ResumeDayRoom run(game,saved,clock);
    if(preset || comparison || lesson) {
        run.keyboard=std::make_unique<TitleRenderer>();
        std::string error;
        if(!run.keyboard->LoadSoftkey(game/"assets/game/title",error)) throw std::runtime_error(error);
    }
    run.Start(day,day);
    script.Start(run.room,actor,lesson || automatic);
    const auto old=run.room.activity_snapshot().serial;
    const auto next=run.room.conversation_snapshot().serial+1;
    run.OpenMenu();
    for(unsigned n=0;n<3;++n) run.Key(0x40);
    Require(run.room.teaching_snapshot().menu_cursor==4,"Missing Friends command");
    run.Key(0x2000); run.Rest(30);
    run.Key(0x2000);
    unsigned prompt=0,open=0,feedback=0,resume=0,again=0,choices=0,mentions=0,last=0;
    constexpr unsigned cancel_pc[]{0xbc8d,0xc7e4,0xbbc0,0xc92f,0xc5ea};
    const std::string player(saved.profile.ReadProfile().player.text());
    for(unsigned tick=1;tick<=3600;++tick) {
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("Returning visitor stopped at "+std::to_string(view.boundary_pc));
        Require(view.serial==next && view.argument==2 && !view.word_entry_interactive,
                "Visitor picker lost the introduction or opened a new name");
        const auto card=run.room.notebook_snapshot();
        if(card.visible && card.list_ready && !open) {
            Require(choices==2 && card.resource==9 && !view.introduction_title && !view.introduction_navigation &&
                    card.count==1 && card.row==601 && card.written=="A" && card.reading=="A" && !card.detail,
                    "Saved visitor missing from list");
            open=tick;
            run.Key(0x20);
            const auto other=run.room.notebook_snapshot();
            Require(other.list_ready && other.tab==2 && other.row==601,"Wrong visitor after sorting");
            if(automatic) return NextGuestTopic(run,game,owners,actor,old,next,repeat);
            if(lesson) return CheckReturningLesson(run,game,owners,actor,old,next,mode==GuestNotebookMode::replace);
            if(preset) return CheckGuestTemplate(run,game,actor,old,next,repeat,owners);
            if(comparison) return CheckGuestComparison(run,game,actor,old,next,repeat,owners);
            if(select) return CheckReturningVisit(run,game,owners,actor,old,next,player,repeat);
            run.Key(0x4000);
            continue;
        }
        if(view.introduction_navigation && view.introduction_title && !view.message_pc) {
            if(!prompt) {
                prompt=tick;
                run.Step(0x2000);
                continue;
            }
            if(feedback && !resume) resume=tick;
            if(resume && !again && tick>resume+12) {
                again=tick;
                run.Step(0x2000);
                continue;
            }
        }
        if(view.message_revealed && view.message_pc!=last && !view.displayed_lines.empty()) {
            last=view.message_pc;
            if(last==cancel_pc[actor]) {
                Require(open && !feedback && !card.visible && view.introduction_title && SpeechPanelDrawn(run),
                        "Visitor cancellation did not return to the speaker");
                feedback=tick;
            }
            if(choices==3 && view.message.find(player)!=std::string::npos) ++mentions;
        }
        if(view.option_count) {
            Require(choices<3 && view.option_count==3,"Unexpected returning visitor menu");
            if(choices==0) Require(view.displayed_options.front()=="\x82\xb2\x8f\xd0\x89\xee \x8e\x6e\x82\xdf\x82\xe9",
                                  "Missing invitation");
            else Require(prompt && (choices==1 || again) &&
                         view.displayed_options.at(1)=="\x91\x4f\x82\xc9\x89\xef\x82\xc1\x82\xc4\x82\xe9\x90\x6c" &&
                         view.displayed_options.at(2).find(player)!=std::string::npos,"Wrong visitor options");
            for(unsigned n=0;n<choices;++n) run.Key(0x40);
            run.Key(0x2000);
            ++choices;
            Require(run.room.conversation_snapshot().chosen_option==int(choices),"Returning guest answer not accepted");
            continue;
        }
        if(view.completed) break;
        run.Step();
    }
    const auto closed=run.room.conversation_snapshot();
    Require(closed.completed && choices==3 && mentions==2 && !closed.introduction_title &&
            !closed.introduction_navigation && prompt && prompt<open && open<feedback &&
            feedback+60<resume && resume<again,"Cancellation did not resume the open invitation");
    run.Until([&]{
        const auto current=run.room.activity_snapshot();
        return current.serial>old && current.started_command.has_value();
    },"No new room activity after the visitor list");
    const auto command=*run.room.activity_snapshot().started_command;
    run.Save();
    const auto actual=DecodeRetailUtilityRequest(ReadRetailSlot(game/"savedata"/"UCJS10002000"),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(actual.actor);
    Require(after.contact_count.children.at(0).word==owners.contact_count.children.at(0).word &&
            EncodeKscSaveGraph(after.questions.children.at(0))==EncodeKscSaveGraph(owners.questions.children.at(0)),
            "Cancellation changed a question or contact count");
    for(unsigned i=600;i<700;++i)
        Require(EncodeKscSaveGraph(owners.dictionary.children.at(0).children.at(i).children.at(0))==
                EncodeKscSaveGraph(after.dictionary.children.at(0).children.at(i).children.at(0)),
                "Cancellation changed a visitor");
    std::cout<<"Sparse visitor list actor "<<actor<<" chose 699 cancelled -1 browsed 601"<<std::endl;
    std::cout<<"Visitor list actor "<<actor<<" row 601 tabs 2 opened "<<open<<" feedback "<<feedback
             <<" resumed "<<resume<<" player "<<again<<" unchanged cards 100 ASC "<<command<<std::endl;
    return 0;
}

int CheckGuestReply(VisitorProgram& script,const std::filesystem::path& game, const std::filesystem::path& input,unsigned comparison=0) {
    using namespace dokodemo::gameplay;
    const auto request=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(request);
    const auto actor=saved->profile.ReadProfile().actor;
    Require(actor>=0 && actor<=4 && comparison<=2,"Invalid visitor profile or reply");
    auto run=std::make_unique<ContinuousRoom>(game,*saved,saved->profile.SavedAt());
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    Require(run->keyboard->LoadSoftkey(game/"assets/game/title",error),"Missing SOFTKEY for guest follow-up");
    run->Start(1,1);
    run->Until([&]{return run->room.activity_snapshot().remaining_ticks>3;},"No activity after visit",6400);
    script.Start(run->room,actor);
    run->rng.ApplyInitializerTimeT32(20014,1,"Ordinary follow-up after the guest visit");
    const auto initial=RoomSaveOwners::FromActorGraph(saved->actor);
    const auto& guest=initial.dictionary.children.at(0).children.at(601).children.at(0).children;
    Require(guest.at(20).word==(comparison?0x20000003u:0x20000002u),"Wrong guest visit before reply");
    if(comparison) CheckComparisonCard(initial,0);
    else CheckTemplateCard(initial,1);
    std::vector<std::pair<unsigned,std::string>> lines;
    const auto first=run->Contact(false,false,{},&lines,comparison);
    constexpr unsigned gateway[]{0x10b3d,0x1168f,0x10a85,0x11902,0x114f3};
    constexpr unsigned prompt[]{0xb4c8,0xbfbb,0xb3f3,0xc12a,0xbde0};
    constexpr unsigned reply[]{0xb53b,0xc029,0xb463,0xc19e,0xbe56};
    constexpr unsigned compare_prompt[]{0xb70e,0xc21b,0xb649,0xc380,0xc03b};
    constexpr unsigned compare_reply[]{0xb762,0xc26e,0xb69c,0xc3dc,0xc092};
    const auto question=std::find_if(lines.begin(),lines.end(),[&](const auto& pair) {
        if(comparison) return pair.first==compare_prompt[actor] &&
            pair.second.find(ComparisonPrompt()+ComparisonLabel())==0;
        return pair.first==prompt[actor] && pair.second==GuestQuestion(actor==4);
    });
    const auto answer=std::find_if(question,lines.end(),[&](const auto& pair) {
        if(comparison) return pair.first==compare_reply[actor] &&
            pair.second.find(comparison==1?"A\x94\x68":"B\x94\x68")==0;
        return pair.first==reply[actor] && pair.second.find("\x16"+GuestAdjective()+"\x16\n")==0;
    });
    Require(first.topic==gateway[actor] && first.answers==3 && !first.editors &&
            lines.size()==11 && answer!=lines.end(),"Missing question or answer about the guest");
    run->Save();
    const auto fresh=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto owners=RoomSaveOwners::FromActorGraph(fresh->actor);
    const auto& card=owners.dictionary.children.at(0).children.at(601).children.at(0).children;
    if(comparison) CheckComparisonCard(owners,comparison);
    else CheckTemplateCard(owners,2);
    CheckTemplateNeighbors(initial,owners,comparison?1:0);
    Require(card.at(0).word==0x20000124 && card.at(20).word==guest[20].word,
            "Answer delivery changed the visit count");
    if(comparison)
        std::cout<<"Guest comparison reply actor "<<actor<<" row 601 visit 3 selected "<<comparison;
    else
        std::cout<<"Guest reply actor "<<actor<<" row 601 visit 2";
    std::cout<<" lines "<<lines.size()<<" answers "<<first.answers<<" confirmed 1 other rows 19 saved 1\n";
    return 0;
}

int CheckFrequentVisitor(VisitorProgram& script,const std::filesystem::path& game, const std::filesystem::path& input) {
    using namespace dokodemo::gameplay;
    const auto request=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(request);
    const auto actor=saved->profile.ReadProfile().actor;
    Require(actor>=0 && actor<=4,"Invalid visitor profile");
    auto run=std::make_unique<ContinuousRoom>(game,*saved,saved->profile.SavedAt());
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    Require(run->keyboard->LoadSoftkey(game/"assets/game/title",error),"Missing SOFTKEY for guest follow-up");
    run->Start(1,1);
    run->Until([&]{return run->room.activity_snapshot().remaining_ticks>3;},"No activity after visit",6400);
    script.Start(run->room,actor);
    run->rng.ApplyInitializerTimeT32(20014,1,"Ordinary follow-up after the fourth visit");
    const auto initial=RoomSaveOwners::FromActorGraph(saved->actor);

    const auto& guest=initial.dictionary.children.at(0).children.at(601).children.at(0).children;
    Require(guest.at(0).word==0x20000524 && guest.at(20).word==0x20000004,"Fourth guest missing");
    std::vector<std::pair<unsigned,std::string>> lines;
    const auto first=run->Contact(false,false,{},&lines);
    constexpr unsigned gateway[]{0x10b3d,0x1168f,0x10a85,0x11902,0x114f3};
    constexpr unsigned messages[]{11,11,10,12,11};
    constexpr unsigned prompts[]{0xf830,0x10382,0xf778,0xb815,0xb4f1};
    const auto prompt=std::find_if(lines.begin(),lines.end(),[&](const auto& pair){
        return pair.first==prompts[actor];
    });
    Require(first.topic==gateway[actor] && first.answers==3 && !first.editors && lines.size()==messages[actor] &&
            lines[3].second.find(guest[1].text)!=std::string::npos && prompt!=lines.end(),
            "Missing saved guest or new question after the fourth visit");
    run->Save();
    const auto fresh=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto owners=RoomSaveOwners::FromActorGraph(fresh->actor);
    const auto& card=owners.dictionary.children.at(0).children.at(601).children.at(0).children;
    const auto& rows=owners.questions.children.at(0).children;
    const auto& answer=rows.at(0).children.at(0).children;
    const bool preference=actor<3;
    const unsigned category=preference?0x80000:0x10000;
    auto displayed=prompt->second;
    if(preference) {
        Require(displayed.size()>=2 && displayed.front()=='\x16' && displayed.back()=='\x16',
                "Missing question emphasis");
        displayed=displayed.substr(1,displayed.size()-2);
    } else displayed.erase(std::remove(displayed.begin(),displayed.end(),'\x16'),displayed.end());
    Require(card.at(0).word==(guest[0].word&~0x400u) && card[20].word==guest[20].word &&
            answer.size()==7 && answer[0].word==(0x20000012u|category) && answer[1].word==0x20000259 &&
            answer[2].word==(guest[5].word|0x10000000) && answer[3].text==displayed &&
            answer[4].text==(preference?"\x82\xe6\x82\xeb\x82\xb1\x82\xf1\x82\xc5":"\x8b\xad\x82\xa2") &&
            !answer[5].word && !answer[6].word,"The new question and recorded reply do not match");
    Require(rows.size()==20,"Missing guest questions");
    for(unsigned i=1;i<rows.size();++i)
        Require(EncodeKscSaveGraph(rows[i].children.at(0))==
                EncodeKscSaveGraph(initial.questions.children[0].children[i].children.at(0)),
                "Follow-up changed an unrelated question");
    std::cout<<"Frequent guest actor "<<actor<<" row 601 visits 4 category "<<category
             <<" lines "<<lines.size()<<" replies "<<first.answers<<" saved 1 other rows 19\n";
    return 0;
}

int CheckGuestFollowUp(VisitorProgram& script,const std::filesystem::path& game, const std::filesystem::path& input) {
    using namespace dokodemo::gameplay;
    const auto request=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(request);
    const auto actor=saved->profile.ReadProfile().actor;
    Require(actor>=0 && actor<=4,"Invalid visitor profile");
    auto run=std::make_unique<ContinuousRoom>(game,*saved,saved->profile.SavedAt());
    run->keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    Require(run->keyboard->LoadSoftkey(game/"assets/game/title",error),"Missing SOFTKEY for guest follow-up");
    run->Start(1,1);
    run->Until([&]{return run->room.activity_snapshot().remaining_ticks>3;},"No activity after visit",6400);
    script.Start(run->room,actor);
    run->rng.ApplyInitializerTimeT32(20014,1,"Ordinary follow-up after the first visit");
    const auto initial=RoomSaveOwners::FromActorGraph(saved->actor);
    CheckAutomaticQuestion(initial,actor,std::string(saved->profile.ReadProfile().player.text()),true);
    const auto& answer=initial.questions.children.at(0).children.at(0).children.at(0).children;
    const auto& guest=initial.dictionary.children.at(0).children.at(601).children.at(0).children;
    std::vector<std::pair<unsigned,std::string>> lines;
    const auto first=run->Contact(false,false,{},&lines);
    constexpr unsigned gateway[]{0x10b3d,0x1168f,0x10a85,0x11902,0x114f3};
    constexpr unsigned prompts[]{0xb837,0xc35c,0xb76c,0xc4bf,0xc16b};
    constexpr unsigned replies[]{0xb853,0xc37c,0xb788,0xc4db,0xc18b};
    Require(first.topic==gateway[actor] && first.answers==4 && !first.editors && lines.size()==17 &&
            lines[3].second.find(guest[1].text)!=std::string::npos &&
            lines[12].first==prompts[actor] && lines[12].second.find(answer[3].text)!=std::string::npos &&
            lines[13].first==replies[actor] && lines[13].second.find(answer[4].text)!=std::string::npos,
            "The guest report did not display the saved name, question and answer in order");
    // A second eligible draw must progress past the consumed question. The
    // normal controller may open a word editor in the next conversation.
    run->rng.ApplyInitializerTimeT32(20014,1,"Ordinary follow-up after the first visit");
    const auto second=run->Contact();
    Require(second.topic!=first.topic,"The guest report repeated without another visit");
    run->Save();
    const auto fresh=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto owners=RoomSaveOwners::FromActorGraph(fresh->actor);
    const auto& card=owners.dictionary.children.at(0).children.at(601).children.at(0).children;
    const auto& cleared=owners.questions.children.at(0).children.at(0).children.at(0).children;
    Require(card.size()==30 && card[0].word==(guest[0].word&~0xc00u) &&
            card[1].text==guest[1].text && card[2].text==guest[2].text &&
            card[4].word==guest[4].word+(actor==0 || actor==4 ? 2 : 1) &&
            card[12].word==0x20000084 && card[13].text==guest[1].text &&
            card[20].word==guest[20].word && card[29].word==guest[29].word &&
            cleared.size()==7 && std::all_of(cleared.begin(),cleared.end(),[](const auto& cell){
                return !cell.word && cell.text.empty() && cell.children.empty();
            }),"The guest card or spent question did not survive the next System save");
    std::cout<<"Guest report actor "<<actor<<" row 601 flags 3364 to 292 messages "<<lines.size()
             <<" answers "<<first.answers<<" cleared "<<cleared.size()<<" contacts 2 save 1\n";
    Require(ReadRetailSlot(input)==request,"The guest profile changed");
    return 0;
}
