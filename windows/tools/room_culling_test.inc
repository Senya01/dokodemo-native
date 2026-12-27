// BOOT 8D2B8 selects the culling state from material bit 0x10.
// Check the projected winding through RoomMesh, independently of RGB.
namespace room_culling_checks {
struct Probe {
    const char* model;
    unsigned node,face;
    int material;
    unsigned flags;
    std::array<std::uint16_t,3> winding;
    bool both;
};

void CheckFace(const std::filesystem::path& path,const Probe& p) {
    using namespace room_emission_checks;
    const auto raw=ReadAsset(path);
    const auto size=Number(raw,8,4);
    Require(Number(raw,0,4)==0x314d5352 && size<=raw.size()-12,"Expected RSM1 mesh");
    const dokodemo::model::Bytes bytes(raw.begin()+12,raw.begin()+12+size);
    const auto dvs=dokodemo::model::parseDvs(bytes);
    const auto& node=dvs.nodes.at(p.node);
    const auto& g=node.geometry;
    Require(node.hasGeometry && g.weightRecords.empty() && g.materialIndex==p.material &&
            dokodemo::model::triangles(g).at(p.face)==p.winding,"Unexpected rigid triangle or winding");
    const auto& m=dvs.materials.at(p.material);
    Require(m.flags==p.flags && !g.rgba.empty() &&
            std::all_of(g.rgba.begin(),g.rgba.end(),[](const auto& c){return c[3]==128;}),
            "Unexpected culling material or vertex opacity");
    RoomMesh mesh;
    std::string error;
    if (!mesh.Load(path,error)) throw std::runtime_error(error);
    const auto basis=FaceView(mesh,node,{p.model,p.node,p.face,p.material,
                                        Number(bytes,m.source.offset+16,4),!m.textures.empty()});
    constexpr Matrix identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    for (bool back:{false,true}) {
        // Rotate around the face centre in unscaled coordinates. Preserve
        // the 1/4 screen scale and narrow clip range of FaceView. The two
        // angles have opposite projected winding and opposite depth slopes.
        auto view=basis;
        const float cosine=back ? -.8f : .8f;
        for (unsigned i=0;i<16;i+=4) {
            view[i]=cosine*basis[i]+.15f*basis[i+2];
            view[i+2]=cosine*basis[i+2]-2.4f*basis[i];
        }
        PixelBuffer vram(2*1024*1024);
        const auto row=[](unsigned y){return 2*surface+2*(512*y+232);};
        // A nearer occluder protects the upper half. The lower half has
        // a distant nonzero depth so a cleared surface cannot pass either.
        for (unsigned y=132;y<140;++y)
            std::fill_n(vram.begin()+row(y),32,std::uint8_t(y<136 ? 0xcc : 0x11));
        Require(mesh.Draw({},identity,view,vram,0),"Cannot draw culling sample");
        for (unsigned y=132;y<140;++y) for (unsigned x=0;x<16;++x) {
            const auto depth=Number(vram,row(y)+2*x,2);
            if (y<136) {
                Require(depth==0xcccc,"Face overwrote nearer depth");
            } else if (back && !p.both) {
                Require(depth==0x1111,"Single-sided material drew its back face");
            } else {
                // On the source plane z=0. After rotation z' = +/-3*x'
                // in clip space. Allow for float cancellation in large rooms.
                const float clipX=(float(x)-7.5f)/240.f;
                const float expected=32767.5f*(1.f+(back ? -3.f : 3.f)*clipX);
                Require(std::abs(float(depth)-expected)<160.f,
                        back ? "Missing or incorrect back depth" : "Missing or incorrect front depth");
            }
        }
    }
}
} // namespace room_culling_checks

int CheckRoomCulling(const std::filesystem::path& game) {
    constexpr room_culling_checks::Probe probes[]{
        {"gift-77",1,9,0,0x10,{17,18,16},true},
        {"gift-113",6,26,5,0x10,{51,52,50},true},
        {"gift-84",4,53,0,0x11,{51,37,50},true},
        {"gift-20",2,0,1,0x210,{6,8,9},true},
        {"bg_room",43,41,52,0x10,{6,9,4},true},
        {"gift-112",1,8,0,0,{12,8,14},false},
        {"gift-112",5,4,3,1,{10,4,9},false},
        {"bg_room",6,4,4,0,{10,7,6},false},
        {"destination-87",174,28,28,0x80,{34,0,32},false},
    };
    unsigned both=0,controls=0;
    for (const auto& p:probes) {
        const std::string name=p.model;
        try {
            room_culling_checks::CheckFace(game/"assets/game/post-profile"/(name+".bin"),p);
        } catch (const std::exception& e) {
            throw std::runtime_error(name+" node "+std::to_string(p.node)+" face "+
                                     std::to_string(p.face)+" failed. "+e.what());
        }
        if (p.both) ++both;
        else ++controls;
    }
    Require(both==5 && controls==4,"Incomplete culling coverage");
    std::cout << "DVS culling double-sided=" << both << " controls=" << controls
              << " views=" << 2*(both+controls) << '\n';
    return 0;
}
