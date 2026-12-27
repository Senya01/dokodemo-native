// Compare every displayed minute to the hand clips and sample both mechanical
// movements independently of those clips. Use the same calendar as DrawScene.
namespace gift_motion_checks {
int ClockGifts(const Path& game) {
    for(unsigned id:{44u,49u,106u}) {
        PlacedItem item(game,id);
        const auto& row=item.home->inventory.slot_item(item.slot)->fields;
        Require(row[3]==(id==44 ? 0x20000002u : 0x20000001u),"Wrong gift clock property");
        Require(item.reference.Duration(0)==11520 && item.reference.Duration(1)==9600 &&
                item.reference.Duration(2)==(id==44?6400u:id==49?4800u:0u),"Clock motion lengths");
        unsigned frames=0,hour_pixels=0,minute_pixels=0,motion_pixels=0;
        auto at=[&](unsigned hour,unsigned minute,unsigned second,int extra) {
            item.home->models.UpdateClocks({0,second,minute,hour,7,9,2026});
            const unsigned h=160*((hour*60+minute)%720/10);
            Times sample{{0,h},{1,minute*160}};
            if(extra>=0) sample.emplace_back(2,unsigned(extra)*160);
            const auto reference=item.Draw(&sample);
            if(item.Draw()!=reference || item.Draw()!=reference)
                throw std::runtime_error("Clock "+std::to_string(id)+" frame "+std::to_string(frames)+
                                         " expected hand position "+std::to_string(h)+" third step "+std::to_string(extra));
            if(minute==23 && second==15) {
                Times missing=sample;
                missing.erase(missing.begin());
                hour_pixels+=Differences(reference,item.Draw(&missing));
                missing=sample;
                missing.erase(missing.begin()+1);
                minute_pixels+=Differences(reference,item.Draw(&missing));
            }
            if(extra>=0 && second<=2) {
                sample.pop_back();
                motion_pixels+=Differences(reference,item.Draw(&sample));
            }
            item.Advance(1);
            ++frames;
        };
        for(unsigned t=0;t<1440;++t)
            at(t/60,t%60,15,id==49 ? int(t ? (t-1)%30+1 : 0) : -1);
        // Binding in a departed room still shows the hands and clockwork.
        std::string error;
        if(!item.home->models.Bind(item.media,item.home->calendar,item.home->scene,
                                   item.home->inventory,error,false)) throw std::runtime_error(error);
        if(id==44) {
            for(unsigned hour:{1u,15u,0u}) {
                at(hour,0,0,0);
                at(hour,0,0,0); // Another sample within the whole second restarts it.
                const unsigned count=hour==0?12:hour%12;
                for(unsigned n=0;n<count;++n)
                    for(unsigned step=n?0:1;step<=40;++step) at(hour,0,1,step);
                at(hour,0,1,40);
                at(hour,0,1,-1);
            }
            at(4,0,0,0);
            at(4,0,1,1);
            at(9,0,0,0); // A later hour can interrupt a running motion.
            at(9,0,1,1);
        } else {
            for(unsigned step=0;step<64;++step)
                at(23,59,2,id==49 ? int(step ? (step-1)%30+1 : 0) : -1);
        }
        std::cout<<"Gift clock "<<id<<" minutes 1440 frames "<<frames<<" pixels "
                 <<hour_pixels<<" "<<minute_pixels<<" "<<motion_pixels<<std::endl;
        Require(hour_pixels && minute_pixels && (id==106 || motion_pixels),
                "Clock controller had no visible effect");
    }
    return 0;
}
} // namespace gift_motion_checks
