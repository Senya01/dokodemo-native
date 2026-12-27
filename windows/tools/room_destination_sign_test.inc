namespace travel_signs {
using namespace dokodemo::gameplay;
using Fields=std::array<std::optional<std::string>,8>;
struct Layout { unsigned whole, letters; };
// A whole label uses one variable-length board. A letter board occupies
// one scene node and disappears when the string is too short.
constexpr Layout layouts[]={{},{6,0},{8,4},{3,0},{4,8},{4,0},{8,0},{7,0},{5,0},{5,7},
                             {7,0},{3,0},{3,0},{5,0},{6,0},{4,0},{8,0},{6,0},{5,0},{3,0}};

template<class Scene>
void Check(Scene& scene,const std::filesystem::path& dir,unsigned place,unsigned variant) {
    const auto model=30+place*3+variant;
    const auto [whole,letters]=layouts[place];
    Require(scene.resource()==model,"Unexpected sign model");
    const unsigned hour=variant==0 ? 2 : variant==1 ? 11 : 17;
    RoomLighting light;
    Require(scene.PrepareFrame(RoomSolarSeason(11,18),hour*216000,light),"Missing sign light");
    const auto page=variant==1 ? surface : 0;
    DestinationSigns first,second,shorter;
    std::string error;
    const auto bind=[&](DestinationSigns& group,const Fields& labels,unsigned n) {
        if (!group.Load(dir,model,labels,error)) throw std::runtime_error(error);
        Require(group.count()==n,"Incorrect number of live destination signs");
    };
    Fields a,b;
    a.fill("ABCDEFGH");
    b.fill("12345678");
    bind(first,a,whole+letters);
    bind(second,b,whole+letters);
    Fields sample;
    bind(shorter,sample,whole+std::min(letters,2u));
    sample.fill("");
    bind(shorter,sample,0);
    for (unsigned length=1;length<=8;++length) {
        sample.fill(std::string(length,'A'));
        bind(shorter,sample,whole+std::min(letters,length));
    }
    sample.fill(std::string("\x85\x40",2));
    bind(shorter,sample,whole+(letters!=0));
    sample.fill(std::string("\x82",1));
    Require(!shorter.Load(dir,model,sample,error) && shorter.count()==whole+(letters!=0),
            "Truncated sign text changed the prior signs");
    sample.fill("ABCDEFGHI");
    bind(shorter,sample,whole+letters);
    unsigned visible=0,different=0;
    for (const float eye : {0.f,-950.f,950.f}) {
        constexpr float y=3.7320508f,x=y*272/480,z=10500.f/10300.f;
        const ViewMatrix camera{x,0,0,0, 0,0,z,1, 0,y,0,0,
                                -eye*x,-980*y,4400*z-2080000.f/10300.f,4400};
        std::vector<std::uint8_t> vram(2*1024*1024);
        Require(scene.Draw(camera,vram,page,light),"Missing sign background");
        const auto draw=[&](const DestinationSigns& group) {
            auto result=vram;
            Require(group.Draw(scene.Background(),scene.main_clips(),camera,light,result,page),
                    "Missing sign panel");
            Require(std::equal(result.begin()+surface-page,result.begin()+2*surface-page,
                               vram.begin()+surface-page),"Signs touched the other page");
            for (unsigned row=0;row<272;++row) {
                const auto k=page+row*2048;
                Require(std::equal(result.begin()+k+1920,result.begin()+k+2048,vram.begin()+k+1920),
                        "Signs touched the stride padding");
            }
            return result;
        };
        auto left=draw(first),right=draw(second);
        Require(draw(shorter)==left,"Sign did not stop at eight characters");
        for (std::size_t k=page;k<page+surface;k+=4) {
            visible+=!std::equal(left.begin()+k,left.begin()+k+3,vram.begin()+k);
            different+=!std::equal(left.begin()+k,left.begin()+k+3,right.begin()+k);
        }
    }
    Require(visible>0 && different>0,"Sign text did not affect the rendered scene");
    std::cout << "Travel signs resource=" << model << " boards=" << whole << " letters=" << letters
              << " visible=" << visible << " changed=" << different << std::endl;
}
int Verify(const std::filesystem::path& game) {
    const auto media=game/"assets/game/post-profile";
    std::string error;
    constexpr unsigned periods[]={5,2,3};
    for (unsigned place=1;place<=19;++place) for (unsigned v=0;v<3;++v) {
        if (place==12) {
            RoofScene scene;
            dokodemo::recovered::RngNativeOwner rng;
            rng.ApplyInitializerTimeT32(168,1,"Controlled roof attachment test");
            if (!scene.Load(media,periods[v],rng,error)) throw std::runtime_error(error);
            Check(scene,media,place,v);
        } else {
            OutingScene scene;
            if (!scene.Load(media,place,periods[v],error)) throw std::runtime_error(error);
            Check(scene,media,place,v);
        }
    }
    return 0;
}
} // namespace travel_signs
