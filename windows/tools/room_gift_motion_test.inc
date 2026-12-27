// Compare the room manager against both DAKs on their own time axes.
// Draw a second time without advancing to model the shadow pass.
namespace gift_motion_checks {
using namespace gift_catalogue_checks;
using Matrix = std::array<float,16>;
using Times = std::vector<std::pair<unsigned,std::uint32_t>>;
struct PlacedItem {
    Path assets, media;
    std::unique_ptr<Home> home=std::make_unique<Home>();
    RoomMesh room, reference;
    Matrix basis{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    Times clips{{5,11*216000+32*3600},{21,0},{19,0}};
    RoomLighting lighting;
    static constexpr float fy=3.7320508f,fx=fy*272/480,z=10500.f/10300.f;
    Matrix camera{fx,0,0,0,0,0,z,1,0,fy,0,0,0,-980*fy,4400*z-2080000.f/10300.f,4400};
    unsigned id;
    int slot;

    PlacedItem(const Path& game,unsigned item) :
        assets(game/"assets/game"), media(assets/"post-profile"), id(item),
        slot(RoomInventory::slot_count-1-int(item)) {
        home->Load(assets);
        FillCatalogue(home->inventory,media);
        home->Bind(media);
        std::string error;
        if(!reference.Load(media/("gift-"+std::to_string(id)+".bin"),error) ||
           !room.Load(media/"bg_room.bin",error)) throw std::runtime_error(error);
        const auto raw=ReadAsset(media/("gift-"+std::to_string(id)+".layout"));
        const unsigned n=Number(raw,4,2),selector=Number(raw,6,2);
        const auto trial=Select(item,0,n,Number(raw,2,2),Number(raw,8,2));
        RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(trial.seed,1,"Gift animation placement");
        if(!home->models.PlaceGift(media,home->calendar,home->inventory,slot,rng,error))
            throw std::runtime_error(error);
        const auto& row=home->inventory.slot_item(slot)->fields;
        Require((row[8]&0x0fffffffu)==selector && (row[9]&0x0fffffffu)==(trial.x&0x0fffffffu),
                "Animation used the wrong gift transform");
        constexpr unsigned nodes[]{54,55,56,141,61,57,58,59,60};
        if(selector)
            Require(room.NodeWorld(nodes[selector-1],clips,basis),"Missing gift parent");
        const int displacement=int((trial.x&0x0fffffffu)^0x08000000u)-0x08000000;
        for(unsigned i=0;i<4;++i) basis[12+i]+=basis[i]*displacement;
        lighting=room.Lighting(clips);
    }

    Bytes Draw(const Times* sample=nullptr) const {
        Bytes output(2*1024*1024);
        const bool ok=sample ? reference.Draw(*sample,basis,camera,output,0,&lighting) :
                              home->models.DrawGifts(room,clips,camera,output,0,&lighting);
        Require(ok,"Gift animation draw failed");
        return output;
    }
    void Advance(unsigned ticks) {
        while(ticks--) home->models.AdvanceGifts();
    }
};

unsigned Differences(const Bytes& a,const Bytes& b) {
    unsigned changed=0;
    for(unsigned row=0;row<272;++row) for(unsigned x=0;x<480;++x) {
        const auto p=(row*512+x)*4;
        changed+=std::memcmp(a.data()+p,b.data()+p,3)!=0;
    }
    return changed;
}

int MovingGifts(const Path& game) {
    constexpr std::pair<unsigned,unsigned> cases[]{{113,19000},{114,180000},{165,175000},{169,165000}};
    for(const auto& [id,period]:cases) {
        PlacedItem item(game,id);
        Require(item.reference.Duration(0)==14400 && item.reference.Duration(1)==period*160 &&
                !item.reference.Duration(2),"Unexpected two-track gift durations");
        unsigned cursor=0,samples=0,single=0,combined=0;
        for(const unsigned tick:{0u,1u,7u,32u,60u,89u,90u,91u,180u,period-1,period,period+1}) {
            item.Advance(tick-cursor);
            cursor=tick;
            // 89BA8 visits the authored endpoint before looping to the first step.
            const auto time=[&](unsigned limit) {return tick?((tick-1)%limit+1)*160:0u;};
            const Times first{{0,time(90)}},second{{1,time(period)}},both{first[0],second[0]};
            const auto expected=item.Draw(&both);
            const auto actual=item.Draw();
            if(expected!=actual || item.Draw()!=actual)
                throw std::runtime_error("Missed gift motion "+std::to_string(id)+" at tick "+std::to_string(tick));
            single+=Differences(expected,item.Draw(&first));
            combined+=Differences(expected,item.Draw(&second));
            ++samples;
        }
        Require(single && combined,"One of the gift tracks had no visible effect");
        // GAME72(0) registers the same inventory in an empty room.
        std::string error;
        if(!item.home->models.Bind(item.media,item.home->calendar,item.home->scene,
                                   item.home->inventory,error,false)) throw std::runtime_error(error);
        const Times stopped;
        const auto still=item.Draw(&stopped);
        Require(item.Draw()==still,"Empty room started a gift motion");
        item.Advance(100);
        Require(item.Draw()==still,"Empty room advanced a gift motion");
        item.home->Bind(item.media);
        const Times restart{{0,0},{1,0}};
        Require(item.Draw()==item.Draw(&restart),"Gift motion did not restart on a fresh binding");
        std::cout<<"Gift motion item "<<id<<" period "<<period<<" samples "<<samples
                 <<" independent "<<single<<" "<<combined<<std::endl;
    }
    return 0;
}
} // namespace gift_motion_checks
