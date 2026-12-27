int StaffRollTests(const std::filesystem::path& game) {
    using namespace dokodemo::gameplay;
    const auto font=RoomFont(game);
    RoomCredits credits(game/"assets/game/post-profile");
    std::vector<std::uint8_t> vram(2*1024*1024,0xba);
    credits.Begin();
    unsigned samples=0;
    constexpr unsigned frames[]{18,800,1900,3400,4600,6000,6690};
    constexpr unsigned first[]{0,5,38,84,122,161,165};
    for (unsigned tick=1;tick<=6800 && !credits.done();++tick) {
        const auto offset=(tick%2)*surface;
        credits.Draw(font,vram,offset);
        Require(credits.tick()==tick && credits.active(),"Unexpected staff clock");
        Require(credits.hold_frame()==(tick<6597 ? 0u : 6597u),"Final credit did not hold at the sentinel");
        if(tick<=6690) for(unsigned y=0;y<272;++y) {
            const auto* line=vram.data()+offset+4*512*y;
            Require(line[0]==16 && line[4]==16 && line[478*4]==16 && line[479*4]==16,
                    "Staff text ran into a screen edge");
        }
        if (samples<std::size(frames) && tick==frames[samples]) {
            Require(credits.first_row()==first[samples],"The staff cursor lost a row");
            unsigned lit=0, left=480, right=0;
            for (unsigned y=0;y<272;++y) for (unsigned x=0;x<512;++x) {
                const auto* p=vram.data()+offset+4*(512*y+x);
                if (x>=480) {
                    Require(p[0]==0xba && p[1]==0xba && p[2]==0xba && p[3]==0xba,"Staff row padding");
                    continue;
                }
                Require(p[0]==p[1] && p[1]==p[2] && p[0]>=16,"Staff ink or background");
                if (p[0]>32) {
                    ++lit;
                    left=std::min(left,x);
                    right=std::max(right,x);
                }
            }
            Require(lit>16 && lit<30000,"No staff text in the visible area");
            std::cout<<"Staff tick "<<tick<<" first "<<credits.first_row()<<" pixels "<<lit
                     <<" bounds "<<left<<' '<<right<<'\n';
            ++samples;
        }
    }
    Require(credits.done() && credits.tick()==6726 && samples==7,"Incomplete closing wipe");
    const auto offset=(credits.tick()%2)*surface;
    for (unsigned y=0;y<272;++y) for (unsigned x=0;x<480;++x) {
        const auto* p=vram.data()+offset+4*(512*y+x);
        Require(!p[0] && !p[1] && !p[2],"Staff wipe did not cover the final text");
    }
    Require(std::all_of(vram.begin()+2*surface,vram.end(),[](auto n){ return n==0xba; }),"Staff modified depth");
    std::cout<<"Staff rows 166 printed 133 gap 33 scroll 6690 hold 6597 wipe 36 samples 7\n";
    return 0;
}
