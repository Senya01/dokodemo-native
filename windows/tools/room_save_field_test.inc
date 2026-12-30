#include "gameplay/room_talk_state.h"

// Check each direction against the individual owners, without using the
// combined export as the input to the combined import. No slot I/O.
namespace room_save_field_checks {
using namespace dokodemo::gameplay;
using dokodemo::recovered::RngNativeOwner;
using Value=KscSaveValue;
constexpr const char* actors[]{"Toro","Robo","Usagi","Inu","Kaeru"};

Value Integer(unsigned n) { return {0x20000000u|n,{},{}}; }
Value Ref(Value body) { return {0xb0000000u,{},{std::move(body)}}; }
unsigned Minute(int y,int m,int d) {
    return dokodemo::recovered::CalendarScalar7C660(
        dokodemo::recovered::CalendarRecord689B8({y,m,d,0,0}));
}
unsigned Version() { return 0x30000000u|Minute(2004,11,16); }

struct Live {
    AcceptedProfile profile{};
    RoomTalkState talk;
    RoomInventory inventory;
    RoomSceneRows scene;
    RoomActivityPhase day;
    RoomActivityEvent topics;

    Live(const std::filesystem::path& game,unsigned actor) {
        const auto assets=game/"assets/game",media=assets/"post-profile";
        ProfileText nickname,player,phone;
        Require(nickname.Assign("POKO") && player.Assign("AKI") && phone.Assign("123"),
                "Invalid save field profile");
        profile=AdoptProfile(actor,nickname,player,2,1980,2,29,1,phone,{0,0,0,0,18,11,2026});
        std::string error;
        if (!talk.Load(media,profile,error) || !inventory.Load(assets,error) ||
            !topics.Load(media,profile.packed_birthday,error,RoomTopicTable::Actor(actor)) ||
            !topics.messages().LoadDiary(media,actor,profile.packed_birthday,talk.vocabulary(),error))
            throw std::runtime_error(error);
        scene.Load(media);
        RngNativeOwner rng;
        rng.ImportCurrentState64(1,actor+1,"Save field initial saying");
        talk.SetCalendarMinute(Minute(2026,11,18));
        talk.vocabulary().StartActorScript(0,&rng);
        Require(talk.vocabulary().OwnFriendCard().children.at(22).word==0x20000000u+actor,
                "Wrong companion in source dictionary");
    }

