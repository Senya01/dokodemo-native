namespace travel_shadows {
using namespace dokodemo::gameplay;
using Rig = std::array<ColdRoomActor,5>;
constexpr unsigned hours[] = {2,11,17};

template<class Scene>
void Check(Scene& scene,const Rig& actors,unsigned place,unsigned variant,
           const std::array<float,3>* placement) {
    constexpr auto season = RoomSolarSeason(11,18);
    const auto time = hours[variant]*216000u + 32*3600u;
    Require(scene.resource()==30+place*3+variant,"Unexpected destination shadow model");
    const auto page=variant==1 ? surface : 0;
    RoomShadows shadows;
    for (unsigned species=0;species<actors.size();++species) {
        auto actor = actors[species];
        Require(actor.AdoptScene(place,placement),"Unable to place actor on destination");
        const auto eye=std::clamp(actor.position()[0], -950.f, 950.f);
        constexpr float y=3.7320508f,x=y*272/480,z=10500.f/10300.f;
        const ViewMatrix camera{x,0,0,0, 0,0,z,1, 0,y,0,0,
                                -eye*x,-980*y,4400*z-2080000.f/10300.f,4400};
        RoomLighting light;
        std::vector<std::uint8_t> vram(2*1024*1024);
        Require(scene.PrepareFrame(season,time,light),"Missing destination light");
        const auto active=light.points.size();
        RoomDrawQueue queue;
        light.queue=&queue;
        Require(scene.Draw(camera,vram,page,light),"Missing destination receiver");
        Require(shadows.Begin(light),"Missing destination shadow light");
        light.shadows=&shadows;
        Require(actor.Draw(camera,vram,page,&light),"Missing traveller mesh");
        Require(queue.Draw(vram,page,nullptr,4),"Priority layers failed");
        const auto before=vram;
        RoomDrawQueue receivers;
        light.queue=&receivers;
        Require(shadows.edges() && shadows.Resolve(vram,light),"Missing traveller stencil");
        Require(vram==before && active==light.points.size()+1,
                "Unexpected frame or light change before relighting");
        unsigned changed=0, marked=0;
        Require(scene.Draw(camera,vram,page,light) && actor.Draw(camera,vram,page,&light) &&
                receivers.Draw(vram,page,nullptr,4,shadows.mask()) && receivers.batches.empty(),
                "Failed to draw destination receivers");
        const auto& mask=shadows.mask()->stencil;
        for (std::size_t i=0;i<512*272;++i) {
            const auto k=page+i*4;
            marked+=mask[i]!=0;
            if (before[k]==vram[k] && before[k+1]==vram[k+1] && before[k+2]==vram[k+2]) continue;
            Require(mask[i] && i%512<480,"Relit a destination pixel outside the stencil");
            for (auto channel : {0,1,2})
                Require(vram[k+channel]<=before[k+channel],"A destination shadow brightened a channel");
            ++changed;
        }
        Require(changed && changed<=marked && marked<480u*272u,"Missing or unbounded destination shadow");
        for (std::size_t i=0;i<vram.size();++i)
            if (i<page || i>=page+surface || (i&3)==3)
                Require(vram[i]==before[i],"Changed destination depth, alpha or a different surface");
        // A +12 effect belongs after the stencil has been cleared. Keep
        // all opaque depth and alpha guards active for the late pass too.
        const auto late=queue.batches.size();
        for (const auto& layer:queue.batches)
            Require(layer.layer==12 && layer.blend,"Unexpected list crossed the stencil");
        const auto relit=vram;
        Require(queue.Draw(vram,page,nullptr) && queue.batches.empty(),"Late effects not drained");
        if(63<=scene.resource() && scene.resource()<=65)
            std::cout << "Late overlay resource=" << scene.resource() << " actor=" << species
                      << " batches=" << late << " visible=" << (relit!=vram) << '\n';
        const bool has_late=63<=scene.resource() && scene.resource()<=65;
        Require(late==(has_late ? 4u : 0u) && (!late || relit!=vram),"Lost a visible +12 layer");
        if(late) {
            for(std::size_t i=0;i<vram.size();++i)
                if(i<page || i>=page+surface || (i&3)==3)
                    Require(vram[i]==relit[i],"Late effects changed alpha, depth or a different surface");
            Require(63<=scene.resource() && scene.resource()<=65,"Unexpected +12 resource");
        }
        // Repeat the colour pass with the same sampled frame. Moving objects and
        // rooftop children must occupy the same pixels on any number of draws.
        RoomLighting fresh;
        RoomDrawQueue repeat;
        std::fill(vram.begin(),vram.end(),0);
        Require(scene.PrepareFrame(season,time,fresh),"Missing light");
        fresh.queue=&repeat;
        Require(scene.Draw(camera,vram,page,fresh) &&
                actor.Draw(camera,vram,page,&fresh) && repeat.Draw(vram,page,nullptr,4) && before==vram &&
                repeat.batches.size()==late,
                "Travel animation advanced between passes");
        std::cout << "Travel shadow resource=" << scene.resource() << " actor=" << species
                  << " edges=" << shadows.edges() << " marked=" << marked
                  << " shaded=" << changed << '\n';
        scene.Advance();
    }
}

int Verify(const std::filesystem::path& game) {
    const auto media=game/"assets/game/post-profile";
    std::string error;
    for (unsigned v=0;v<3;++v) {
        const auto period=RoomPeriod(RoomSolarSeason(11,18),hours[v],32);
        Rig actors;
        for (unsigned species=0;species<actors.size();++species) {
            auto& actor=actors[species];
            if (!actor.Load(game,species,period,error)) throw std::runtime_error(error);
            actor.EnterWithoutInvitation();
            for (unsigned i=0;i<2500 && !actor.entrance_finished();++i)
                Require(actor.Advance(),"Destination shadow actor did not arrive");
            Require(actor.entrance_finished() && actor.command_ready(),"Actor did not settle");
        }
        for (unsigned place=1;place<=19;++place) {
            if (place==12) {
                RoofScene scene;
                dokodemo::recovered::RngNativeOwner rng;
                rng.ApplyInitializerTimeT32(168,1,"Controlled rooftop phase");
                if (!scene.Load(media,period,rng,error)) throw std::runtime_error(error);
                Check(scene,actors,place,v,nullptr);
            } else {
                OutingScene scene;
                if (!scene.Load(media,place,period,error)) throw std::runtime_error(error);
                Check(scene,actors,place,v,&scene.Placement());
            }
        }
    }
    return 0;
}
} // namespace travel_shadows
