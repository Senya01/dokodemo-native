// Included by room_meeting_test.inc. Every phase starts with a disk slot.
namespace card_mail {
using namespace dokodemo::gameplay;

void SetTime(ResumeDayRoom::Calendar& clock,unsigned side,unsigned stage) {
    // A different minute per player and stage catches copying a peer's BI9.
    clock[1]=0;
    clock[2]=3*stage+side;
    clock[3]=12;
}

void CheckInventory(const RoomSaveOwners& before,const RoomSaveOwners& after) {
    // The comparison report at DAD2 can legitimately pick a learned word
    // through 2B74/CT28F4 and advance its usage count and timestamp.
    Require(EncodeKscSaveGraph(before.inventory.children.at(0))==
            EncodeKscSaveGraph(after.inventory.children.at(0)),"Mail changed the inventory");
}

void CheckRows(const RoomSaveOwners& state,const ResumeDayRoom::Calendar& clock,unsigned side,unsigned stage) {
    Require((side==1 || side==2) && stage<=3,"Invalid mail checkpoint");
    const auto& rows=state.questions.children.at(0).children;
    Require(rows.size()==20,"Wrong mail table capacity");
    const auto minute=dokodemo::recovered::CalendarScalar7C660(dokodemo::recovered::CalendarRecord689B8(
        {int(clock[6]),int(clock[5]),int(clock[4]),int(clock[3]),int(clock[2])}));
    if(stage) Require(clock[3]==12 && clock[2]==3*stage+side,"Saved mail clock differs");
    // A59E allocates the incoming question while the first row is still
    // reserved for the outgoing one. A540 clears sent and reported rows.
    for(unsigned i=0;i<rows.size();++i) {
        const auto& fields=rows[i].children.at(0).children;
        Require(fields.size()==7,"Wrong mail row width");
        std::array<unsigned,7> tags{};
        std::array<std::string,7> text{};
        if((stage==1 && i==0) || (stage==2 && i==1)) {
            const bool answered=stage==2, comparison=side==(answered?1u:2u);
            tags[0]=(comparison?0x20200202u:0x20200102u)|(answered?0x10u:0u);
            tags[1]=0x20000259u; // Absolute card row 601.
            tags[2]=0x30000000u|minute;
            text[3]="A";
            if(comparison) text[4]="B";
            text[5]=comparison?ComparisonLabel():GuestAdjective();
            if(answered) text[6]=comparison?"A":GuestAdjective();
        }
        for(unsigned j=0;j<fields.size();++j) {
            const auto tag=text[j].empty()?tags[j]:0x60000000u;
            if(fields[j].word!=tag || fields[j].text!=text[j] || !fields[j].children.empty())
                throw std::runtime_error("Wrong mail field at stage "+std::to_string(stage)+
                    " row "+std::to_string(i)+" column "+std::to_string(j));
        }
    }
}

int Prepare(const std::filesystem::path& install,unsigned side) {
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto before=ReadRetailSlot(slot);
    const auto saved=DecodeRetailUtilityRequest(before,RetailSaveProfile{});
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    auto clock=saved.profile.SavedAt();
    CheckRows(owners,clock,side,0);
    const bool comparison=side==2;
    const auto peer=comparison?"HANA":"SORA";
    const auto& card=owners.dictionary.children.at(0).children.at(601).children.at(0).children;
    Require(saved.profile.ReadProfile().actor==0 && card.at(1).text==peer && card.at(20).word==0x20000001,
            "Expected one completed Toro registration before preparing mail");
    SetTime(clock,side,1);
    ResumeDayRoom run(install,saved,clock);
    run.keyboard=std::make_unique<TitleRenderer>();
    std::string error;
    if(!run.keyboard->LoadSoftkey(install/"assets/game/title",error)) throw std::runtime_error(error);
    const int day=int(owners.day_words[0].children.at(0).word&0x0fffffffu);
    run.Start(day,day);
    const auto activity=run.room.activity_snapshot().serial;
    const auto serial=run.room.conversation_snapshot().serial+1;
    run.OpenMenu();
    for(unsigned i=0;i<3;++i) run.Key(0x40);
    Require(run.room.teaching_snapshot().menu_cursor==4,"Mail lost the friends menu");
    run.Key(0x2000); run.Rest(30); run.Key(0x2000);
    struct Choice { unsigned count,number; };
    constexpr Choice preset[]{{3,2},{3,2},{6,5},{3,2},{3,3},{7,1},{4,2},{3,1},{6,1},{3,3}};
    constexpr Choice pair[]{{3,2},{3,2},{6,6},{4,2},{4,3},{4,4},{6,1},{5,2},{3,1},{6,1},{3,3}};
    const auto count=comparison?std::size(pair):std::size(preset);
    bool picked=false,addressed=false,preview=false,acknowledged=false,complete=false;
    unsigned asks=0,editors=0,last=0;
    for(unsigned tick=0;tick<6500;++tick) {
        const auto view=run.room.conversation_snapshot();
        if(view.boundary_pc) throw std::runtime_error("Preparing mail stopped at "+std::to_string(view.boundary_pc));
        Require(view.serial==serial && view.argument==2,"Introduction lost the question editor");
        const auto page=run.room.notebook_snapshot();
        if(!picked && page.visible && page.list_ready) {
            Require(asks==2 && page.resource==9 && page.row==601 && page.written==peer &&
                    page.count==1 && !page.detail,"Wrong recipient in the friend list");
            picked=true;
            run.Key(0x2000);
            continue;
        }
        if(view.message_revealed && !view.displayed_lines.empty() && view.message_pc!=last) {
            last=view.message_pc;
            if(last==0xc9b4) {
                Require(picked && view.message.find(peer)!=std::string::npos,"Wrong addressee on the question menu");
                addressed=true;
            } else if(last==(comparison?0xb6ddu:0xb19du)) {
                Require(addressed && !preview && asks==count-3 &&
                        (comparison?view.message.find(ComparisonLabel())==0:
                         view.message.find("A")==0 && view.message.find(GuestAdjective())!=std::string::npos),
                        "Missing question preview or incorrect text");
                preview=true;
            } else if(last==0xc9f3) {
                Require(preview && !acknowledged && asks==count-2,"Question acceptance out of sequence");
                acknowledged=true;
            }
        }
        if(view.word_entry_interactive) {
            Require(addressed && editors<side && asks==4+editors,"Unexpected mail subject editor");
            const auto tap=[&](unsigned key){ run.Step(); run.Step(key); run.Step(); };
            tap(0x10); tap(0x20); tap(0x20); run.Rest(4);
            tap(0x20); tap(0x2000); run.Rest(4);
            if(editors) tap(0x20);
            tap(0x2000); tap(0x8000); tap(0x8000);
            Require(run.room.teaching_snapshot().written==(editors?"B":"A"),"Incorrect mail subject");
            ++editors;
            tap(0x8000);
            continue;
        }
        if(view.option_count) {
            Require(asks<count,"Extra directed question menu");
            const auto choice=comparison?pair[asks]:preset[asks];
            Require(view.option_count==choice.count && !view.displayed_options.at(choice.number-1).empty(),
                    "Wrong directed question menu");
            for(unsigned n=1;n<choice.number;++n) run.Key(0x40);
            run.Key(0x2000);
            Require(run.room.conversation_snapshot().chosen_option==int(choice.number),"Lost mail menu selection");
            ++asks;
            continue;
        }
        if(view.completed) { complete=true; break; }
        run.Step();
    }
    Require(complete && acknowledged && asks==count && editors==side,"Incomplete directed question");
    run.Until([&]{
        const auto current=run.room.activity_snapshot();
        return current.serial>activity && current.started_command.has_value();
    },"Question editor did not return to activity");
    Require(ReadRetailSlot(slot)==before,"Preparing a question saved without a request");
    run.Save();
    const auto replacement=DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(replacement.actor);
    CheckRows(after,replacement.profile.SavedAt(),side,1);
    CheckInventory(owners,after);
    Require(owners.contact_count.children.at(0).word==after.contact_count.children.at(0).word,
            "Preparing mail advanced the contact count");
    for(unsigned row=600;row<700;++row)
        Require(EncodeKscSaveGraph(owners.dictionary.children.at(0).children.at(row).children.at(0))==
                EncodeKscSaveGraph(after.dictionary.children.at(0).children.at(row).children.at(0)),
                "Preparing mail changed a friend");
    std::cout<<"Mail prepared side "<<side<<" row 601 menu "<<(comparison?6:5)<<" choices "<<asks
             <<" editors "<<editors<<" fields 140\n";
    return 0;
}

struct Dialogue {
    unsigned stage,side,last=0,lines=0;
    unsigned Prompts() const { return stage==2?3u:side; }
    void Observe(const RoomConversationSnapshot& view,unsigned asks,bool reply) {
        const bool answering=stage==2,comparison=side==(answering?1u:2u);
        Require(!view.word_entry_interactive,"Mail unexpectedly reopened an editor");
        if(view.message_revealed && !view.displayed_lines.empty() && view.message_pc!=last) {
            last=view.message_pc;
            if(last==(answering?(comparison?0xb70eu:0xb4c8u):(comparison?0xb7b2u:0xb56du))) {
                const bool valid=comparison ?
                    view.message.find(ComparisonPrompt()+(answering?ComparisonLabel():"\x16"+ComparisonLabel()+"\x16"))==0 :
                    view.message==GuestQuestion()+(answering?"":"\n");
                Require(!lines && asks==(answering?2u:1u) && valid,"Wrong question shown during exchange");
                ++lines;
            } else if(last==(answering?(comparison?0xb762u:0xb53bu):(comparison?0xb7f8u:0xb65eu))) {
                const std::string expected=answering ?
                    (comparison?"A\x94\x68":"\x16"+GuestAdjective()+"\x16\n") :
                    (comparison?"\x81\x75" "A":"\x81\x75"+GuestAdjective()+"\x81\x76");
                Require(lines==1 && asks==(answering?3u:1u) && view.message.find(expected)==0,
                        "Wrong answer accepted or reported during exchange");
                ++lines;
            } else if(last==0xb77f) {
                Require(!answering && comparison && lines==2 && asks==2 &&
                        view.message.find("\x16" "A\x16\x94\x68")!=std::string::npos,
                        "Wrong comparison reaction after reporting mail");
                ++lines;
            }
        }
        if(!reply) return;
        Require(asks<Prompts() && view.option_count==(asks==2 && !comparison?3u:2u),
                "Wrong choice count during card mail");
        if(!asks) {
            const auto& greeting=view.displayed_options.at(0);
            Require(greeting.size()==19 && greeting.compare(9,1,std::to_string(stage))==0,
                    "Repeat greeting lost the visit number");
        } else if(asks==2) {
            Require(lines==1 && (comparison?view.displayed_options==std::vector<std::string>{"A","B"}:
                    view.displayed_options.at(0)==GuestAdjective()),"Wrong question answers offered");
        }
    }
    void Verify() const {
        Require(lines==(stage==3 && side==2?3u:2u),"Missing visible question or reply during card exchange");
    }
};
} // namespace card_mail
