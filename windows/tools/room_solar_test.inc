// BOOT 709C, 7398 and 4848. Keep the boundaries independent of the
// production formula. The packer checks each pair of source hour/minute fields.
namespace solar_test {
using namespace dokodemo::gameplay;
constexpr unsigned starts[7][7]{
    {0,240,360,600,930,1080,1440}, {0,230,350,600,940,1090,1440},
    {0,220,340,600,950,1100,1440}, {0,210,330,600,960,1110,1440},
    {0,200,320,600,970,1120,1440}, {0,190,310,600,980,1130,1440},
    {0,180,300,600,990,1140,1440}};
constexpr unsigned periods[]{5,0,1,2,3,4};
constexpr unsigned variants[]{0,0,1,1,2,0};

void CheckClock() {
    constexpr unsigned before[]{0,1,2,3,4,5,6,5,4,3,2,1};
    for (unsigned month=1;month<=12;++month)
        Require(RoomSolarSeason(month,6)==before[month-1] && RoomSolarSeason(month,7)==before[month%12],
                "Wrong track across the seventh of the month");
    unsigned minutes=0;
    for (unsigned season=0;season<7;++season)
        for (unsigned slot=0;slot<6;++slot)
            for (unsigned time=starts[season][slot];time<starts[season][slot+1];++time) {
                Require(RoomPeriod(season,time/60,time%60)==periods[slot],"Wrong room period");
                ++minutes;
            }
    Require(minutes==10080,"Incomplete solar clock matrix");
    std::cout<<"Solar clock changeovers 12 minutes "<<minutes<<'\n';
}

void CheckLights(const RoomLighting& image,const RoomLighting& reference) {
    auto finite=[](const auto& values) {
        return std::all_of(values.begin(),values.end(),[](float v){return std::isfinite(v);});
    };
    Require(finite(image.ambient) && image.ambient==reference.ambient &&
            image.points.size()==reference.points.size(),"Unexpected ambient or active lamp count");
    for (std::size_t i=0;i<image.points.size();++i) {
        const auto& a=image.points[i];
        const auto& b=reference.points[i];
        Require(finite(a.position) && finite(a.color) && finite(a.spot_direction) &&
                std::isfinite(a.spot_exponent) && std::isfinite(a.quadratic_attenuation) &&
                a.position==b.position && a.color==b.color && a.spot_direction==b.spot_direction &&
                a.spot_exponent==b.spot_exponent && a.quadratic_attenuation==b.quadratic_attenuation,
                "Unexpected scene light transform or intensity");
    }
}

// Read the controller recipe independently. Some night models have only
// motions and must never treat motion zero as a seasonal light.
struct Tracks {
    unsigned first=0, count=0, loops=0;
    std::vector<std::pair<unsigned,std::uint32_t>> clips;
    Tracks(const std::filesystem::path& media,unsigned resource) {
        if (resource>=66 && resource<=68) {
            first=7;
            return;
        }
        const unsigned ordinal=resource-33-(resource>68?3:0);
        std::ifstream input(media/"destination-controls.bin",std::ios::binary);
        input.seekg(4+20*ordinal);
        Require(input.get()==int(resource),"Unexpected seasonal model order");
        first=input.get();
        count=input.get();
        loops=input.get();
        const bool fixed=resource==39 || (resource>=51 && resource<=54);
        Require(first==(fixed?0u:7u) && count<=4 && loops<(1u<<count),"Invalid solar recipe");
        for (unsigned i=0;i<count;++i) clips.emplace_back(first+i,0);
    }
    void Verify(const RoomMesh& mesh,const RoofScene* roof,const RoomLighting& lights,
                unsigned season,std::uint32_t ticks) {
        if (roof) {
            // The chosen roof auxiliary motions have their own random start phase.
            clips=roof->main_clips();
            Require(!clips.empty() && clips.back().first==season && clips.back().second==ticks,
                    "Roof did not bind the selected solar track");
            clips.pop_back();
        }
        if (first) clips.emplace_back(season,ticks);
        CheckLights(lights,mesh.Lighting(clips));
        if (first) clips.pop_back();
        for (unsigned i=0;i<count;++i) {
            auto& time=clips[i].second;
            const auto length=mesh.Duration(first+i);
            if ((loops&(1u<<i)) && time==length) time=0;
            time=std::min(time+160,length);
        }
    }
};

template<class Scene>
unsigned CheckScene(Scene& model,const RoofScene* roof,const std::filesystem::path& media,
                    unsigned place,unsigned slot,std::vector<std::uint8_t>& vram) {
    const unsigned resource=30+place*3+variants[slot];
    Require(model.resource()==resource,"Wrong model at the period boundary");
    Tracks tracks(media,resource);
    constexpr float near_z=100.f,far_z=10400.f;
    const float fy=1.f/std::tan(30.f*3.14159265358979323846f/360.f),fx=fy*272.f/480.f;
    const float z_scale=(far_z+near_z)/(far_z-near_z),z_shift=-2.f*far_z*near_z/(far_z-near_z);
    const std::array<float,16> camera{fx,0,0,0, 0,0,z_scale,1, 0,fy,0,0,
        0,-980.f*fy,4400.f*z_scale+z_shift,4400.f};
    unsigned samples=0;
    for (unsigned row=0;row<7;++row) {
        for (unsigned edge=0;edge<2;++edge) {
            const unsigned minute=starts[row][slot+edge]-edge;
            const auto ticks=minute*3600u;
            const auto front=edge*surface,back=surface-front;
            std::fill(vram.begin()+front,vram.begin()+front+surface,0);
            // PostProfile::Draw clears the shared depth surface before each scene.
            std::fill(vram.begin()+2*surface,vram.end(),0);
            std::fill(vram.begin()+back,vram.begin()+back+surface,0x55);
            bool changed=false;
            RoomLighting light;
            if (!model.Draw(camera,row,ticks,vram,front,light,&changed) || !changed ||
                !Visible(vram,front).visible)
                throw std::runtime_error("No visible destination "+std::to_string(resource)+
                                         " track "+std::to_string(row)+" at minute "+std::to_string(minute));
            Require(std::all_of(vram.begin()+back,vram.begin()+back+surface,
                                [](auto byte){return byte==0x55;}),"Draw wrote into the other surface");
            tracks.Verify(model.Background(),roof,light,row,ticks);
            ++samples;
        }
    }
    std::cout<<"Solar scene "<<place<<" period "<<periods[slot]<<" resource "<<resource
             <<" tracks "<<tracks.first<<" samples "<<samples<<'\n';
    return samples;
}
} // namespace solar_test

int CheckDestinationSeasons(const std::filesystem::path& game) {
    using namespace solar_test;
    CheckClock();
    const auto media=game/"assets/game/post-profile";
    std::vector<std::uint8_t> vram(surface*2+surface/2);
    unsigned samples=0;
    for (unsigned place=1;place<=19;++place) {
        for (unsigned slot=0;slot<6;++slot) {
            std::string error;
            if (place==12) {
                RoofScene roof;
                dokodemo::recovered::RngNativeOwner rng;
                rng.ApplyInitializerTimeT32(168,1,"Controlled solar input");
                if (!roof.Load(media,periods[slot],rng,error)) throw std::runtime_error(error);
                samples+=CheckScene(roof,&roof,media,place,slot,vram);
            } else {
                OutingScene scene;
                if (!scene.Load(media,place,periods[slot],error)) throw std::runtime_error(error);
                samples+=CheckScene(scene,nullptr,media,place,slot,vram);
            }
        }
    }
    Require(samples==1596,"Missing solar boundary frames");
    std::cout<<"Solar frames "<<samples<<" scenes 19 periods 6 rows 7 edges 2\n";
    return 0;
}
