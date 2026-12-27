namespace room_reflection_checks {
using namespace room_emission_checks;
using Rgb=std::array<unsigned,3>;
constexpr Matrix identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

// Read the decoded level zero from this mesh's RSM1. Names can recur
// in other bundles with different image data.
Rgb FilterMap(const PixelBuffer& raw,const std::string& name,unsigned repeat,const Point& normal) {
    std::size_t at=12+Number(raw,8,4);
    const auto word=[&](){const auto n=Number(raw,at,4); at+=4; return n;};
    const auto block=[&](){
        const auto size=word();
        Require(size<=raw.size()-at,"Truncated RSM1 block");
        at+=size;
        return at-size;
    };
    for (unsigned i=Number(raw,4,4);i;--i) block();
    for (unsigned i=word();i;--i) {
        const auto start=block();
        const std::string key(raw.begin()+start,raw.begin()+at);
        const auto w=word(),h=word();
        const auto image=block();
        if (key!=name) continue;
        Require(w && h && w<=1024 && h<=1024 && at-image==4*w*h,"Invalid reflection map");
        const float u=(1+normal[0])*.5f*w-.5f,v=(1+normal[2])*.5f*h-.5f;
        const int x=int(std::floor(u)),y=int(std::floor(v));
        const auto index=[](int j,int size,bool wrap){
            return wrap ? (j+size)%size : std::clamp(j,0,size-1);
        };
        Rgb result{};
        for (unsigned c=0;c<3;++c) {
            const auto texel=[&](int a,int b){
                const auto col=index(a,int(w),repeat&1),row=index(b,int(h),repeat&2);
                return float(raw.at(image+4*(row*w+col)+c));
            };
            const auto line=[&](int b){return texel(x,b)+(u-x)*(texel(x+1,b)-texel(x,b));};
            result[c]=unsigned(std::lround(line(y)+(v-y)*(line(y+1)-line(y))));
        }
        return result;
    }
    throw std::runtime_error("Missing mesh reflection map");
}

void Check(const std::filesystem::path& game,const Sample& s,const Matrix& root,
           unsigned strength,unsigned repeat,bool illuminate=false) {
    const auto path=game/"assets/game/post-profile"/(std::string(s.model)+".bin");
    const auto raw=ReadAsset(path);
    const auto size=Number(raw,8,4);
    Require(Number(raw,0,4)==0x314d5352 && size<=raw.size()-12,"Expected RSM1 mesh");
    const dokodemo::model::Bytes bytes(raw.begin()+12,raw.begin()+12+size);
    const auto dvs=dokodemo::model::parseDvs(bytes);
    const auto& node=dvs.nodes.at(s.node);
    const auto& g=node.geometry;
    const auto& m=dvs.materials.at(s.material);
    Require(node.hasGeometry && g.materialIndex==s.material && g.weightRecords.empty() &&
            Number(bytes,m.source.offset+16,4)==s.emission && !(s.emission&0xffffffu) &&
            !Number(bytes,m.source.offset+20,2),"Expected rigid surface without emission or gloss");
    Require(m.textures.size()==(s.textured ? 2u : 1u) && m.textures.back().roleBit==2 &&
            (!s.textured || m.textures.front().roleBit==1),"Unexpected reflection layers");
    const auto& ref=m.textures.back();
    const auto tag=Number(bytes,ref.source.offset,4);
    Require((tag&65535)==strength && ((tag>>16)&255)==1 && ((tag>>24)&3)==repeat,
            "Unexpected reflection strength or sampler");
    const auto tri=dokodemo::model::triangles(g).at(s.face);
    const auto n=g.normals.at(tri[0]);
    Require(g.normals.at(tri[1])==n && g.normals.at(tri[2])==n && !g.rgba.empty() &&
            std::all_of(g.rgba.begin(),g.rgba.end(),[&](const auto& ink){
                return ink[3]==128 && (!illuminate || ink==g.rgba.front());
            }),"Expected constant face normal and opaque vertices");
    RoomMesh mesh;
    std::string error;
    if (!mesh.Load(path,error)) throw std::runtime_error(error);
    Matrix world{};
    Require(mesh.NodeWorld(s.node,{},world),"Missing reflection transform");
    const auto direction=[](const auto& m,const Point& v){
        Point out{};
        for (unsigned i=0;i<3;++i) out[i]=m[i]*v[0]+m[i+4]*v[1]+m[i+8]*v[2];
        return out;
    };
    Point normal{float(n[0]),float(n[1]),float(n[2])};
    if (!node.optionalMatrix.empty()) normal=direction(node.optionalMatrix,normal);
    normal=Unit(direction(root,direction(world,normal)));
    const auto texel=FilterMap(raw,ref.name,repeat,normal);
    const auto weight=std::min(128u,strength)*255/128;
    RoomLighting lights{};
    Rgb expected{};
    // In darkness both the plain and the textured first pass are black.
    // Four distant lights on the normal give gift 65 a constant diffuse
    // base after truncation. Only its red sum should saturate.
    constexpr Rgb color{239,113,37};
    if (illuminate) {
        Require(!s.textured && normal[1]<-.99999f,"Unexpected lit reflection face");
        lights.points.assign(4,{{0,-1000000,0},{float(color[0]),float(color[1]),float(color[2])}});
    }
    for (unsigned c=0;c<3;++c) {
        const auto base=illuminate ? g.rgba.front()[c]*4*color[c]/255 : 0u;
        const auto add=(texel[c]*weight+127)/255;
        Require(add && (!illuminate || ((base+add>255)==(c==0))),"Weak reflection sample");
        expected[c]=std::min(255u,base+add);
    }
    // Undo the rigid root rotation in the camera only. Screen coverage
    // stays fixed while GE uses the rotated world normal for the second pass.
    const auto view=FaceView(mesh,node,s);
    auto camera=view;
    for (unsigned i=0;i<3;++i) for (unsigned j=0;j<3;++j)
        camera[4*i+j]=view[j]*root[i]+view[4+j]*root[4+i]+view[8+j]*root[8+i];
    PixelBuffer out(2*1024*1024);
    Require(mesh.Draw({},root,camera,out,0,&lights),"Cannot draw reflection");
    for (unsigned y=132;y<140;++y) for (unsigned x=236;x<244;++x) {
        const auto pixel=512*y+x;
        const auto depth=Number(out,2*surface+2*pixel,2);
        if (!(m.flags&0x100)) Require(depth>32600 && depth<32936,"Missing opaque reflection surface");
        for (unsigned c=0;c<3;++c) if (out[4*pixel+c]!=expected[c])
            throw std::runtime_error(std::string(s.model)+" reflection channel "+std::to_string(c)+
                " expected "+std::to_string(expected[c])+" got "+std::to_string(out[4*pixel+c]));
    }
}
} // namespace room_reflection_checks

int CheckRoomReflections(const std::filesystem::path& game) {
    using namespace room_reflection_checks;
    constexpr Sample gift{"gift-65",3,0,2,0x80000000,false};
    constexpr Matrix turn{.8f,-.6f,0,0, .6f,.8f,0,0, 0,0,1,0, 0,0,0,1};
    constexpr Matrix east{0,1,0,0, -1,0,0,0, 0,0,1,0, 0,0,0,1};
    constexpr Matrix up{1,0,0,0, 0,0,-1,0, 0,1,0,0, 0,0,0,1};
    Check(game,gift,identity,38,3);
    Check(game,gift,identity,38,3,true);
    Check(game,gift,turn,38,3);
    Check(game,gift,east,38,3);
    Check(game,{"bg_room",30,2,34,0,true},up,64,3);
    Check(game,{"gift-59",5,54,3,0,false},identity,128,0);
    std::cout << "DVS reflections models=3 views=6 pixels=384\n";
    return 0;
}
