// Material choices follow BOOT 8D2E0..8D434. Every packaged additive
// material also has bit 0x100. No material is modified to separate them.
namespace room_additive_checks {
using namespace room_emission_checks;
using dokodemo::gameplay::RoomBlendHistory;
enum class Mode { Add, Over, Opaque };
struct Probe {
    const char* model;
    unsigned node,face;
    int material;
    unsigned flags,alpha;
    Mode mode;
};
struct Counts { unsigned added=0,over=0,written=0,blocked=0; };

void CheckSurface(const std::filesystem::path& game,const Probe& p,Counts& counts) {
    const auto path=game/"assets/game/post-profile"/(std::string(p.model)+".bin");
    const auto raw=ReadAsset(path);
    const auto size=Number(raw,8,4);
    Require(Number(raw,0,4)==0x314d5352 && size<=raw.size()-12,"Expected RSM1 mesh");
    const dokodemo::model::Bytes bytes(raw.begin()+12,raw.begin()+12+size);
    const auto dvs=dokodemo::model::parseDvs(bytes);
    const auto& node=dvs.nodes.at(p.node);
    const auto& g=node.geometry;
    const auto& m=dvs.materials.at(p.material);
    Require(node.hasGeometry && g.materialIndex==p.material && g.weightRecords.empty() &&
            m.flags==p.flags && m.textures.size()==1 && m.textures.front().roleBit==1 &&
            !Number(bytes,m.source.offset+16,3),"Unexpected blend material");
    const auto tri=dokodemo::model::triangles(g).at(p.face);
    float u=0,v=0;
    for (auto index:tri) {
        const auto& ink=g.rgba.at(g.rgba.size()==1 ? 0 : index);
        Require(ink==std::array<std::uint8_t,4>{128,128,128,128},"Expected neutral triangle");
        u+=g.uv.at(index).x;
        v+=g.uv.at(index).y;
    }
    // At these face centres all 8x8 samples round to the same RGBA.
    // Recover RGB from the original map. FilterMap expects 2*UV-1 in XZ.
    // The independently measured filtered alpha is pinned in the probe.
    const auto& ref=m.textures.front();
    const auto axes=Number(bytes,ref.source.offset+3,1)&3;
    const auto src=room_reflection_checks::FilterMap(raw,ref.name,axes,{2*u/3-1,0,2*v/3-1});
    Require(p.alpha && *std::max_element(src.begin(),src.end())>16,"Empty blend source");

    RoomMesh mesh;
    std::string error;
    if (!mesh.Load(path,error)) throw std::runtime_error(error);
    auto view=FaceView(mesh,node,{p.model,p.node,p.face,p.material,0,true});
    RoomBlendHistory history;
    RoomLighting lights{};
    lights.ambient={255,255,255};
    lights.history=&history;
    PixelBuffer out(2*1024*1024);
    const auto pixel=[](unsigned i){return (132+i/8)*512+236+i%8;};
    const auto background=[](unsigned i){
        return i%8<4 ? std::array<unsigned,3>{13,29,53} : std::array<unsigned,3>{247,239,251};
    };
    // Top half behind a nearer occluder, bottom half in front of a
    // nonempty destination. Keep destination alpha distinct from both.
    std::array<unsigned,64> depth{};
    for (unsigned i=0;i<64;++i) {
        const auto at=pixel(i);
        const auto rgb=background(i);
        for (unsigned c=0;c<3;++c) out[4*at+c]=std::uint8_t(rgb[c]);
        out[4*at+3]=93;
        depth[i]=i<32 ? 0xcccc : 0x1111;
        out[2*surface+2*at]=out[2*surface+2*at+1]=std::uint8_t(depth[i]&255);
    }
    const bool add=p.mode==Mode::Add,write=p.mode==Mode::Opaque;
    bool saturated=false,accumulated=false;
    for (unsigned pass=0;pass<2;++pass) {
        // The second draw is farther away. It must still reach a surface
        // with masked depth writes, and fail behind the opaque control.
        if (pass) view[14]+=.25f;
        history.fragments.clear();
        Require(mesh.Draw({},room_reflection_checks::identity,view,out,0,&lights),"Blend draw failed");
        std::array<bool,64> seen{};
        for (const auto& f:history.fragments) {
            const auto x=f.pixel%512,y=f.pixel/512;
            if (x<236 || x>=244 || y<132 || y>=140) continue;
            const auto i=(y-132)*8+x-236;
            Require(!seen[i] && f.write_depth==write && (f.rgba>>24)==p.alpha &&
                    std::abs(int(f.depth)-(pass ? 24576 : 32768))<192,"Unexpected blend fragment");
            for (unsigned c=0;c<3;++c)
                Require(((f.rgba>>(8*c))&255)==src[c],"Source disagrees with mesh texture");
            seen[i]=true;
            if (write) depth[i]=f.depth;
        }
        for (unsigned i=0;i<64;++i) {
            const auto at=pixel(i);
            Require(seen[i]==(i>=32 && !(write && pass)),"Wrong depth acceptance");
            Require(Number(out,2*surface+2*at,2)==depth[i] && out[4*at+3]==93,
                    "Incorrect depth write or changed destination alpha");
            auto rgb=background(i);
            const auto draws=i<32 ? 0u : write ? 1u : pass+1;
            for (unsigned c=0;c<3;++c) {
                for (unsigned j=0;j<draws;++j) {
                    const auto value=(src[c]*p.alpha+rgb[c]*(add ? 255u : 255u-p.alpha)+127)/255;
                    saturated|=value>255;
                    accumulated|=j && value>rgb[c] && value<255;
                    rgb[c]=std::min(255u,value);
                }
                Require(out[4*at+c]==rgb[c],"Incorrect colour on overlapping surfaces");
            }
            if (!seen[i]) ++counts.blocked;
            else if (write) ++counts.written;
            else if (add) ++counts.added;
            else ++counts.over;
        }
    }
    Require(!add || (saturated && accumulated),"Missing saturated or incremental additive sample");
}
} // namespace room_additive_checks

int CheckRoomAdditive(const std::filesystem::path& game) {
    using namespace room_additive_checks;
    constexpr Probe probes[]{
        {"destination-87",96,0,17,0x121,108,Mode::Add},
        {"destination-48",141,44,30,0x121,255,Mode::Add},
        {"destination-72",141,13,12,0x131,37,Mode::Add},
        {"destination-71",182,21,59,0x111,171,Mode::Over},
        {"bg_room",82,15,0,0x101,255,Mode::Over},
        {"gift-23",1,0,0,0x001,255,Mode::Opaque},
    };
    Counts counts;
    for (const auto& p:probes) {
        try {
            CheckSurface(game,p,counts);
        } catch (const std::exception& e) {
            throw std::runtime_error(std::string(p.model)+" node "+std::to_string(p.node)+
                                     " face "+std::to_string(p.face)+" failed. "+e.what());
        }
    }
    Require(counts.added==192 && counts.over==128 && counts.written==32 && counts.blocked==416,
            "Incomplete additive and depth coverage");
    std::cout << "DVS blending additive=" << counts.added << " over=" << counts.over
              << " depth-writes=" << counts.written << " rejected=" << counts.blocked << '\n';
    return 0;
}
