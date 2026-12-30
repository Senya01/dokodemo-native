// Probe the nearest surface of an actual scene at each pixel. Depth at the
// observed sample admits the front layer. One nearer unit must exclude it.
namespace scene_layers {
using namespace dokodemo::gameplay;
using Memory=std::vector<uint8_t>;
constexpr unsigned pitch=512,height=272;
unsigned Depth(const Memory& vram,unsigned p) {
    return vram[2*surface+2*p]+256u*vram[2*surface+2*p+1];
}
void SetDepth(Memory& vram,unsigned p,unsigned z) {
    vram[2*surface+2*p]=uint8_t(z);
    vram[2*surface+2*p+1]=uint8_t(z>>8);
}
uint8_t Tint(unsigned p,unsigned c) {
    return uint8_t(13*p+53*c+101*(p/pitch));
}

struct Stats {
    unsigned geometry=0,solid=0,partial=0,empty=0,far_plane=0,masked=0,overlay=0;
};

// A fixed-weight reflection can saturate a colour channel. A linear
// interpolation between black and white cannot predict that channel.
// Replay the admitted fragments with integer arithmetic instead. The same
// history must account for all three background colours and the depth page.
void Replay(const RoomBlendHistory& history, Memory& expected, unsigned page) {
    for (const auto& fragment : history.fragments) {
        const auto p=fragment.pixel;
        Require(p<pitch*height && p%pitch<480 && fragment.depth>=Depth(expected,p),
                "A fragment crossed the nearer layer");
        const auto alpha=fragment.rgba>>24;
        for(unsigned c=0;c<3;++c) {
            auto& channel=expected[page+4*p+c];
            const int src=(fragment.rgba>>(8*c))&255;
            const int blended=fragment.addition ? 255*channel+src*fragment.addition :
                                                    255*channel+(src-channel)*int(alpha);
            channel=uint8_t(std::min(255,(blended+127)/255));
        }
        if (fragment.write_depth) SetDepth(expected,p,fragment.depth);
    }
}
template<class Background>
void Inspect(const ColdRoomActor& actor,const RoomLighting& light,unsigned place,unsigned season,unsigned period,
             unsigned resource,const Background& background) {
    const auto eye=std::clamp(actor.position()[0], -950.f, 950.f);
    constexpr float y=3.7320508f,x=y*272/480,z=10500.f/10300.f;
    const ViewMatrix camera{x,0,0,0, 0,0,z,1, 0,y,0,0,
                            -eye*x,-980*y,4400*z-2080000.f/10300.f,4400};
    const auto page=period%2?surface:0;
    Memory scene(2*surface+surface/2,0xa7);
    std::fill(scene.begin()+2*surface,scene.end(),0);
    for(unsigned p=0;p<pitch*height;++p)
        for(unsigned c=0;c<3;++c) scene[page+4*p+c]=Tint(p,c);
    RoomBlendHistory history;
    auto draw=[&](Memory& v, RoomBlendHistory* trace=nullptr, const RoomLighting* alternate=nullptr) {
        auto rig=alternate ? *alternate : light;
        RoomDrawQueue queue;
        rig.history=trace;
        rig.queue=&queue;
        Require(background(camera,v,page,rig),"Background draw failed");
        Require(actor.Draw(camera,v,page,&rig),"Companion draw failed");
        Require(queue.Draw(v,page,trace) && queue.batches.empty(),"Room layers did not finish");
        const auto start=v.begin()+(surface-page);
        Require(std::all_of(start,start+surface,[](uint8_t b){return b==0xa7;}),
                "Scene touched the other colour buffer");
        for(unsigned p=0;p<pitch*height;++p) {
            Require(v[page+4*p+3]==0xa7,"Layer changed framebuffer alpha");
            if(p%pitch<480) continue;
            Require(!Depth(v,p),"Depth in row padding");
            for(unsigned c=0;c<3;++c) Require(v[page+4*p+c]==Tint(p,c),"Colour in row padding");
        }
    };
    auto initial=scene;
    draw(scene,&history);
    // Compare the same live traveller and scenery with one lamp muted.
    // Keep its slot so that environment mapping still sees the same indices.
    if (!season && (place==7 || resource==87)) {
        auto muted=light;
        auto spot=std::find_if(muted.points.begin(),muted.points.end(),[](const auto& lamp) {
            return lamp.spot_exponent>0 && lamp.linear_attenuation>0;
        });
        Require(spot!=muted.points.end(),"Missing destination spotlight");
        const auto axis=spot->spot_direction;
        const float range=place==7 ? 3009.f : 5000.f;
        Require(std::abs(spot->SpotFactor(axis,4*range*range)-.5f)<.001f &&
                !spot->SpotFactor({-axis[0],-axis[1],-axis[2]},range*range),
                "Destination beam lost its direction or distance falloff");
        spot->color={};
        auto control=initial;
        draw(control,nullptr,&muted);
        Require(std::equal(scene.begin()+2*surface,scene.end(),control.begin()+2*surface),
                "Muting a spotlight changed depth");
        Require(scene!=control,"Destination beam had no visible effect");
    }
    if (!season && resource==36) {
        unsigned linear=0,quadratic=0;
        for (const auto& lamp:light.points) {
            if (lamp.spot_exponent>=0) continue;
            if (lamp.linear_attenuation>0 && std::abs(lamp.SpotFactor({},5000.f*5000.f)-.5f)<.001f) ++linear;
            if (lamp.quadratic_attenuation>0 && std::abs(lamp.SpotFactor({},4000.f*4000.f)-.25f)<.001f) ++quadratic;
        }
        Require(linear==1 && quadratic==1,"Missing destination point light falloff");
    }
    Replay(history,initial,page);
    Require(initial==scene,"Incorrect blend or depth in the first draw");
    std::vector<unsigned> front(pitch*height);
    for(const auto& hit:history.fragments) front[hit.pixel]=std::max(front[hit.pixel],unsigned(hit.depth));
    history.fragments.clear();
    Memory dark=scene,white=scene,pattern=scene,shield=scene;
    for(unsigned p=0;p<pitch*height;++p) {
        if(p%pitch>=480) continue;
        const auto depth=front[p];
        Require(depth<65535,"No space in front of this sample");
        SetDepth(shield,p,depth+1);
        for(unsigned c=0;c<3;++c) {
            const auto offset=page+4*p+c;
            dark[offset]=0;
            white[offset]=255;
            shield[offset]=pattern[offset]=Tint(p,c);
        }
    }
    const auto guard=shield;
    draw(shield);
    Require(guard==shield,"A farther triangle changed an occluder");
    auto black_ref=dark,white_ref=white,tint_ref=pattern;
    draw(dark);
    draw(white);
    draw(pattern,&history);
    Replay(history,black_ref,page);
    Replay(history,white_ref,page);
    Replay(history,tint_ref,page);
    Require(black_ref==dark && white_ref==white && tint_ref==pattern,
            "The same fragments did not reproduce all three backgrounds");
    std::vector<bool> additive(pitch*height),covered(pitch*height),wrote(pitch*height);
    for(const auto& hit:history.fragments) {
        covered[hit.pixel]=true;
        if(hit.addition) additive[hit.pixel]=true;
        if(hit.write_depth) wrote[hit.pixel]=true;
    }
    Stats stats;
    for(unsigned p=0;p<pitch*height;++p) {
        if(p%pitch>=480) continue;
        const auto depth=Depth(scene,p);
        Require(Depth(dark,p)==depth && Depth(white,p)==depth && Depth(pattern,p)==depth,
                "Layer changed depth on a repeated draw");
        // Additive layers can leave individual channels unchanged. Distinguish
        // a clear pixel from a masked write and a far-plane hit by replay.
        const bool empty=!covered[p];
        Require(wrote[p] || !depth,"Depth without a writer");
        if(empty) ++stats.empty;
        else {
            ++stats.geometry;
            // The nearest admitted sample can be on the far plane even
            // when it is translucent and therefore left Z untouched.
            if(!front[p]) ++stats.far_plane;
            if(!wrote[p]) ++stats.masked;
            if(front[p]>depth) ++stats.overlay;
        }
        bool partial=false;
        for(unsigned c=0;c<3;++c) {
            const auto offset=page+4*p+c;
            const auto lo=dark[offset],hi=white[offset],value=pattern[offset];
            const unsigned tint=Tint(p,c);
            if(empty) {
                Require(lo==0 && hi==255 && value==tint && scene[offset]==tint,"Colour without geometry");
                continue;
            }
            // Source-over blending is monotone. An opaque fragment has
            // identical endpoints. A partial blend contracts the interval.
            Require(lo<=value && value<=hi && lo<=scene[offset] && scene[offset]<=hi && (additive[p] || hi-lo<255),
                    "Unexpected transmission through a material");
            const auto expected=lo+(int(tint)*(hi-lo)+127)/255;
            if(!additive[p]) Require(std::abs(int(value)-expected)<=2,"Nonlinear surface blend");
            partial|=hi!=lo;
        }
        if(empty) continue;
        if(partial) ++stats.partial;
        else ++stats.solid;
    }
    Require(stats.solid && stats.geometry==stats.partial+stats.solid &&
            stats.geometry+stats.empty==480*272,"Incomplete material coverage");
    std::cout<<"Layer scene "<<place<<" season "<<season<<" period "<<period<<" resource "<<resource
             <<" solid "<<stats.solid<<" partial "<<stats.partial<<" empty "<<stats.empty
             <<" blocked "<<stats.geometry<<" far "<<stats.far_plane
             <<" masked "<<stats.masked<<" overlay "<<stats.overlay<<std::endl;
}

template<class Scene>
void Travel(Scene& scene,ColdRoomActor actor,unsigned place,unsigned period,unsigned variant,
            unsigned season,unsigned time,const std::array<float,3>* placement) {
    Require(scene.resource()==30+place*3+variant,"Wrong destination variant");
    Require(actor.AdoptScene(place,placement),"No traveller in scene");
    RoomLighting light;
    Require(scene.PrepareFrame(season,time,light),"Missing light");
    Inspect(actor,light,place,season,period,scene.resource(),[&](const auto& view,auto& vram,auto page,const auto& lights) {
        return scene.Draw(view,vram,page,lights);
    });
}

int Verify(const std::filesystem::path& game) {
    const auto media=game/"assets/game/post-profile";
    std::string error;
    RoomMesh home;
    if(!home.Load(media/"bg_room.bin",error)) throw std::runtime_error(error);
    for(unsigned season=0;season<7;++season) for(unsigned slot=0;slot<6;++slot) {
        const auto period=solar_test::periods[slot],variant=solar_test::variants[slot];
        const auto minute=(solar_test::starts[season][slot]+solar_test::starts[season][slot+1])/2;
        Require(RoomPeriod(season,minute/60,minute%60)==period,"Wrong lighting period");
        const auto time=minute*3600u;
        ColdRoomActor actor;
        if(!actor.Load(game,(season+slot)%5,period,error)) throw std::runtime_error(error);
        actor.EnterWithoutInvitation();
        for(unsigned i=0;i<2500 && !actor.entrance_finished();++i)
            Require(actor.Advance(),"Companion entrance did not advance");
        Require(actor.entrance_finished() && actor.command_ready(),"Companion did not settle");
        const std::vector<std::pair<unsigned,uint32_t>> clips{{4+season,time},{1,0},{0,0}};
        Inspect(actor,home.Lighting(clips),0,season,period,0,[&](const auto& view,auto& vram,auto page,const auto& light) {
            return home.Draw(clips,shadow_identity,view,vram,page,&light);
        });
        for(unsigned place=1;place<=19;++place) {
            if(place==12) {
                RoofScene scene;
                dokodemo::recovered::RngNativeOwner rng;
                rng.ApplyInitializerTimeT32(168,1,"Layer checks on the roof");
                if(!scene.Load(media,period,rng,error)) throw std::runtime_error(error);
                Travel(scene,actor,place,period,variant,season,time,nullptr);
            } else {
                OutingScene scene;
                if(!scene.Load(media,place,period,error)) throw std::runtime_error(error);
                Travel(scene,actor,place,period,variant,season,time,&scene.Placement());
            }
        }
    }
    return 0;
}
} // namespace scene_layers
