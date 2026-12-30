namespace {
using namespace dokodemo::gameplay;
using ViewMatrix = RoomShadows::Matrix;
constexpr ViewMatrix shadow_identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
void CheckShadowPlane() {
    RoomShadows shadows;
    RoomLighting rig;
    const RoomLight sun{{0,0,1200},{128,128,128},{},-1,0,true};
    auto fill = sun;
    fill.casts_shadow = false;
    rig.points.assign(4,fill);
    rig.points.push_back(sun);
    Require(!shadows.Begin(rig), "A fifth light triggered a shadow");
    rig.points = {fill,sun};
    rig.points[1].color = {};
    Require(!shadows.Begin(rig), "An extinguished light cast a shadow");
    rig.points[1] = sun;
    rig.points.push_back(fill);
    auto current = rig;
    // Orthographic reference. A 600-wide panel at z=0 with light at z=1200
    // projects a 900-wide square onto z=-600. The centre is occluded.
    const ViewMatrix view{.001f,0,0,0, 0,.001f,0,0, 0,0,-.0002f,0, 0,0,0,1};
    const std::vector<RoomShadows::Point> points{
        {-300,-300,0,1},{300,-300,0,1},{300,300,0,1},{-300,300,0,1}};
    dokodemo::model::Geometry square;
    square.triangleRecords = {{0,1,2,0},{2,3,0,0}};
    square.secondaryTriangleRecords = {{0,1,0,-1},{1,2,0,-1},{2,3,1,-1},{3,0,1,-1},{2,0,0,1}};
    std::vector<uint8_t> vram(2*1024*1024,73);
    const auto set_depth = [&](int x,int y,uint16_t z) {
        const auto offset = 2*surface + 2*(512*y+x);
        vram[offset] = uint8_t(z);
        vram[offset+1] = uint8_t(z>>8);
    };
    constexpr uint16_t floor_depth = 28835;
    for (int y=0;y<272;++y) for (int x=0;x<480;++x)
        set_depth(x,y,floor_depth);
    set_depth(150,100,62000);
    set_depth(150,101,0);
    const auto untouched = vram;
    Require(shadows.Begin(current) && !shadows.mask() &&
            shadows.Cast(square,points,view) && shadows.edges()==4 &&
            shadows.Resolve(vram,current), "Square did not cast four sides");
    Require(untouched==vram && current.points.size()==2 && !current.points[0].casts_shadow &&
            !current.points[1].casts_shadow, "Stencil modified the wrong surface or lighting");
    const auto* mask = shadows.mask();
    Require(mask!=nullptr,"Missing projected mask");
    unsigned hits = 0;
    for (int y=0;y<272;++y) for (int x=0;x<512;++x) {
        const bool projected = x>=132 && x<348 && y>=75 && y<197;
        const bool inside = x>=168 && x<312 && y>=95 && y<177;
        const bool hidden = x==150 && (y==100 || y==101);
        const bool shadow = projected && !inside && !hidden;
        Require(mask->stencil[y*512+x]==unsigned(shadow),"Analytic silhouette mismatch");
        if (shadow) {
            Require(x>=mask->rows[y].left && x<mask->rows[y].right, "Invalid shadow span");
            ++hits;
        }
    }
    const auto cover = [&](float z, uint32_t color) {
        const PokepiVertex a{{-1,1,z,1},0,0,color}, b{{-1,-1,z,1},0,0,color};
        const PokepiVertex c{{1,-1,z,1},0,0,color}, d{{1,1,z,1},0,0,color};
        Require(DrawPokepiTriangle({a,b,c},nullptr,0,true,vram,surface,mask) &&
                DrawPokepiTriangle({a,c,d},nullptr,0,true,vram,surface,mask), "Receiver raster failed");
    };
    cover(-.5f,0xff111111);
    cover(.5f,0xff111111);
    cover(.12f,0x80111111);
    Require(untouched==vram,"Remapped an unrelated depth or blended twice");
    cover(.12f,0xff111111);
    auto expected = untouched;
    for (unsigned i=0;i<512*272;++i)
        if (mask->stencil[i]) std::fill_n(expected.data()+surface+i*4,3,17);
    Require(vram==expected,"Receiver crossed a mask, alpha, depth or page boundary");

    // A clipped silhouette can run off the right edge, never into row padding.
    auto shifted = view;
    shifted[12] = .9f;
    current = rig;
    Require(shadows.Begin(current) && !shadows.mask() && shadows.Cast(square,points,shifted) &&
            shadows.Resolve(vram,current),"Clipped shadow missing");
    unsigned right = 0;
    for (unsigned y=0;y<272;++y) {
        auto line = shadows.mask()->stencil.data()+y*512;
        right += line[479]!=0;
        Require(std::all_of(line+480,line+512,[](unsigned char s){return !s;}),"Stencil wrote to row padding");
    }
    Require(right==40,"Off-screen shadow edge count");
    // Exercise every four-pixel hit mask, including zero and maximum depth.
    // Repeated casts saturate instead of carrying into an adjacent byte.
    const auto enabled=[](unsigned x,unsigned y) {
        const auto pattern=(y+x/4)&15;
        return (pattern & (1u<<(x&3)))!=0;
    };
    for (unsigned y=0;y<272;++y) for (unsigned x=0;x<480;++x)
        set_depth(x,y,enabled(x,y)?floor_depth:((y&1)?65535:0));
    const auto guard=vram;
    current=rig;
    Require(shadows.Begin(current),"Missing repeat shadow light");
    for (unsigned i=0;i<257;++i)
        Require(shadows.Cast(square,points,view),"Repeated silhouette missing");
    Require(shadows.Resolve(vram,current) && vram==guard,"Saturated shadow changed the depth surface");
    const auto& repeated=*shadows.mask();
    for (unsigned y=0;y<272;++y) {
        int left=480, last=-1;
        for (int x=0;x<512;++x) {
            const bool projected=x>=132 && x<348 && y>=75 && y<197;
            const bool inside=x>=168 && x<312 && y>=95 && y<177;
            const bool marked=projected && !inside && enabled(x,y);
            Require(repeated.stencil[y*512+x]==(marked?255:0),"Stencil lane, carry or saturation mismatch");
            if (marked) { left=(std::min)(left,x); last=x; }
        }
        const auto& span=repeated.rows[y];
        Require(last<0 ? span.left>=span.right : (span.left==left && span.right==last+1),
                "Incorrect stencil row after sparse depth tests");
    }
    auto bad = square;
    bad.secondaryTriangleRecords.front()[2] = -2;
    Require(shadows.Begin(rig) && !shadows.Cast(bad,points,view), "Invalid adjacency accepted");
    bad = square;
    bad.triangleRecords.back()[1] = 4;
    Require(shadows.Begin(rig) && !shadows.Cast(bad,points,view), "Invalid face accepted");
    bad = square;
    bad.secondaryTriangleRecords.front()[0] = 4;
    Require(shadows.Begin(rig) && !shadows.Cast(bad,points,view), "Invalid vertex accepted");
    auto empty = square;
    empty.secondaryTriangleRecords.clear();
    Require(shadows.Begin(rig) && shadows.Cast(empty,points,view) && !shadows.Resolve(vram,rig) &&
            !shadows.mask() && rig.points.size()==3,"Empty frame inherited the previous mask");
    Require(hits==14542,"Incorrect orthographic coverage");
    std::cout << "Shadow plane pixels=" << hits << " right=" << right << " guards=3 masks=16 repeats=257\n";
}

void CheckHomeBackground(RoomMesh& room, const std::vector<std::pair<unsigned,uint32_t>>& clips) {
    std::shared_ptr<RoomMesh::BackgroundCache> cache;
    constexpr float y = 3.7320508f, x = y*272/480, z = 10500.f/10300.f;
    ViewMatrix camera{x,0,0,0, 0,0,z,1, 0,y,0,0, 0,-980*y,4400*z-2080000.f/10300.f,4400};
    auto active=clips;
    auto rig=room.Lighting(active);
    std::vector<uint8_t> input(2*1024*1024,0);
    unsigned frames=0;
    const auto probe=[&](size_t page) {
        auto expected=input;
        auto actual=input;
        Require(room.Draw(active,shadow_identity,camera,expected,page,&rig) &&
                room.DrawBackground(active,camera,actual,page,rig,cache),
                "Background comparison failed to render");
        Require(actual==expected,"Stale colour or depth from a different background");
        ++frames;
        return actual;
    };
    const auto initial=probe(0);
    Require(initial!=input,"Home comparison drew no geometry");
    probe(surface);
    probe(0);
    probe(surface);
    // Padding must survive a hit just as it survives a normal draw.
    input[surface+4*489+3]=0x9b;
    probe(surface);
    input[2*surface+2*510]=0x7d;
    probe(surface);
    input.assign(input.size(),0);
    probe(0);
    // A placed object can cover a fragment in front of the room.
    const std::size_t center=136*512+240;
    input[2*surface+center*2]=input[2*surface+center*2+1]=255;
    input[center*4+2]=197;
    probe(0);
    input.assign(input.size(),0);
    probe(0);
    camera[12]+=388;
    const auto moved=probe(0);
    Require(moved!=initial,"Camera change did not move the room");
    probe(0);
    probe(surface);
    rig.ambient={0,0,0};
    rig.points.clear();
    Require(probe(0)!=moved,"Light change did not affect the room");
    probe(0);
    probe(surface);
    active.front().second+=6*216000;
    rig=room.Lighting(active);
    probe(0);
    probe(surface);
    probe(0);
    Require(frames==18,"Missing background comparison");
    // A cached opaque page alone would lose the deferred materials. Reuse
    // the same cache first with an external list and then without one.
    for (unsigned sample=0;sample<7;++sample) {
        const auto page=sample%2 ? surface : 0;
        auto expected=input;
        auto actual=input;
        RoomDrawQueue deferred;
        Require(room.Draw(active,shadow_identity,camera,expected,page,&rig),"Home reference draw");
        rig.queue=sample<4 ? &deferred : nullptr;
        Require(room.DrawBackground(active,camera,actual,page,rig,cache),"Home queued background");
        Require(deferred.batches.empty()==(sample>=4),"Lost a cached room layer");
        Require(deferred.Draw(actual,page,nullptr) && actual==expected,"Cached late geometry changed");
        rig.queue=nullptr;
    }
    // Repeat each state across both pages. On the x64 cache path this
    // establishes the key, fills the cache and then replays it twice.
    camera[12]=-950*x;
    const auto queued=[&](unsigned minute,unsigned steps) {
        RoomObjectMotions objects;
        objects.Select(6); // Clip 16 moves node 25 and its translucent child.
        for (unsigned i=0;i<steps;++i) objects.Advance(room);
        active={{4+RoomSolarSeason(11,18),minute*3600u}};
        objects.Append(active);
        auto light=room.Lighting(active);
        std::vector<std::array<float,4>> positions;
        uint64_t image=0;
        for (unsigned sample=0;sample<4;++sample) {
            const auto page=sample%2 ? surface : 0;
            auto expected=input,actual=input;
            RoomDrawQueue direct,deferred;
            light.queue=&direct;
            Require(room.Draw(active,shadow_identity,camera,expected,page,&light) &&
                    !direct.batches.empty(),"Missing reference room layers");
            // Decorations may have queued geometry before the background.
            // Use one real batch as a guard, removing it before compositing.
            const auto prefix=sample%2;
            if (prefix) deferred.batches.push_back(direct.batches.back());
            light.queue=&deferred;
            Require(room.DrawBackground(active,camera,actual,page,light,cache) && actual==expected &&
                    deferred.batches.size()==direct.batches.size()+prefix,"Stale opaque page or queued batch count");
            if (prefix) {
                Require(deferred.batches.front().texture==direct.batches.back().texture &&
                        deferred.batches.front().faces==direct.batches.back().faces,"Lost earlier room batch");
                deferred.batches.erase(deferred.batches.begin());
            }
            for (size_t i=0;i<direct.batches.size();++i) {
                const auto& a=direct.batches[i];
                const auto& b=deferred.batches[i];
                Require(a.layer==b.layer && a.texture==b.texture &&
                        std::equal(a.vertices.begin(),a.vertices.end(),b.vertices.begin(),b.vertices.end(),
                        [](const auto& u,const auto& v) {
                            return u.clip==v.clip && u.color==v.color && u.specular==v.specular;
                        }),"Cached room geometry or lighting is stale");
                if (!sample) positions.push_back(a.vertices.at(0).clip);
            }
            Require(direct.Draw(expected,page,nullptr,4) && deferred.Draw(actual,page,nullptr,4) &&
                    direct.batches.empty() && deferred.batches.empty() && actual==expected,
                    "Cached home layers changed the composite");
            if (!sample) image=Visible(actual,page).hash;
        }
        return std::make_pair(image,positions);
    };
    const auto morning=queued(600,0),noon=queued(720,0),slid=queued(720,70),dusk=queued(990,70);
    Require(morning.first!=noon.first && morning.second==noon.second,
            "The daylight comparison must change RGB at a fixed pose");
    Require(slid.second!=noon.second && dusk.second.size()>slid.second.size(),
            "Missing moving child or dusk layer");
    Require(queued(600,0)==morning,"Revisiting daylight retained the previous layers");
    std::cout<<"Queued home comparisons=20 states=5 pages=2\n";
    std::cout<<"Background frames="<<frames<<" pages=2 bytes="<<input.size()<<"\n";
}
void CheckLampWindow(const RoomMesh& room) {
    constexpr unsigned season=RoomSolarSeason(6,19);
    Require(season==6 && RoomPeriod(season,3,20)==0 && RoomPeriod(season,4,50)==0,
            "Expected both samples in the lamp-on period");
    RoomObjectMotions objects;
    objects.Select(0); // Keep the TV and its own light at a fixed sample.
    for (unsigned i=0;i<18;++i) objects.Advance(room);
    const auto lamp_time=room.Duration(11);
    std::vector<std::pair<unsigned,uint32_t>> lamp{{11,lamp_time}};
    objects.Append(lamp);
    const auto indoor=room.Lighting(lamp);
    const auto view=RoomCamera(-950.f,980.f,30.f);
    std::shared_ptr<RoomMesh::BackgroundCache> cache;
    const auto sample=[&](unsigned minute,size_t page) {
        const auto ticks=minute*3600u;
        const auto active=objects.HomeClips(season,ticks,true,lamp_time);
        auto rig=room.Lighting(active);
        solar_checks::CheckLights(rig,indoor);
        RoomDrawQueue layers;
        rig.queue=&layers;
        std::vector<uint8_t> vram(2*1024*1024);
        Require(room.DrawBackground(active,view,vram,page,rig,cache),"Lamp backdrop draw failed");
        const auto count=layers.batches.size();
        Require(layers.Draw(vram,page,nullptr,4) && layers.batches.empty(),"Lamp layers not drawn");
        return std::make_pair(count,Visible(vram,page).hash);
    };
    const auto night=sample(200,0),dawn=sample(290,surface);
    // Seasonal track 10 fades node 159 and its star child 167 out by 04:40.
    Require(night.first==dawn.first+2 && night.second!=dawn.second,
            "Indoor lamp left the outside view stuck at night");
    std::vector<std::pair<unsigned,uint32_t>> unlit{{4+season,290*3600u}};
    objects.Append(unlit);
    Require(objects.HomeClips(season,290*3600u,false,lamp_time)==unlit,
            "Turning the lamp off changed the seasonal or TV controls");
}

int RoomShadowTests(const std::filesystem::path& game) {
    CheckShadowPlane();
    RoomMesh room;
    std::string error;
    if (!room.Load(game/"assets/game/post-profile/bg_room.bin",error))
        throw std::runtime_error(error);
    const auto season = RoomSolarSeason(11,18);
    const unsigned tick = 11 * 216000 + 32 * 3600;
    const std::vector<std::pair<unsigned,uint32_t>> clips{{4+season,tick},{1,0},{0,0}};
    CheckHomeBackground(room,clips);
    CheckLampWindow(room);
    RoomShadows shadows;
    for (unsigned id = 0; id < 5; ++id) {
        ColdRoomActor actor;
        if (!actor.Load(game,id,RoomPeriod(season,11,32),error)) throw std::runtime_error(error);
        std::vector<uint8_t> last;
        for (unsigned frame = 0; frame <= 350; ++frame) {
            Require(actor.Advance(1440u*30+11*60+32),"Shadow animation stopped");
            if (frame!=104 && frame!=234 && frame!=350) continue;
            const auto eye = std::clamp(actor.position()[0], -950.f, 950.f);
            constexpr float y = 3.7320508f, x = y*272/480, z = 10500.f/10300.f;
            const ViewMatrix camera{x,0,0,0, 0,0,z,1, 0,y,0,0,
                                    -eye*x,-980*y,4400*z-2080000.f/10300.f,4400};
            auto lights = room.Lighting(clips);
            const auto active = lights.points.size();
            Require(active>=2 && !lights.points[0].casts_shadow && lights.points[1].casts_shadow,
                    "Unexpected shadow light in the home rig");
            const auto page = frame==234 ? surface : 0;
            std::vector<uint8_t> vram(2*1024*1024);
            const auto background = [&]{ return room.Draw(clips,shadow_identity,camera,vram,page,&lights); };
            Require(background() && shadows.Begin(lights),"Missing room shadow light");
            lights.shadows = &shadows;
            Require(actor.Draw(camera,vram,page,&lights),"Actor silhouette missing");
            const auto before = vram;
            Require(shadows.Resolve(vram,lights) && vram==before && lights.points.size()+1==active,
                    "No visible shadow plane, relight or depth mismatch");
            const auto& mask = shadows.mask()->stencil;
            Require(!mask.empty() && mask!=last,"Motion retained a stale silhouette");
            last=mask;
            Require(background() && actor.Draw(camera,vram,page,&lights), "Masked draw failed");
            unsigned changed = 0, marked = 0;
            for (std::size_t i=0; i<512*272; ++i) {
                const auto k = page + i*4;
                marked += mask[i]!=0;
                if (before[k]==vram[k] && before[k+1]==vram[k+1] && before[k+2]==vram[k+2]) continue;
                Require(mask[i] && i%512<480,"Relit a pixel outside the stencil");
                for (auto channel : {0,1,2}) Require(vram[k+channel]<=before[k+channel],"Shadow brightened a channel");
                ++changed;
            }
            Require(changed>0 && changed<=marked && marked<480u*272u,"Empty or unbounded shadow");
            for (std::size_t i=0; i<vram.size(); ++i)
                if (i<page || i>=page+surface || (i&3)==3)
                    Require(vram[i]==before[i],"Changed depth, alpha or a different surface");
            std::cout << "Shadow pose actor=" << id << " frame=" << frame << " edges=" << shadows.edges()
                      << " marked=" << marked << " shaded=" << changed << '\n';
        }
    }
    return 0;
}
} // namespace
