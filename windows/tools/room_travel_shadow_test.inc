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

// Keep the shadow owner and mounted glyphs across the page flip. The actor
// can submit its silhouette on its own, but the mask needs the finished depth.
void CheckQueueLifetime(OutingScene scene,ColdRoomActor actor,
                        const std::filesystem::path& media,unsigned variant) {
    DestinationSigns signs;
    std::string error;
    if (!signs.Load(media,scene.resource(),{},error)) throw std::runtime_error(error);
    Require(signs.count()==3 && actor.AdoptScene(11,&scene.Placement()),"Missing scene 11 boards or actor");
    RoomShadows live;
    std::vector<uint8_t> vram(2*1024*1024),previous;
    for (unsigned frame=0;frame<2;++frame) {
        const auto page=frame ? surface : 0;
        const auto old=vram;
        std::fill(vram.begin()+2*surface,vram.end(),0);
        const auto centre=std::clamp(actor.position()[0],-950.f,950.f);
        const auto eye=centre+(frame ? (centre>=0 ? -100.f : 100.f) : 0.f);
        constexpr float y=3.7320508f,x=y*272/480,z=10500.f/10300.f;
        const ViewMatrix camera{x,0,0,0, 0,0,z,1, 0,y,0,0,
                                -eye*x,-980*y,4400*z-2080000.f/10300.f,4400};
        RoomLighting light;
        Require(scene.PrepareFrame(RoomSolarSeason(11,18),hours[variant]*216000u+32*3600u+frame,light)
                && !light.shadows,"Stale stencil attached to the background");

        auto scratch=vram;
        auto isolated=light;
        RoomDrawQueue discard;
        RoomShadows reference;
        isolated.queue=&discard;
        isolated.shadows=&reference;
        Require(reference.Begin(isolated) && actor.Draw(camera,scratch,page,&isolated) && reference.edges(),
                "Missing isolated caster");

        RoomDrawQueue layers;
        light.queue=&layers;
        const auto background=[&](bool* drawn) {
            return scene.Draw(camera,vram,page,light,drawn) &&
                   signs.Draw(scene.Background(),scene.main_clips(),camera,light,vram,page);
        };
        bool drawn=false;
        Require(background(&drawn) && drawn,"Queued scene missed the pre-actor view gate");
        Require(live.Begin(light) && !live.mask() && !live.edges(),"Previous silhouette survived Begin");
        light.shadows=&live;
        Require(actor.Draw(camera,vram,page,&light) && layers.Draw(vram,page,nullptr,4),
                "Shared actor and backdrop lists failed");
        light.queue=nullptr;
        const auto lit=vram;
        Require(reference.Resolve(lit,isolated) && live.Resolve(vram,light) &&
                reference.edges()==live.edges() && reference.mask()->stencil==live.mask()->stencil &&
                live.mask()->stencil!=previous && lit==vram,"Stale or non-actor stencil");
        previous=live.mask()->stencil;

        // A shadow changes RGB, never depth. Record the original late fragments
        // on a scratch page now, then replay them once on the relit colours.
        Require(layers.batches.size()==4,"Lost a scene 11 late overlay");
        for (const auto& b:layers.batches)
            Require(b.layer==12 && b.blend,"Unexpected batch survived priority four");
        auto pending=layers;
        RoomBlendHistory history;
        scratch=lit;
        Require(pending.Draw(scratch,page,&history) && !history.fragments.empty() && scratch!=lit,
                "No visible scene 11 effects");
        for (const auto& hit:history.fragments) Require(!hit.write_depth,"Overlay wrote depth");

        RoomDrawQueue receivers;
        light.queue=&receivers;
        Require(background(nullptr) && actor.Draw(camera,vram,page,&light) &&
                receivers.Draw(vram,page,nullptr,4,live.mask()) && receivers.batches.empty() && vram!=lit,
                "Missing receiver pass or late batch in relighting");
        light.queue=nullptr;
        for (size_t i=0;i<vram.size();++i)
            if (lit[i]!=vram[i])
                Require(i>=page && i<page+surface && (i&3)!=3 && previous[(i-page)/4],
                        "Receiver escaped its stencil or changed depth");
        auto expected=vram;
        scene_layers::Replay(history,expected,unsigned(page));
        Require(expected!=vram && layers.Draw(vram,page,nullptr) && layers.batches.empty() &&
                vram==expected,"Delayed overlay differs from a single replay over the relit page");
        const auto other=surface-page;
        Require(std::equal(old.begin()+other,old.begin()+other+surface,vram.begin()+other),
                "Scene 11 modified the other colour page");
        std::cout<<"Scene 11 queue resource="<<scene.resource()<<" frame="<<frame
                 <<" edges="<<live.edges()<<" late fragments="<<history.fragments.size()<<'\n';
        scene.Advance();
    }
}

