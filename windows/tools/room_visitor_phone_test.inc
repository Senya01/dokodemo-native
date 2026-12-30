namespace visitor_phone {
using namespace dokodemo::gameplay;
constexpr char subject[]="\x93\x64\x98\x62\x94\xd4\x8d\x86";
constexpr char number[]="050-2580";
constexpr char draft[]="52",corrected[]="80";
constexpr char refusal[]="\x83\x71\x83\x7e\x83\x63\x85\x40";
enum class Phase { empty, pending, answered };

std::string_view ExpectedAnswer(VisitorAnswer reply) {
    switch(reply) {
    case VisitorAnswer::phone: return number;
    case VisitorAnswer::phone_private: return refusal;
    case VisitorAnswer::phone_revise: return corrected;
    case VisitorAnswer::phone_cancel:
    case VisitorAnswer::phone_withdraw: return "";
    default: throw std::invalid_argument("Expected a phone question");
    }
}

// ROBO 112BC requests 0x80A. On the first visit 1084E copies the
// pending row for the next new guest and F84A records the actual answer.
void CheckRows(const RoomSaveOwners& state,Phase phase,std::string_view answer={}) {
    const auto& rows=state.questions.children.at(0).children;
    const bool answered=phase==Phase::answered;
    const auto midnight=state.day_words[1].children.at(0).word;
    Require(rows.size()==20 && (midnight>>28)==3,"Missing phone question table or day");
    for(unsigned i=0;i<rows.size();++i) {
        const auto& cells=rows[i].children.at(0).children;
        Require(cells.size()==7,"Wrong phone question width");
        std::array<unsigned,7> words{};
        std::array<std::string_view,7> text{};
        if(answered && i==0) {
            words={0x20200814,0x20000259,midnight+724,0x60000000,0x60000000,0,0};
            text[3]=subject;
            text[4]=answer;
        } else if((phase==Phase::pending && !i) || (answered && i==1)) {
            words[0]=0x2020080a;
            words[2]=midnight+(answered?724:720);
        }
        for(unsigned j=0;j<cells.size();++j)
            if(cells[j].word!=words[j] || cells[j].text!=text[j] || !cells[j].children.empty())
                throw std::runtime_error("Wrong phone question row "+std::to_string(i)+" field "+std::to_string(j));
    }
}

int Prepare(const std::filesystem::path& game,const std::filesystem::path& input) {
    const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(input),RetailSaveProfile{});
    const auto actor=saved.profile.ReadProfile().actor;
    const auto before=RoomSaveOwners::FromActorGraph(saved.actor);
    CheckRows(before,Phase::empty);
    Require(actor<5 && !before.dictionary.children.at(0).children.at(601).children.at(0).children.at(0).word,
            "Expected an available first guest card");
    const auto day=before.day_words[0].children.at(0).word&0x0fffffffu;
    auto clock=saved.profile.SavedAt();
    clock[1]=clock[2]=0;
    clock[3]=12;
    ResumeDayRoom run(game,saved,clock);
    run.Start(day,day);
    const auto activity=run.room.activity_snapshot().serial;
    const auto serial=run.room.conversation_snapshot().serial+1;
    run.OpenMenu();
    for(unsigned n=0;n<3;++n) run.Key(0x40);
    Require(run.room.teaching_snapshot().menu_cursor==4,"Missing Friends menu");
    run.Key(0x2000); run.Rest(30);
    run.Key(0x2000);
    // Prepare a question, first-time guest, telephone number, exit.
    constexpr unsigned counts[]{3,2,5,3},cursors[]{1,0,2,2};
    constexpr auto offer="\x82\xb2\x8f\xd0\x89\xee \x8e\x6e\x82\xdf\x82\xe9";
    constexpr auto recipient="\x8f\x89\x82\xdf\x82\xc4\x82\xcc\x90\x6c\x82\xd6";
    unsigned choices=0;
    bool visible=false,complete=false;
    for(unsigned tick=0;tick<6000;++tick) {
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("Phone preparation stopped at "+std::to_string(view.boundary_pc));
        Require(view.serial==serial && view.argument==2 && !view.word_entry_interactive,
                "Lost introduction during phone preparation");
        if(view.message_revealed && !view.displayed_lines.empty()) visible|=SpeechPanelDrawn(run);
        if(view.option_count) {
            Require(choices<std::size(counts) && view.option_count==counts[choices] &&
                    view.displayed_options.at(choices==2?2:0)==(choices==2?subject:choices==1?recipient:offer),
                    "Wrong phone preparation menu");
            const auto cursor=cursors[choices++];
            for(unsigned n=0;n<cursor;++n) run.Key(0x40);
            run.Key(0x2000);
            Require(run.room.conversation_snapshot().chosen_option==int(cursor)+1,"Phone menu choice was ignored");
            continue;
        }
        if(view.completed) { complete=true; break; }
        run.Step();
    }
    Require(complete && visible && choices==std::size(counts),"Phone preparation did not finish");
    run.Until([&]{
        const auto current=run.room.activity_snapshot();
        return current.serial>activity && current.started_command.has_value();
    },"Activity did not resume after phone preparation");
    run.Save();
    const auto saved_again=DecodeRetailUtilityRequest(ReadRetailSlot(game/"savedata"/"UCJS10002000"),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(saved_again.actor);
    CheckRows(after,Phase::pending);
    Require(saved_again.profile.ReadProfile().actor==actor &&
            before.contact_count.children.at(0).word==after.contact_count.children.at(0).word &&
            EncodeKscSaveGraph(before.inventory.children.at(0))==EncodeKscSaveGraph(after.inventory.children.at(0)),
            "Phone preparation changed the companion, contact count or inventory");
    for(unsigned i=600;i<700;++i)
        Require(EncodeKscSaveGraph(before.dictionary.children.at(0).children.at(i).children.at(0))==
                EncodeKscSaveGraph(after.dictionary.children.at(0).children.at(i).children.at(0)),
                "Preparing a phone question changed a card");
    std::cout<<"Phone request actor "<<actor<<" choices "<<choices<<" fields 140 unchanged cards 100\n";
    return 0;
}

// Prompt, read-back and refusal message sites in each original script.
// The three post-confirmation responses are random, so accept any one.
struct Sites { unsigned prompt,review,refused,replies[3]; };
constexpr Sites sites[]{
    {0xc122,0xc16d,0xc146,{0xc194,0xc1d3,0xc216}},
    {0xcc36,0xcc87,0xcc61,{0xccb7,0xccf0,0xcd34}},
    {0xc026,0xc075,0xc04d,{0xc09c,0xc0da,0xc11a}},
    {0xcd81,0xcdce,0xcdad,{0xcdf6,0xce33,0xce76}},
    {0xca5e,0xcaaa,0xca85,{0xcad4,0xcb0f,0xcb54}}
};

struct Dialogue {
    VisitorAnswer answer;
    unsigned prompts=0,editors=0,reviews=0,refusals=0,replies=0;

    std::string_view Entry() const {
        if(answer==VisitorAnswer::phone) return number;
        return editors==1?draft:corrected;
    }

    void EnterNumber(ResumeDayRoom& run,unsigned choices) {
        Require(prompts==1 && answer!=VisitorAnswer::phone_private &&
                (!editors || (editors==1 && answer==VisitorAnswer::phone_revise)) &&
                reviews==editors && choices==5+reviews && run.room.EditingVisitorPhone() &&
                run.room.teaching_snapshot().written.empty(),
                "Missing phone prompt, unexpected retry or uncleared phone editor");
        ++editors;
        const auto tap=[&](unsigned button){ run.Step(); run.Step(button); run.Rest(4); };
        // Type 3 starts on 5. Each Circle commits one character immediately,
        // including a leading zero and the bottom-left hyphen.
        unsigned written=0;
        const auto commit=[&]{
            tap(0x2000);
            const auto keyboard=run.room.teaching_snapshot();
            Require(run.room.conversation_snapshot().word_entry_interactive &&
                    !keyboard.picking && !keyboard.choosing_candidate && keyboard.composition.empty() &&
                    keyboard.written==Entry().substr(0,++written),
                    "Expected direct entry on the type 3 keypad");
        };
        if(answer==VisitorAnswer::phone) {
            tap(0x40); tap(0x40); commit();
            tap(0x10); tap(0x10); commit();
            tap(0x40); tap(0x40); commit();
            tap(0x80); commit();
            tap(0x20); tap(0x10); tap(0x10); tap(0x10); commit();
            tap(0x40); commit();
            tap(0x40); commit();
            tap(0x40); commit();
        } else if(editors==1) {
            commit(); tap(0x10); commit();
        } else {
            // On the second review attempt, correct a typed draft, then
            // finish with the same on-screen key and ordinary confirmation.
            Require(!run.room.BackspaceVisitorPhone() && !run.room.CommitVisitorPhone("X") &&
                    run.room.CommitVisitorPhone("5") && run.room.CommitVisitorPhone("-"),
                    "Visitor keypad ignored valid typing or admitted a letter");
            tap(0x40);
            Require(run.room.teaching_snapshot().written=="5-" &&
                    run.room.BackspaceVisitorPhone() && run.room.BackspaceVisitorPhone() &&
                    run.room.CommitVisitorPhone(Entry().substr(0,1)),
                    "Backspace did not edit the displayed visitor draft");
            run.Rest(6); // Same six updates as the first Circle tap.
            written=1;
            Require(run.room.teaching_snapshot().written==Entry().substr(0,written),
                    "Typed correction did not reach the active keypad");
            tap(0x40); commit();
        }
        Require(written==Entry().size(),"Incomplete phone entry");
        tap(0x8000); // Bottom right, OK.
        if(answer==VisitorAnswer::phone_cancel) {
            tap(0x80); tap(0x80); // Bottom left, cancel a nonempty draft.
        }
        tap(0x2000);
        Require(!run.room.conversation_snapshot().word_entry_interactive &&
                !run.room.EditingVisitorPhone() && !run.room.CommitVisitorPhone("0") &&
                !run.room.BackspaceVisitorPhone(),"Closed phone editor still accepted input");
    }

    void Observe(unsigned actor,const RoomConversationSnapshot& view,unsigned choices) {
        Require(actor<std::size(sites),"Unknown companion in phone dialogue");
        const auto& source=sites[actor];
        if(view.message_pc==source.prompt) {
            Require(choices==4 && view.message.find(subject)!=std::string::npos,"Wrong phone question");
            ++prompts;
        } else if(view.message_pc==source.review) {
            Require(editors==reviews+1 && choices==5+reviews &&
                    view.message.find(Entry())!=std::string::npos,
                    "Phone confirmation did not show the entered number");
            ++reviews;
        } else if(view.message_pc==source.refused) {
            Require(choices==5 && !editors,"Phone refusal entered the editor");
            ++refusals;
        } else if(std::find(std::begin(source.replies),std::end(source.replies),view.message_pc)!=std::end(source.replies)) {
            Require(choices==5+reviews && editors,"Unexpected acknowledgement after phone entry");
            ++replies;
        }
    }

    void Check(unsigned actor,std::string_view mode) const {
        const bool privacy=answer==VisitorAnswer::phone_private;
        const bool revise=answer==VisitorAnswer::phone_revise;
        const bool cancel=answer==VisitorAnswer::phone_cancel;
        Require(prompts==1 && editors==(privacy?0u:revise?2u:1u) && reviews==(cancel?0u:editors) &&
                replies==unsigned(!privacy) && refusals==unsigned(privacy),"Incomplete phone exchange");
        std::cout<<"Phone visit actor "<<actor<<" reply "<<mode
                 <<" row 601 mask 2 editors "<<editors<<" reviews "<<reviews
                 <<" refusals "<<refusals<<" fields 140";
        if(revise || cancel || answer==VisitorAnswer::phone_withdraw)
            std::cout<<" acknowledgements "<<replies<<" saved "<<(revise?"corrected":"empty-string");
        std::cout<<'\n';
    }
};
} // namespace visitor_phone
