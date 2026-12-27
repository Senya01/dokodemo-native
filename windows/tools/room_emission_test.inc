// Compare the active renderer against the original DVS material colour.
// No model data is patched. Each sample is on a real opaque triangle.
namespace room_emission_checks {
using dokodemo::gameplay::RoomLighting;
using dokodemo::gameplay::RoomMesh;
using gift_catalogue_checks::Number;
using gift_catalogue_checks::ReadAsset;
using PixelBuffer=std::vector<std::uint8_t>;
using Matrix=std::array<float,16>;
using Point=std::array<float,3>;

struct Sample {
    const char* model;
    unsigned node,face;
    int material;
    unsigned emission;
    bool textured;
    bool lit=true;
};

Point Sub(const Point& a,const Point& b) {
    return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};
}
Point Cross(const Point& a,const Point& b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
Point Unit(Point p) {
    const float length=std::sqrt(p[0]*p[0]+p[1]*p[1]+p[2]*p[2]);
    Require(length>0,"Degenerate material sample");
    for (auto& c:p) c/=length;
    return p;
}

Matrix FaceView(const RoomMesh& mesh,const dokodemo::model::Node& node,const Sample& sample) {
    Matrix world{};
    Require(mesh.NodeWorld(sample.node,{},world),"Missing material transform");
    const auto apply=[](const auto& m,const Point& p) {
        Point out{};
        for (unsigned r=0;r<3;++r) out[r]=m[r]*p[0]+m[4+r]*p[1]+m[8+r]*p[2]+m[12+r];
        return out;
    };
    const auto face=dokodemo::model::triangles(node.geometry).at(sample.face);
    const auto vertex=[&](unsigned index) {
        const auto v=node.geometry.positions.at(face[index]);
        Point p{v.x,v.y,v.z};
        if (!node.optionalMatrix.empty()) p=apply(node.optionalMatrix,p);
        return apply(world,p);
    };
    // Centre an orthographic view on the face. The narrow depth range
    // excludes other surfaces in front of the sample, including room walls.
    const auto a=vertex(0), b=vertex(1), c=vertex(2);
    const auto u=Unit(Sub(b,a)), normal=Unit(Cross(u,Sub(c,a))), v=Cross(normal,u);
    Matrix view{};
    view[15]=1;
    for (unsigned axis=0;axis<3;++axis) {
        const auto centre=(a[axis]+b[axis]+c[axis])/3.f;
        view[4*axis]=u[axis]*.25f;
        view[4*axis+1]=v[axis]*.25f;
        view[4*axis+2]=normal[axis];
        for (unsigned r=0;r<3;++r) view[12+r]-=centre*view[4*axis+r];
    }
    return view;
}

void CheckSample(const std::filesystem::path& path,const Sample& sample) {
    const auto raw=ReadAsset(path);
    const auto size=Number(raw,8,4);
    Require(Number(raw,0,4)==0x314d5352 && size<=raw.size()-12,"Expected RSM1 mesh");
    const dokodemo::model::Bytes bytes(raw.begin()+12,raw.begin()+12+size);
    const auto dvs=dokodemo::model::parseDvs(bytes);
    const auto& node=dvs.nodes.at(sample.node);
    const auto& g=node.geometry;
    Require(node.hasGeometry && g.materialIndex==sample.material && g.weightRecords.empty() &&
            g.normals.empty()!=sample.lit && !g.rgba.empty(),"Unexpected sample geometry");
    const auto& material=dvs.materials.at(g.materialIndex);
    Require(sample.textured ? material.textures.size()==1 && material.textures.front().roleBit==1
                            : material.textures.empty(),"Expected an isolated material");
    // 7E0E4 loads the original word. 8DAFC..8DB18 emits the low 24 bits
    // as GE material emission, independently of vertex and texture alpha.
    const auto word=Number(bytes,material.source.offset+16,4);
    Require(word==sample.emission,"Unexpected DVS emission word");
    const auto ink=g.rgba.front();
    Require(ink[3]==128 && std::all_of(g.rgba.begin(),g.rgba.end(),[&](const auto& c){return c==ink;}),
            "Sample needs a single opaque vertex colour");
    if (sample.textured)
        Require(ink[0]==128 && ink[1]==128 && ink[2]==128,"Expected neutral vertex colour for a texture");

    RoomMesh mesh;
    std::string error;
    if (!mesh.Load(path,error)) throw std::runtime_error(error);
    const auto view=FaceView(mesh,node,sample);
    constexpr Matrix identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    const auto render=[&](const RoomLighting* lights) {
        PixelBuffer out(2*1024*1024);
        Require(mesh.Draw({},identity,view,out,0,lights),"Cannot render DVS surface");
        return out;
    };
    const RoomLighting dark{};
    RoomLighting coloured;
    coloured.ambient={17,93,218};
    const auto original=render(nullptr), zero=render(&dark), lit=render(&coloured);
    bool nonblack=false,emitted=false;
    for (unsigned y=132;y<140;++y) for (unsigned x=236;x<244;++x) {
        const auto pixel=512*y+x;
        const auto z=2*surface+2*pixel;
        const auto depth=Number(original,z,2);
        Require(depth>32600 && depth<32936 && Number(zero,z,2)==depth && Number(lit,z,2)==depth,
                "Surface is missing, occluded or moved with lighting");
        for (unsigned c=0;c<3;++c) {
            const unsigned p=4*pixel+c;
            nonblack|=original[p]!=0;
            if (!sample.lit) {
                Require(zero[p]==original[p] && lit[p]==original[p],"Lighting changed an unlit surface");
                continue;
            }
            emitted|=zero[p]!=0;
            // With lighting disabled the white vertex colour gives the
            // actual filtered texel. Untinted geometry instead has no map.
            const unsigned texel=sample.textured ? original[p] : 255u;
            const unsigned base=sample.textured ? 255u : ink[c];
            if (!sample.textured) Require(original[p]==base,"Unlit vertex colour changed");
            const auto expected=[&](unsigned ambient) {
                const auto emission=(word>>(8*c))&255u;
                const auto brightness=std::min(255u,emission+base*ambient/255u);
                return (texel*brightness+127u)/255u;
            };
            Require(zero[p]==expected(0) && lit[p]==expected(unsigned(coloured.ambient[c])),
                    "Incorrect emission, ambient contribution or texture modulation");
        }
    }
    Require(nonblack && emitted==bool(word&0xffffffu),"Empty reference or wrong emission state");
}
} // namespace room_emission_checks

