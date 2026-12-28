// Orthographic view of the joint where the real actor spawned its effect.
std::array<float,16> EffectView(const dokodemo::gameplay::RoomMotionEffectSpawn& spawn) {
    constexpr float scale=.001f;
    const auto& p=spawn.position;
    for (float axis:p) Check(std::isfinite(axis),"Invalid joint position for a DAK effect");
    return {scale,0,0,0, 0,0,.0001f,0, 0,scale,0,0,
            -scale*p[0],-scale*p[2],-.0001f*p[1],1};
}

// The original EF clips end at 640, 3200, 4800, 4800 and 6400 respectively.
// The last key remains visible until the update *after* reaching the end.
unsigned EffectFrames(unsigned resource) {
    switch (resource) {
    case 1:return 5;
    case 2:return 21;
    case 3:case 4:return 31;
    case 9:return 41;
    default:throw std::runtime_error("Unexpected motion effect descriptor");
    }
}

unsigned CheckEffectLifetime(dokodemo::gameplay::RoomMotionEffects& renderer,
                             const std::filesystem::path& media,
                             const dokodemo::gameplay::RoomMotionEffectSpawn& spawn) {
    Check(renderer.Spawn(media,spawn),"No effect instance allocated");
    const auto camera=EffectView(spawn);
    constexpr std::size_t pixels=512*272;
    std::vector<std::uint8_t> vram(10*pixels);
    const auto frames=EffectFrames(spawn.resource);
    unsigned visible=0;
    for (unsigned frame=1;frame<=frames+1;++frame) {
        std::fill(vram.begin(),vram.end(),0);
        const auto finished=renderer.Draw(camera,vram,0);
        for (unsigned id=0;id<finished.size();++id)
            Check(finished[id]==unsigned(id==spawn.resource && frame==frames),
                  "DAK effect retired on the wrong frame or descriptor");
        unsigned coloured=0;
        for (std::size_t i=0;i<4*pixels;i+=4)
            if (vram[i] || vram[i+1] || vram[i+2]) ++coloured;
        if (frame>frames) Check(!coloured,"Retired DAK effect still drew pixels");
        visible+=coloured;
    }
    Check(visible>0,"DAK effect drew no visible samples");
    return visible;
}

void VerifyMotionClips(const std::filesystem::path& media, const std::filesystem::path& actors) {
    using namespace dokodemo::gameplay;
    // Original single-motion ASC entries in the test bank. Each request
    // starts from the loaded standing pose. The first update installs the
    // clip, then blending runs before the first 160-unit DAK advance.
    struct Clip { unsigned actor, command, resource, blend, duration, key, second=0; };
    const Clip clips[] {
        {0,1062,9,8,6400,160}, {0,1063,1,0,8000,160},
        {0,1193,2,8,2560,1760}, {0,1263,4,3,9600,5760},
        {1,1062,9,8,6400,160}, {1,1063,1,0,8000,160},
        {1,1193,2,8,2560,1440}, {1,1202,4,8,1920,1920},
        {1,1205,4,8,5120,4480}, {1,1263,4,3,9600,5760},
        {2,1062,9,8,6400,160}, {2,1063,1,0,6400,160}, {2,1263,4,3,9600,6400},
        {3,1062,9,8,6400,160}, {3,1063,1,0,8000,160}, {3,1263,4,3,9600,6400},
        {4,1062,9,8,6400,160}, {4,1063,1,0,8000,160},
        {4,1203,3,8,7680,160}, {4,1205,3,8,6720,6400}, {4,1263,4,3,9600,6400},
        {5,1264,3,8,3200,3040,3200}, {5,1266,3,8,6400,160}, {5,1267,3,8,6400,160}
    };
    RoomMotionEffects renderer;
    std::set<std::pair<unsigned,unsigned>> requests;
    unsigned keys=0,terminal=0;
    for (const auto& clip:clips) {
        Check(requests.emplace(clip.actor,clip.command).second,"Duplicate actor clip check");
        ColdRoomActor actor;
        std::string error;
        if (!actor.Load(actors,clip.actor,1,error)) throw std::runtime_error(error);
        Check(actor.Request(clip.command),"Missing source effect ASC");
        const auto start=1+clip.blend;
        const auto finish=start+clip.duration/160+1;
        unsigned events=0,visible=0;
        for (unsigned update=1; update<=finish; ++update) {
            Step(actor);
            const auto time=update<=start ? 0 : (update-start)*160;
            const bool expected=time==clip.key || (clip.second && time==clip.second);
            if (actor.effect_spawns().size()!=unsigned(expected) ||
                actor.command()!=(update==finish ? 0u : clip.command) ||
                actor.command_ready()!=(update==finish))
                throw std::runtime_error("Wrong DAK timeline for actor "+std::to_string(clip.actor)+
                    " ASC "+std::to_string(clip.command)+" update "+std::to_string(update));
            if (!expected) continue;
            const auto& spawn=actor.effect_spawns().front();
            Check(spawn.resource==clip.resource,"Wrong source effect descriptor");
            visible+=CheckEffectLifetime(renderer,media,spawn);
            ++events;
            if (time==clip.duration) ++terminal;
        }
        Check(events==(clip.second ? 2u : 1u),"Missing effect key in source clip");
        keys+=events;
        std::cout<<"actor="<<clip.actor<<" asc="<<clip.command<<" effect="<<clip.resource
                 <<" instances="<<events<<" retired="<<events<<" visible_pixel_samples="<<visible<<'\n';
    }
    Check(requests.size()==24 && keys==25 && terminal==2,"Motion key coverage changed");
    std::cout<<"Motion clips: entries="<<requests.size()<<" keys="<<keys<<" terminal="<<terminal<<'\n';
}

void VerifyMotionEffects(const std::filesystem::path& dir, const std::filesystem::path& actors) {
    using namespace dokodemo::gameplay;
    const auto media=dir/"assets/game/post-profile";
    VerifyMotionClips(media,actors);
    RoomMotionEffects renderer;
    for (const auto id:{0u,5u,6u,7u,8u,10u,11u,12u,13u,14u,~0u})
        Check(!renderer.Spawn(media,{id,{}}),"An inactive source descriptor was accepted");
    for (unsigned i=0;i<20;++i)
        Check(renderer.Spawn(media,{9,{}}),"Source pool refused a vacant entry");
    Check(!renderer.Spawn(media,{9,{}}),"The source effect pool exceeded its capacity");
    renderer.Clear();
    CheckEffectLifetime(renderer,media,{9,{}});
}
