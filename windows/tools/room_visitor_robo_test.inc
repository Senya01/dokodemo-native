// Load a real first visit. Run the guest report and then the same fallback
// draw with the number shared or withheld. The only test inputs are controls,
// the saved clock and the initial room RNG state for each contact.
namespace visitor_robo {
using namespace dokodemo;
using namespace dokodemo::gameplay;
using Answers=std::vector<unsigned>;
void Check(bool ok,const char* why) { Require(ok,why); }

// Use the same independent RRI9 reader, text expander, label checks and
// message trace as the component tests. Never call their card fixtures.
#include "room_talk_branches_test.inc"
#include "room_talk_situations_test.inc"

const auto& Guest(const RoomSaveOwners& state) {
    return state.dictionary.children.at(0).children.at(601).children.at(0).children;
}

void CheckEligibility(const std::filesystem::path& game,const AcceptedProfile& profile,
                      const RoomSaveOwners& state,bool shared) {
    RoomVocabulary words;
    std::string error;
    if(!words.Load(game/"assets/game/post-profile",profile,error)) throw std::runtime_error(error);
    words.RestoreSaveTables(state.dictionary,state.questions);
    words.BeginConversation(); // 67904, on an independent read of the slot.
    Require(words.PredicateGroup(0x7d08,0)==std::vector<int>{0,6,4,11,7,2,0,8,0x300,25,1,0,12,8,6} &&
            words.CountMatches(0x7d08)==unsigned(shared) && words.MatchesPredicate(601,0x7d08)==shared,
            "ROBO phone predicate disagrees with the saved guest");
}

void CheckHistory(const RoomSaveOwners& state,unsigned count) {
    const auto& history=state.fallback_history.children.at(0);
    Require(history.children.size()==100 && history.word==(0x90000064u|(count<<14)),
            "Unexpected ROBO fallback history cursor");
    for(unsigned i=0;i<history.children.size();++i)
        Require(history.children[i].word==(i>=count?0u:i?0x7003a142u:0x70035023u),
                "ROBO fallback history lost the selected procedure or recorded another retry");
}

void Report(ContinuousRoom& run,const RoomSaveOwners& state) {
    // 1168F -> B829 -> 11568 -> EAE6. E6CA uses the saved question and
    // answer for C35C/C37C before B01E clears the reported question.
    run.rng.ApplyInitializerTimeT32(20014,1,"ROBO first visitor report");
    std::vector<std::pair<unsigned,std::string>> lines;
    const auto report=run.Contact(false,false,{},&lines);
    const auto& question=state.questions.children.at(0).children.at(0).children.at(0).children;
    const auto prompt=std::find_if(lines.begin(),lines.end(),[](const auto& item){return item.first==0xc35c;});
    Require(report.topic==0x1168f && report.answers==4 && !report.editors && prompt!=lines.end() &&
            prompt->second.find(question.at(3).text)!=std::string::npos && std::next(prompt)!=lines.end() &&
            std::next(prompt)->first==0xc37c && std::next(prompt)->second.find(question.at(4).text)!=std::string::npos,
            "ROBO did not report the saved phone reply");
}

void Call(ContinuousRoom& run,const vm_situations::Source& source,bool shared,const AcceptedProfile& profile) {
    // No minute elapsed since the report. The first-contact, day and
    // alternative rolls are 63, 97 and 72. F6 then draws rank 273 of 512.
    // On the 3503E refusal, the next F6 draw is rank 239 of 511.
    run.rng.ApplyInitializerTimeT32(3255202,1,"ROBO ordinary conversation after the guest report");
    const auto activity=run.room.activity_snapshot().serial;
    const auto next=run.room.conversation_snapshot().serial+1;
    run.Step();
    run.Step(0x2000);
    vm_situations::Trace trace;
    unsigned action=0,last=0;
    bool complete=false,shown=false,number_shown=false,answered=false;
    Answers route;
    for(unsigned tick=0;tick<12000;++tick) {
        run.Step();
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("ROBO phone boundary "+std::to_string(view.boundary_pc));
        if(view.serial<next) continue;
        Require(view.serial==next && !view.argument && !view.word_entry_interactive,
                "ROBO phone contact changed owner or opened an editor");
        if(view.topic_pc && view.topic_pc!=0x5bdb8)
            throw std::runtime_error("Unexpected ROBO phone dispatcher "+std::to_string(view.topic_pc));
        if(view.dialogue_motion) action=*view.dialogue_motion;
        if(!shared)
            Require(view.message.find(visitor_phone::number)==std::string::npos &&
                    std::none_of(view.word_operands.begin(),view.word_operands.end(),[](const auto& item) {
                        return item.row==601 && item.field==25;
                    }),"ROBO exposed a withheld phone number");
        if(view.indirect_topic) {
            Require(view.topic_pc==0x5bdb8 && view.indirect_topic==(shared?0x35023u:0x3a142u),
                    "ROBO selected an unexpected phone procedure");
            if(view.message_pc && last!=view.message_pc) {
                last=view.message_pc;
                route.push_back(last);
                trace.messages.emplace(last,vm_situations::Trace::Line{
                    action,view.indirect_topic,view.message,view.word_operands});
            }
            if(view.message_revealed && !view.displayed_lines.empty()) {
                shown|=SpeechPanelDrawn(run);
                if(last==0x350de) {
                    std::string text;
                    for(const auto& line:view.displayed_lines) text+=line;
                    number_shown|=text.find(visitor_phone::number)!=std::string::npos;
                }
            }
        }
        if(view.completed) {
            Require(!view.running && view.topic_pc==0x5bdb8,"ROBO did not finish its ordinary contact");
            complete=true;
            break;
        }
        if(!view.option_count) answered=false;
        else if(!answered) {
            Require(shared && view.option_count==2 && trace.labels.size()<2,"Unexpected ROBO phone question");
            trace.questions.push_back(last);
            trace.labels.push_back(view.displayed_options);
            answered=true;
            run.Step(0x2000);
            Require(run.room.conversation_snapshot().chosen_option==1,"ROBO phone answer was ignored");
        }
    }
    Require(complete && shown && number_shown==shared && trace.labels.size()==(shared?2u:0u),
            "Incomplete ROBO phone dialogue or missing visible reply");
    // The shared T48 at 29F5 is still visible as the indirect topic
    // becomes current. Count it once before the selected procedure.
    Require(!route.empty() && route.front()==0x29f5 && trace.messages.at(0x29f5).action==60,
            "Missing lead-in at the ordinary dispatcher");
    if(shared) {
        constexpr unsigned topic=0x35023;
        const vm_situations::Strings locals{"","A","",visitor_phone::number,"",std::string(profile.player.text())};
        Require(route==Answers{0x29f5,0x3507e,0x350c0,0x350d5,0x350de,0x3521e},"Wrong ROBO midday reply order");
        trace.Expect(source,0x3507e,41,topic,locals);
        trace.Question(source,0,0x3507e,0x9813,0xc910);
        trace.Expect(source,0x350c0,40,topic);
        trace.Expect(source,0x350d5,40,topic);
        trace.Expect(source,0x350de,40,topic,locals);
        Require(trace.messages.at(0x350de).words==std::vector<RoomMessageWord>{
                {601,25,1,std::size(visitor_phone::number)-1,0x350e0,3}},
                "ROBO did not read the number from the restored guest");
        trace.Question(source,1,0x350de,0xb431,0xcaf9);
        trace.Expect(source,0x3521e,58,topic);
    } else {
        Require(route==Answers{0x29f5,0x3a1b0,0x3a1f7,0x3a21e,0x3a247,0x3a271,0x3a29c},
                "Wrong ROBO alternate reply order");
        trace.Expect(source,0x3a21e,39,0x3a142,{source.pool.at(0xcf02)});
    }
    run.Until([&]{
        const auto current=run.room.activity_snapshot();
        return current.serial>activity && current.started_command.has_value() && current.remaining_ticks>3;
    },"ROBO did not resume room activity after the phone contact",6400);
}

void CheckReturned(const RoomSaveOwners& state,bool shared) {
    const auto& guest=Guest(state);
    const auto minute=state.day_words[1].children.at(0).word+724;
    Require(guest.size()==30 && guest[0].word==0x20000124 && guest[1].text=="A" && guest[2].text=="A" &&
            guest[4].word==0x20000001u+unsigned(shared) && guest[6].word==minute && !(guest[11].word&2) &&
            guest[12].word==0x20000084 && guest[13].text=="A" && guest[20].word==0x20000001 &&
            guest[25].word==(shared?0x60000000u:0u) && guest[25].text==(shared?visitor_phone::number:"") &&
            guest[29].word==0x20000002,"Wrong guest, number or word use after the ROBO phone contact");
    const auto& row=state.questions.children.at(0).children.at(0).children.at(0).children;
    Require(row.size()==7 && std::all_of(row.begin(),row.end(),[](const auto& cell){
        return !cell.word && cell.text.empty() && cell.children.empty();
    }),"Reported ROBO phone question remained pending");
    CheckHistory(state,shared?1:2);
}

int Verify(const std::filesystem::path& game,const std::filesystem::path& input,std::string_view reply,bool cold) {
    const auto response=VisitorReply(reply);
    Require(IsPhoneQuestion(response),"Expected a phone visit");
    const bool shared=response==VisitorAnswer::phone;
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    const auto profile=saved->profile.ReadProfile();
    const auto time=saved->profile.SavedAt();
    Require(profile.actor==1 && profile.nickname.text()=="ROBO" && profile.player.text()=="AKI" &&
            time[2]==4 && time[3]==12 && time[4]==18 && time[5]==11 && time[6]==2026,
            "Expected the controlled ROBO phone session");
    const auto before=RoomSaveOwners::FromActorGraph(saved->actor);
    if(cold) CheckReturned(before,shared);
    else {
        CheckVisitorCard(before,response);
        CheckHistory(before,0);
    }
    CheckEligibility(game,profile,before,shared);
    auto run=std::make_unique<ContinuousRoom>(game,*saved,time);
    run->Start(1,1);
    run->Until([&]{return run->room.activity_snapshot().remaining_ticks>3;},"No activity after ROBO reload",6400);
    if(!cold) {
        Report(*run,before);
        const vm_situations::Source source(game/"assets/game/post-profile",1);
        Call(*run,source,shared,profile);
    }
    run->Save();
    const auto updated=DecodeTestSlot(ReadRetailSlot(game/"savedata"/"UCJS10002000"));
    const auto after=RoomSaveOwners::FromActorGraph(updated->actor);
    Require(updated->profile.ReadProfile().actor==1 &&
            updated->profile.ReadProfile().phone.text()==profile.phone.text() &&
            after.contact_count.children.at(0).word==before.contact_count.children.at(0).word+(cold?0u:2u),
            "Wrong actor, player phone or contact count after the ROBO save");
    CheckReturned(after,shared);
    CheckEligibility(game,profile,after,shared);
    for(unsigned i=cold?0u:1u;i<20;++i)
        Require(EncodeKscSaveGraph(after.questions.children.at(0).children.at(i).children.at(0))==
                EncodeKscSaveGraph(before.questions.children.at(0).children.at(i).children.at(0)),
                "ROBO changed an unrelated question");
    for(unsigned i=600;i<700;++i)
        if(cold || i!=601)
            Require(EncodeKscSaveGraph(after.dictionary.children.at(0).children.at(i).children.at(0))==
                    EncodeKscSaveGraph(before.dictionary.children.at(0).children.at(i).children.at(0)),
                    "ROBO changed a different guest or lost a restored card");
    Require(ReadRetailSlot(input)==original,"The ROBO donor slot changed");
    if(cold) {
        std::cout<<"Robo visitor reload reply "<<reply<<" cards 100 questions 20 contacts 0 save 1\n";
    } else {
        std::cout<<"Robo visitor reply "<<reply<<" row 601 eligible "<<unsigned(shared)
                 <<" report 1168f dispatcher 5bdb8 topic 35023 message "<<(shared?"350de":"3a21e")
                 <<" answers "<<(shared?2:0)<<" attempts "<<(shared?1:2)<<" usage "<<(shared?2:1)
                 <<" contacts 2 save 1\n";
    }
    return 0;
}
} // namespace visitor_robo