int CheckRoomEmission(const std::filesystem::path& game) {
    using namespace room_emission_checks;
    constexpr Sample samples[]{
        {"gift-20",2,0,1,0x80313131,false},
        {"gift-46",4,42,3,0x80808080,true},
        {"gift-55",1,12,0,0x80b4b4b4,true},
        {"gift-79",2,11,1,0x80808080,true},
        {"gift-84",4,53,0,0x80808080,true},
        {"gift-95",2,10,0,0x800e0e0e,false},
        {"gift-112",5,16,3,0x80202020,true},
        {"gift-164",3,54,0,0x80404040,true},
        {"gift-165",4,3,0,0x80808080,true},
        {"gift-165",6,2,1,0x80404040,true},
        {"bg_room",64,0,72,0x80808080,true},
        {"bg_room",68,0,74,0x80808080,true},
        {"bg_room",118,1,73,0x80808080,false},
        {"bg_room",142,2,60,0x80313131,false},
        {"bg_room",161,24,61,0x803b3b3b,false},
        // Zero RGB also covers a nonzero high byte and adjacent materials
        // in models with emission. The final surface has no lighting normals.
        {"gift-23",1,0,0,0x80000000,true},
        {"gift-79",1,111,0,0,true},
        {"gift-112",1,12,0,0,false},
        {"bg_room",6,4,4,0,false},
        {"gift-78",1,1,0,0,true,false},
    };
    std::set<std::string> gifts;
    unsigned emitters=0,background=0,controls=0;
    for (const auto& sample:samples) {
        const std::string name=sample.model;
        try {
            CheckSample(game/"assets/game/post-profile"/(name+".bin"),sample);
        } catch (const std::exception& e) {
            throw std::runtime_error(name+" material "+std::to_string(sample.material)+" failed. "+e.what());
        }
        if (!(sample.emission&0xffffffu)) ++controls;
        else if (name=="bg_room") ++background;
        else { gifts.insert(name); ++emitters; }
    }
    Require(gifts.size()==9 && emitters==10 && background==5 && controls==5,"Incomplete emission coverage");
    std::cout << "DVS emission gifts=" << gifts.size() << " materials=" << emitters
              << " background=" << background << " controls=" << controls << '\n';
    return 0;
}
