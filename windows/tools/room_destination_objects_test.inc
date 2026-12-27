namespace object_controls {
using namespace dokodemo::gameplay;
using Clip = std::pair<unsigned,std::uint32_t>;
using Clips = std::vector<Clip>;
constexpr unsigned scenes[]{3,5,7,14,18};
constexpr unsigned controls[]{4,4,2,2,2};
constexpr unsigned lengths[]{4800,32000,4800,24000,3840};
constexpr unsigned periods[]{0,1,3};
constexpr unsigned flags[]{0,0,3,0,1};

unsigned FirstAction(const OutingScene& scene) {
    unsigned index=0;
    while (scene.Background().Duration(index)) ++index;
    const auto id=scene.resource()/3-10;
    const unsigned count=(id==3 || id==5) ? 4 : 2;
    Require(index>count,"Missing destination control tracks");
    return index-count;
}

Clips Actions(const OutingScene& scene) {
    const auto first=FirstAction(scene);
    auto clips=scene.ActiveClips(1,11*216000);
    clips.erase(std::remove_if(clips.begin(),clips.end(),[&](Clip clip){
        return clip.first<first;
    }),clips.end());
    for (auto& clip:clips) clip.first-=first;
    return clips;
}

unsigned ConfirmDrawing(const OutingScene& scene,const Clips& expected) {
    constexpr float y=3.7320508f,x=y*272/480,z=10500.f/10300.f;
    constexpr std::array<float,16> world{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    const auto first=FirstAction(scene);
    Require(Actions(scene)==expected,"A different object or clip time was active");
    auto plain=scene.ActiveClips(1,11*216000);
    plain.erase(std::remove_if(plain.begin(),plain.end(),[&](Clip clip){return clip.first>=first;}),plain.end());
    auto posed=plain;
    for (auto [operation,tick]:expected) posed.emplace_back(first+operation,tick);
    unsigned best=0;
    for (float eye : {0.f,950.f,-950.f}) {
        const std::array<float,16> camera{x,0,0,0, 0,0,z,1, 0,y,0,0,
                                         -eye*x,-980*y,4400*z-2080000.f/10300.f,4400};
        std::vector<std::uint8_t> vram(2*1024*1024),control(vram.size()),comparison(vram.size());
        RoomLighting light;
        auto playback=scene;
        Require(playback.PrepareFrame(1,11*216000,light) && playback.Draw(camera,vram,0,light),
                "Destination object render failed");
        const auto draw=[&](const Clips& clips,auto& pixels) {
            const auto rig=scene.Background().Lighting(clips);
            Require(scene.Background().Draw(clips,world,camera,pixels,0,&rig),"Isolated object render failed");
        };
        draw(posed,comparison);
        Require(comparison==vram,"Object did not reach the rendered destination");
        auto alternate=plain;
        for (auto [operation,tick]:expected) alternate.emplace_back(first+(operation^1u),tick);
        draw(alternate,control);
        unsigned changed=0;
        for (unsigned j=0;j<272;++j) for (unsigned i=0;i<480;++i) {
            const auto index=4*(512*j+i);
            if (!std::equal(vram.begin()+index,vram.begin()+index+3,control.begin()+index)) ++changed;
        }
        best=std::max(best,changed);
        if (best) break;
    }
    return best;
}

void CheckMotion(const std::filesystem::path& media,unsigned index,unsigned variant) {
    OutingScene scene;
    std::string error;
    const auto id=scenes[index];
    if (!scene.Load(media,id,periods[variant],error)) throw std::runtime_error(error);
    const auto resource=30+id*3+variant;
    const Clips defaults=id==18 ? Clips{{1,0}} : Clips{};
    Require(scene.resource()==resource && Actions(scene)==defaults,"Unexpected destination object on arrival");
    const auto first=FirstAction(scene);
    Require(!scene.SelectControl(controls[index]) && Actions(scene)==defaults,"Unknown object selected");
    RoomObjectMotions home;
    Require(!ApplySceneControl(id+1,0,home,scene) && Actions(scene)==defaults,"Different scene consumed a control");
    unsigned pixels=0, visible=0;
    for (unsigned command=0;command<controls[index];++command) {
        auto playback=scene;
        const auto length=lengths[index];
        Require(playback.Background().Duration(first+command)==length,"Wrong object duration");
        Require(ApplySceneControl(id,command,home,playback) && Actions(playback)==Clips{{command,0}},
                "Destination object did not begin at zero");
        unsigned changed=0;
        for (unsigned time=0;time<=length;time+=160) {
            Require(Actions(playback)==Clips{{command,time}},"Object clock drifted");
            // The alternate crane starts below the floor at 11200. It rises
            // during [11200,24000) and disappears on the final key.
            if (time==0 || time==length/2 || time==length || (id==14 && (time==11200 || time==17600)))
                changed=std::max(changed,ConfirmDrawing(playback,{{command,time}}));
            playback.Advance();
        }
        const unsigned end=(flags[index]&(1u<<command)) ? 160u : length;
        Require(Actions(playback)==Clips{{command,end}},"Object did not hold or repeat");
        const auto next=id==14 ? command : command^1u;
        Require(ApplySceneControl(id,next,home,playback) && Actions(playback)==Clips{{next,0}},
                "Object did not interrupt its registered partner");
        pixels+=changed;
        if (changed) ++visible;
        std::cout << "Object track " << resource << ' ' << command << ' ' << changed << '\n';
    }
    Require(pixels>0 && visible==controls[index],"Object states looked identical");
    if (controls[index]==4 || id==14) {
        auto copy=scene;
        Require(copy.SelectControl(0),"First independent motion failed");
        copy.Advance();
        const auto other=id==14 ? 1u : 2u;
        Require(copy.SelectControl(other) && Actions(copy)==Clips{{0,160},{other,0}},
                "Independent object interrupted its neighbour");
    }
    Clips state;
    home.Append(state);
    Require(state==Clips{{21,0},{19,0}},"Destination mutated a home object");
    std::cout << "Object scene=" << id << " resource=" << resource << " commands=" << controls[index]
              << " visible=" << visible << " pixels=" << pixels << std::endl;
}

void CheckActivity(const ColdRoomActor& initial, const std::filesystem::path& media, unsigned id,
                   unsigned species,unsigned command,const Clips& expected) {
    auto actor=initial;
    OutingScene scene;
    RoomObjectMotions home;
    std::string error;
    if (!scene.Load(media,id,2,error)) throw std::runtime_error(error);
    const unsigned previous=id==18 ? 987 : id==14 ? 873 : id==7 ? 655 : command-2;
    const unsigned owner=id==18 ? 140 : id==14 ? 118 : id==7 ? 59 :
                         id==3 ? 28+(command-536) : 40+(command-600);
    Require(actor.AdoptScene(id,&scene.Placement()),"No destination for actor");
    const auto prepare=[&](unsigned step) {
        Require(actor.RequestActivity(step),"Could not queue the preceding activity");
        for (unsigned tick=0;tick<8000;++tick) {
            Require(actor.Advance() && actor.scene_pair_requested()<0,"Unexpected object while approaching");
            scene.Advance();
            if (actor.command_ready()) break;
        }
        Require(actor.command_ready() && actor.source_field58()==owner,"Actor missed the object");
    };
    prepare(previous);
    Require(actor.source_field50()==1,"Actor did not finish walking");
    if (id==3 || id==5 || id==7) prepare(317);
    Require(actor.command_ready() && actor.source_field58()==owner &&
            actor.source_field50()==(id==14 || id==18 ? 1u : 4u) && actor.RequestActivity(command),
            "Missing actual predecessor or posture at the object");
    Clips events;
    for (unsigned tick=1;tick<=8000;++tick) {
        if (!actor.Advance()) throw std::runtime_error(actor.error());
        if (const auto control=actor.scene_pair_requested();control>=0) {
            events.emplace_back(tick,unsigned(control));
            Require(ApplySceneControl(id,unsigned(control),home,scene) &&
                    Actions(scene)==Clips{{unsigned(control),0}},"ASC did not reach its own object");
        }
        scene.Advance();
        if (actor.command_ready()) break;
    }
    std::cout << "Object actor=" << species << " scene=" << id << " previous=" << previous
              << " field58=" << owner << " activity=" << command;
    for (auto [tick,control]:events) std::cout << " at=" << tick << "/" << control;
    std::cout << std::endl;
    Require(actor.command_ready() && events==expected,"Incomplete activity or scene command sequence");
}
int Verify(const std::filesystem::path& game) {
    const auto media=game/"assets/game/post-profile";
    for (unsigned index=0;index<std::size(scenes);++index)
        for (unsigned variant=0;variant<3;++variant) CheckMotion(media,index,variant);
    for (unsigned species=0;species<5;++species) {
        ColdRoomActor actor;
        std::string error;
        if (!actor.Load(game,species,2,error)) throw std::runtime_error(error);
        actor.EnterWithoutInvitation();
        for (unsigned i=0;i<2500 && !actor.entrance_finished();++i)
            Require(actor.Advance(),"Destination control actor did not arrive");
        Require(actor.entrance_finished() && actor.command_ready(),"Actor did not settle");
        for (auto scene:{3u,5u,7u}) {
            const unsigned start=scene==3?536:scene==5?600:656;
            CheckActivity(actor,media,scene,species,start,{{45,1},{167,0}});
            if (scene!=7) CheckActivity(actor,media,scene,species,start+1,{{45,3},{167,2}});
        }
        if (species==1) {
            CheckActivity(actor,media,14,species,302,{{53,0}});
            CheckActivity(actor,media,14,species,303,{{53,1}});
        }
        if (species==0 || species==4)
            CheckActivity(actor,media,18,species,988,{{83,0},{466,1}});
    }
    return 0;
}
} // namespace object_controls
