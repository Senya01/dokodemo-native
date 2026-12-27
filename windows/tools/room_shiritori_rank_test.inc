// Include after room_shiritori_cues_test.inc. Use its nonblocking transport
// and real word registration. Nothing in this check opens a peer or a slot.
namespace shiritori_rank_checks {
using namespace dokodemo::gameplay;
using namespace shiritori_cue_checks;
using Path=std::filesystem::path;
using Row=RoomExchangeSave::Row;
constexpr std::uint32_t integer=0x20000000u;
constexpr std::uint32_t today=0x261119u;

struct Room {
    RoomSceneRows scene;
    RoomSceneModels models;
    RoomCalendarItems calendar;
    RoomInventory inventory;
    RoomMesh background;

    explicit Room(const Path& game) {
        const auto assets=game/"assets/game", media=assets/"post-profile";
        std::string error;
        scene.Load(media);
        if (!calendar.Load(media,error) || !inventory.Load(assets,error) ||
            !background.Load(media/"bg_room.bin",error)) throw std::runtime_error(error);
        // Keep the other scene tables empty to isolate the display and
        // exercise zero as a valid first model handle.
    }
    RoomExchangeSave& score() { return scene.exchange(); }
    void Bind(const Path& directory) {
        std::string error;
        if (!models.Bind(directory,calendar,scene,inventory,error)) throw std::runtime_error(error);
    }
    void StartAt(unsigned points) {
        auto word=score().PointsSaveWord();
        word.children.at(0).word=integer+points;
        score().Restore(score().ItemSaveTable(),word);
    }
    void Reload(const Path& media) {
        const auto row=score().item_row();
        const int total=score().points();
        const auto graph=EncodeKscSaveGraph({0x90000002u,{},{score().ItemSaveTable(),score().PointsSaveWord()}});
        std::size_t used=0;
        const auto decoded=DecodeKscSaveGraph(graph.data(),graph.size(),used);
        score()={};
        score().Restore(decoded.children.at(0),decoded.children.at(1));
        Require(used==graph.size() && score().points()==total && score().item_row()==row,
                "Shiritori points or display row did not survive the actor graph");
        Bind(media);
    }
    void CheckModel(const Path& media,unsigned suffix) const {
        // The six DVS roots are near (-1740,-1110,760). Isolate that shelf
        // with a fixed orthographic view and compare the entire manager draw
        // to just the expected model, so a second stale trophy is observable.
        constexpr std::array<float,16> view{.002f,0,0,0, 0,0,.0001f,0, 0,.003f,0,0, 3.48f,-2.4f,.5f,1};
        constexpr std::array<float,16> identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        RoomMesh reference;
        std::string error;
        if (!reference.Load(media/("shiritori0"+std::to_string(suffix)+".bin"),error))
            throw std::runtime_error(error);
        std::vector<std::uint8_t> expected(2*1024*1024),actual(expected.size());
        Require(reference.Draw({},identity,view,expected,0) &&
                models.Draw(background,{},view,actual,0,nullptr) && actual==expected,
                "Shiritori display differs from its single original model");
        unsigned visible=0;
        for (std::size_t i=0;i<512*272*4;i+=4)
            if (expected[i] || expected[i+1] || expected[i+2]) ++visible;
        Require(visible>0,"Shiritori shelf comparison had no visible pixels");
    }
};

State Step(Session& s) {
    std::vector<RoomSound> effects;
    return s.match.Poll(effects);
}

void CheckPair(const Path& media,Room& room) {
    AcceptedProfile profile{};
    Require(profile.nickname.Assign("TORO") && profile.player.Assign("AKI"),"Missing rank test profile");
    RoomVocabulary words;
    std::string error;
    if (!words.Load(media,profile,error)) throw std::runtime_error(error);
    words.SetCalendarMinute(1440u*30+660);
    for (unsigned i=0;i<words.row_count();++i) {
        const int flags=words.FieldInt(i,0);
        if (flags&0x4000) words.WriteNumber(i,0,flags&~0x4000);
    }
    auto peer=words;
    Learn(words,first_word);
    Learn(peer,reply_word);
    Session a(words,true),b(peer,false);
    const auto relay=[](Session& sender,Session& recipient) {
        const auto n=sender.link.sent.size();
        const auto state=Step(sender);
        Require(state!=State::failed,"The two Shiritori owners rejected each other");
        if (sender.link.sent.size()!=n) {
            Require(!recipient.link.incoming,"Overlapping Shiritori messages");
            recipient.link.incoming=sender.link.sent.back();
        }
    };
    for (unsigned tick=0;tick<240 && (a.match.can_cancel() || b.match.can_cancel());++tick) {
        relay(a,b);
        relay(b,a);
    }
    Require(a.match.state()==State::lost && b.match.state()==State::won &&
            a.match.turns()==2 && b.match.turns()==2,"Pair did not end after exactly two accepted words");
    RoomExchangeSave other;
    Require(!a.match.CommitScore(room.score(),room.models,today) && room.score().points()==2 &&
            !b.match.CommitScore(other,room.models,today) && other.points()==4 &&
            room.score().item_row()==Row{} && other.item_row()==Row{},
            "Shiritori must count both participants' words and award the winner two extra points");

    // An uncommitted last word must not survive a bad duplicate, a disconnect
    // or a local exit. Validate the real in-flight state before each failure.
    for (unsigned mode=0;mode<3;++mode) {
        Session s(words,true);
        for (unsigned update=0;update<36;++update) Step(s);
        Require(s.match.turns()==1 && s.match.can_cancel(),"Expected one provisional word");
        if (mode==1) s.link.incoming=Play(first_word);
        if (mode==2) s.link.connection=MeetingConnection::disconnected;
        if (mode) Require(Step(s)==State::failed,"Bad final word or disconnect was accepted");
        Require(!s.match.CommitScore(room.score(),room.models,today) && room.score().points()==2 &&
                room.score().item_row()==Row{},"An unresolved or rejected match earned points");
    }
}

void CheckThresholds(const Path& media,Room& room) {
    const RoomVocabulary empty;
    auto& score=room.score();
    constexpr std::array thresholds{20,50,100,250,500,1000};
    for (unsigned i=0;i<thresholds.size();++i) {
        const auto date=today-i;
        room.StartAt(unsigned(thresholds[i]-2));
        Require(score.rank()==int(i)-1,"Incorrect Shiritori rank below a threshold");
        if (i==1) room.models.Clear(); // Away from home, 33D1 retains a NIL handle.
        Session s(empty,false);
        s.link.incoming=Packet{2};
        s.link.writable=false;
        const auto old=score.item_row();
        Require(Step(s)==State::playing && !s.match.CommitScore(score,room.models,date),
                "A refused acknowledgement earned a trophy");
        s.link.writable=true;
        s.link.pending=true;
        Require(Step(s)==State::playing && !s.match.CommitScore(score,room.models,date) &&
                score.points()==thresholds[i]-2 && score.item_row()==old,
                "A pending acknowledgement committed Shiritori points");
        s.link.pending=false;
        Require(Step(s)==State::won && s.match.turns()==0,"Pass counted as a word");
        if (!i) {
            // The empty manager accepted a path with no media. A failed
            // model read must leave the score and the final result retryable.
            bool refused=false;
            try { s.match.CommitScore(score,room.models,date); }
            catch (const std::runtime_error&) { refused=true; }
            Require(refused && score.points()==18 && score.item_row()==old,
                    "Missing rank mesh committed a partial display or score");
            room.Bind(media);
        }
        Require(s.match.CommitScore(score,room.models,date) && score.points()==thresholds[i] &&
                score.rank()==int(i),"A confirmed Shiritori promotion was missed");
        Row row{integer+202-i,0,0,integer,integer+date,integer,i==1 ? 0u : integer,integer+5,0,integer};
        Require(score.item_row()==row && Step(s)==State::won &&
                !s.match.CommitScore(score,room.models,today+1) && score.points()==thresholds[i] &&
                score.item_row()==row,"Wrong rank row or repeated final award");
        if (i!=1) room.CheckModel(media,6-i);
        room.Reload(media);
        row[6]=integer;
        Require(score.item_row()==row && score.points()==thresholds[i],
                "A cold rank display lost its original date, placement or zero-valued handle");
        room.CheckModel(media,6-i);
    }

    const auto top=score.item_row();
    room.StartAt(999);
    // 3C45 sees the same ID and retains the existing decoration and date.
    for (unsigned i=0;i<2;++i) {
        Session s(empty,false);
        s.link.incoming=Packet{2};
        Require(Step(s)==State::won && s.match.CommitScore(score,room.models,today)==(i==0) &&
                score.points()==1000 && score.item_row()==top,"Top rank changed or exceeded 1000 points");
    }
    room.StartAt(19);
    Session pass(empty,true);
    for (unsigned i=0;i<36;++i) Step(pass);
    pass.link.incoming=Packet{3};
    Require(Step(pass)==State::lost && !pass.match.CommitScore(score,room.models,today) &&
            score.points()==19 && score.item_row()==top,"A zero-word loss altered the saved award");
}

void CheckPromotion(const Path& game,unsigned species) {
    using Phase=RoomActivityPhase;
    ColdRoomActor actor;
    std::string error;
    if (!actor.Load(game,species,2,error)) throw std::runtime_error(error);
    dokodemo::recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"Shiritori promotion control");
    constexpr unsigned now=31*1440+720;
    Phase phase;
    phase.Enter(now,rng);
    phase.QueueShiritoriPromotion();
    RoomActivityFrame frame{2,false,0,0,1,0,false,{},false};
    const auto enter=[&](unsigned scene) {
        frame.scene=scene;
        phase.ReturnToRoom(now,0,rng);
        for (unsigned tick=0;tick<60;++tick) phase.Advance(now,frame,rng);
    };
    enter(1);
    Require(phase.state()==Phase::State::select && !phase.control_command() && phase.BeginOrdinary(),
            "An outing consumed the home promotion");
    enter(0);
    Require(phase.control_command()==288 && actor.RequestRoomControl(288),
            "No original promotion command after the home return");
    const auto seed=rng.Snapshot().seed;
    unsigned started=0;
    for (unsigned tick=0;tick<5000 && phase.state()!=Phase::State::select;++tick) {
        Require(actor.Advance(now),"Shiritori promotion command failed");
        frame.started=actor.started_activity();
        frame.ready=actor.command_ready();
        if (frame.started==288) ++started;
        phase.Advance(now,frame,rng);
        Require(!phase.control_command(),"Shiritori issued a second command during the promotion");
    }
    Require(started==1 && actor.command_ready() && phase.state()==Phase::State::select &&
            rng.Snapshot().seed==seed && phase.BeginOrdinary(),"Promotion did not release its own ASC wait");
    enter(0);
    Require(phase.state()==Phase::State::select && !phase.control_command(),
            "The promotion flag replayed on another home turn");
}
} // namespace shiritori_rank_checks

int CheckShiritoriRank(const std::filesystem::path& game) {
    using namespace shiritori_rank_checks;
    const auto media=game/"assets/game/post-profile";
    auto room=std::make_unique<Room>(game);
    room->Bind(media/"shiritori06.bin"); // Invalid as a directory, tested on the first load.
    CheckPair(media,*room);
    CheckThresholds(media,*room);
    for (unsigned actor=0;actor<5;++actor) CheckPromotion(game,actor);
    std::cout<<"Shiritori score pair 2/4 thresholds 6 models 6 reloads 6 away 1 cap 1000 "
                "repeat 6 rejected 3 retry 1 ASC288 5\n";
    return 0;
}