    // Populate the component owners directly. Similar counters, bit sets
    // and histories must all have distinguishable content.
    void Populate(unsigned actor) {
        const auto minute=Minute(2026,11,18)+60*12+actor;
        const auto label=std::string(actors[actor]);
        auto& words=talk.vocabulary();
        words.SetPlayerSaying(label);
        words.RestoreRelationGroupCounter(Ref(Integer(32+actor)));
        words.WriteQuestionField(0,0,0x20000014u);
        words.WriteQuestionText(0,1,label);
        Require(inventory.AwardGiftOnDate(actor,0,"POKO",0x261118)==0,"Missing actor gift");
        RngNativeOwner rng;
        rng.ImportCurrentState64(1,actor+1,"Save field scene items");
        for (unsigned i=0;i<8;++i) {
            scene.Update(3,0x261118,rng);
            if (std::any_of(scene.rows().begin(),scene.rows().end(),[](const auto& r){return r[0]!=0;})) break;
        }
        Value display{0x9000000au,{}, {Integer(197),{},{},Integer(0),Integer(0x261118),
                                      Integer(0),{},Integer(5),{},Integer(0)}};
        scene.exchange().Restore(Ref(std::move(display)),Ref(Integer(25+actor)));
        Require(talk.rumors().Remember({label,"NEWS"}),"Missing rumor entry");
        auto contact=talk.ContactHistoryTables();
        contact[0].children.at(0).children.at(0)={0x60000000u,label,{}};
        contact[1].children.at(0).children.at(3)=Integer(12);
        contact[2].children.at(0).children.at(3)=Integer(4);
        auto progress=talk.ProgressFlagWords();
        progress[0]=Integer(0x81);
        progress[1].word|=0x4000;
        talk.RestoreContactHistory(contact,progress);
        talk.fallback_list().Consume(actor);
        talk.fallback_list().ConsumePartner(actor);
        Require(day.RegisterFirstDay(minute),"Missing first registered midnight");
        day.RestoreProgressionSaveWords({Integer(21),Integer(9)});
        topics.StartActorScript(minute);
        const auto counted=[](Value counter,unsigned count) {
            counter.children.at(0).children.at(0)=Integer(count);
            return counter;
        };
        topics.RestoreHomeCounter(counted(topics.HomeCounterSaveTable(),3));
        topics.RestoreOutingCounter(counted(topics.OutingCounterSaveTable(),4));
        topics.RestoreMessageCounter(counted(topics.MessageCounterSaveTable(),5));
        topics.RestoreContactCount(Ref(Integer(40+actor)));
        auto history=topics.TopicHistorySaveTable();
        history.children.at(0).children.at(0)=Integer(2u<<actor);
        topics.RestoreTopicHistory(history);
        topics.PrepareTopicHistoryForSave();
        Require(topics.messages().RecordDiary(53+actor,label,0x100000),"Missing staged diary");
        topics.messages().PrepareUsedDescriptorsForSave();
    }
};

struct Snapshot {
    Value graph{0x9000001bu,{},{}};
    std::array<std::string,27> names;
};

Snapshot Observe(const Live& room) {
    Snapshot result;
    result.graph.children.push_back({Version(),{},{}});
    const auto& words=room.talk.vocabulary();
    const auto& events=room.topics;
    const auto contact=room.talk.ContactHistoryTables();
    const auto progress=room.talk.ProgressFlagWords();
    const auto day=room.day.DaySaveWords(),stay=room.day.ProgressionSaveWords();
    const auto field=[&](unsigned index,unsigned global,const char* name,Value value) {
        Require(index==result.graph.children.size() && value.word==0xb0000000u &&
                value.children.size()==1,"Invalid source field sequence");
        std::ostringstream role;
        role<<"root["<<index<<"] "<<name<<" (Toro G"<<std::hex<<global<<")";
        result.names.at(index)=role.str();
        result.graph.children.push_back(std::move(value));
    };
    // Index, NEKO global, role and independent live value. The companion
    // Python reader verifies the corresponding 0x95 instructions for all five.
    field(1,0x3dd2,"dictionary",words.DictionarySaveTable());
    field(2,0x4fad,"inventory",room.inventory.SaveTable());
    field(3,0x5897,"scene",room.scene.SaveTable());
    field(4,0x58d4,"rank item",room.scene.exchange().ItemSaveTable());
    field(5,0x5995,"rumors",room.talk.rumors().SaveTable());
    field(6,0x59a2,"story flags",Ref(progress[0]));
    field(7,0x59a3,"current day",Ref(day[0]));
    field(8,0x59a4,"last day",Ref(stay[0]));
    field(9,0x59a5,"registered midnight",Ref(day[1]));
    field(10,0x59a6,"return day",Ref(stay[1]));
    field(11,0x59a7,"relation group",words.RelationGroupCounter());
    field(12,0x59a8,"contact notes",contact[0]);
    field(13,0x59ae,"outing flags",Ref(progress[1]));
    field(14,0x59af,"contact history",contact[1]);
    field(15,0x59b6,"answer history",contact[2]);
    field(16,0x59bd,"home timer",events.HomeCounterSaveTable());
    field(17,0x59c2,"outing timer",events.OutingCounterSaveTable());
    field(18,0x59c7,"message timer",events.MessageCounterSaveTable());
    field(19,0x59cc,"contacts",events.ContactCountSaveWord());
    field(20,0x59cd,"exchange points",room.scene.exchange().PointsSaveWord());
    field(21,0x59ce,"used diary entries",events.messages().UsedDescriptorsSaveTable());
    field(22,0x59d4,"topic history",events.TopicHistorySaveTable());
    field(23,0x6018,"ordinary history",room.talk.fallback_list().SaveTable());
    field(24,0x607d,"partner history",room.talk.fallback_list().PartnerSaveTable());
    field(25,0x58df,"questions",words.QuestionSaveTable());
    field(26,0x44c8,"diary staging",events.messages().SaveTable());
    Require(result.graph.children.size()==27,"Missing source fields");
    return result;
}

// The VM packs both live string tags into tag 6. Compare the entire
// serialized subtree with a common base, including ring cursors and NILs.
auto Packed(const Value& field) { return EncodeKscSaveGraph({0x90000001u,{},{field}}); }
Value Decode(const Value& graph) {
    const auto packed=EncodeKscSaveGraph(graph);
    std::size_t used=0;
    auto value=DecodeKscSaveGraph(packed.data(),packed.size(),used);
    Require(used==packed.size(),"Incomplete actor graph decode");
    return value;
}

unsigned Compare(const Snapshot& reference,const Value& actual,const char* operation) {
    Require(actual.word==0x9000001bu && actual.children.size()==27,"Wrong actor graph extent");
    const auto& version=actual.children.front();
    Require(version.word==Version() && version.text.empty() && version.children.empty(),
            "Incorrect actor graph version");
    unsigned checked=0;
    for (unsigned i=1;i<=26;++i) {
        if (Packed(actual.children[i])!=Packed(reference.graph.children[i]))
            throw std::runtime_error(std::string(operation)+" changed "+reference.names[i]);
        ++checked;
    }
    return checked;
}

void CheckActor(const std::filesystem::path& game,unsigned actor) {
    auto source=std::make_unique<Live>(game,actor);
    auto target=std::make_unique<Live>(game,actor);
    source->Populate(actor);
    const auto expected=Observe(*source),cold=Observe(*target);
    std::set<std::vector<std::uint8_t>> distinct;
    for (unsigned i=1;i<=26;++i) {
        const auto value=Packed(expected.graph.children[i]);
        if (value==Packed(cold.graph.children[i]) || !distinct.insert(value).second)
            throw std::runtime_error("Indistinguishable test value for "+expected.names[i]);
    }
    const auto owners=RoomSaveOwners::Export(source->talk,source->scene,source->day,source->inventory,source->topics);
    const auto exports=Compare(expected,Decode(owners.ToActorGraph()),"Export");

    // A changed scenario version must be rejected before importing any field.
    auto input=Decode(expected.graph);
    ++input.children[0].word;
    bool rejected=false;
    try { (void)RoomSaveOwners::FromActorGraph(input); }
    catch (const std::invalid_argument&) { rejected=true; }
    Require(rejected,"Wrong actor graph version accepted");
    --input.children[0].word;

    const auto restore=[&](const RoomSaveOwners& fields) {
        fields.Restore(target->talk,target->scene,target->day,target->inventory,target->topics);
    };
    // Keep a valid packed graph but replace one field's referent with a
    // different real owner's value of the wrong shape. No partial commit.
    unsigned refusals=0;
    for (unsigned i=1;i<=26;++i) {
        auto altered=input;
        const bool array=input.children[i].children.at(0).word>>28==9;
        altered.children[i]=input.children[array ? 19 : 16];
        const auto invalid=RoomSaveOwners::FromActorGraph(Decode(altered));
        bool refused=false;
        try { restore(invalid); }
        catch (const std::invalid_argument&) { refused=true; }
        catch (const std::runtime_error&) { refused=true; }
        if (!refused) throw std::runtime_error("Accepted invalid "+expected.names[i]);
        Compare(cold,Observe(*target).graph,"Failed restore of an invalid field");
        ++refusals;
    }
    restore(RoomSaveOwners::FromActorGraph(input));
    const auto imports=Compare(expected,Observe(*target).graph,"Import");
    Require(exports==26 && imports==26 && refusals==26,"Incomplete actor field coverage");
    std::cout<<"Save fields "<<actors[actor]<<" exports="<<exports<<" imports="<<imports
             <<" refused="<<refusals<<" version=1 version-refused=1\n";
}
} // namespace room_save_field_checks

int CheckRoomSaveFields(const std::filesystem::path& game) {
    using namespace room_save_field_checks;
    Require(Version()==0x30272220u,"Unexpected builtin 9 scenario date");
    for (unsigned actor=0;actor<5;++actor) {
        try { CheckActor(game,actor); }
        catch (const std::exception& e) { throw std::runtime_error(std::string(actors[actor])+" "+e.what()); }
    }
    return 0;
}
