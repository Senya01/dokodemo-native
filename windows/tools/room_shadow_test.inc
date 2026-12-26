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
    std::cout << "Shadow plane pixels=" << hits << " right=" << right << " guards=3\n";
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