// On ASC895 the west grass row crosses Robo and the shadow in the same frame.
// The +1 row leaves ground depth available to the receiver pass.
void CheckFarmWalk(OutingScene scene,ColdRoomActor actor,const std::filesystem::path& media) {
    using scene_layers::Depth;
    using scene_layers::Memory;
    DestinationSigns signs;
    std::string error;
    if (!signs.Load(media,scene.resource(),{},error)) throw std::runtime_error(error);
    Require(scene.resource()==76 && actor.AdoptScene(15,&scene.Placement()) &&
            actor.RequestActivity(895),"Missing farm walk");
    RoomCameraState camera;
    constexpr unsigned frame=156;
    for (unsigned tick=1;tick<=frame;++tick) {
        if (tick>1) scene.Advance();
        Require(actor.Advance() && (tick!=1 || actor.started_activity()==895u),"Farm walk failed");
        camera.Move(actor.position(),actor.zoom_requested(),false,false,true);
        Require(actor.FrameCamera(camera),"Farm camera failed");
    }
    const auto view=RoomCamera(camera.ViewX(),camera.ViewZ(),camera.ViewFov());
    RoomLighting light;
    Require(scene.PrepareFrame(RoomSolarSeason(11,18),hours[1]*216000u+32*3600u+frame,light),"Farm light");
    const auto background=[&](Memory& v) {
        return scene.Draw(view,v,surface,light) &&
               signs.Draw(scene.Background(),scene.main_clips(),view,light,v,surface);
    };
    const auto grass=[](const RoomDrawQueue::Batch& b) {
        return b.layer==1 && b.blend && !b.additive && b.texture && b.texture->width==128 &&
               b.texture->height==64 && b.vertices.size()==8 && b.faces.size()==6 &&
               std::any_of(b.vertices.begin(),b.vertices.end(),[](const auto& v){return v.clip[0]<0;});
    };
    RoomDrawQueue layers,leaves;
    light.queue=&layers;
    Memory lit(2*1024*1024);
    Require(background(lit),"Farm background");
    const auto& list=layers.batches;
    Require(std::count_if(list.begin(),list.end(),grass)==1,"Missing west grass row");
    const auto row=std::find_if(list.begin(),list.end(),grass);
    const auto index=row-list.begin();
    leaves.batches.push_back(*row);
    auto reference=lit;
    RoomBlendHistory blades;
    Require(leaves.Draw(reference,surface,&blades,1),"Farm grass control");
    const auto ground=lit;
    RoomShadows shadows;
    Require(shadows.Begin(light),"Missing farm casting light");
    light.shadows=&shadows;
    Require(actor.Draw(view,lit,surface,&light),"Missing Robo");
    auto omitted=layers;
    omitted.batches.erase(omitted.batches.begin()+index);
    auto bare=lit;
    Require(layers.Draw(lit,surface,nullptr,4) && layers.batches.empty() &&
            omitted.Draw(bare,surface,nullptr,4) && std::equal(lit.begin()+2*surface,lit.end(),bare.begin()+2*surface),
            "Grass changed depth or survived priority four");
    light.queue=nullptr;
    Require(shadows.Resolve(lit,light),"Missing farm stencil");
    const auto shade=[&](Memory v) {
        RoomDrawQueue receivers;
        light.queue=&receivers;
        Require(background(v) && actor.Draw(view,v,surface,&light) &&
                std::none_of(receivers.batches.begin(),receivers.batches.end(),grass) &&
                receivers.Draw(v,surface,nullptr,4,shadows.mask()),"Unexpected farm receiver list");
        light.queue=nullptr;
        return v;
    };
    const auto result=shade(lit),control=shade(bare);
    unsigned covered=0,clear=0;
    for (const auto& f:blades.fragments) {
        const unsigned p=f.pixel,k=unsigned(surface)+4*p;
        const auto same=[&](const Memory& a,const Memory& b) {
            return std::equal(a.begin()+k,a.begin()+k+3,b.begin()+k);
        };
        if (!Depth(ground,p) || f.depth<=Depth(ground,p) || same(ground,reference)) continue;
        const bool marked=shadows.mask()->stencil[p]!=0;
        if (Depth(lit,p)>f.depth) {
            Require(same(lit,bare) && same(result,control),"Grass leaked through Robo");
            covered+=marked;
        } else if (!marked && !same(lit,bare)) {
            Require(same(lit,result) && same(bare,control),"Shadow changed unmasked grass");
            ++clear;
        }
    }
    Require(covered && clear,"Missing masked occlusion or visible unmasked grass");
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
                if (place==11) CheckQueueLifetime(scene,actors[0],media,v);
                if (place==15 && v==1) CheckFarmWalk(scene,actors[1],media);
                Check(scene,actors,place,v,&scene.Placement());
            }
        }
    }
    return 0;
}
} // namespace travel_shadows
