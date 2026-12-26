namespace {
int RoomChestTests(const std::filesystem::path& game) {
    using namespace dokodemo::gameplay;
    RoomMesh room;
    std::string error;
    if (!room.Load(game/"assets/game/post-profile/bg_room.bin",error)) throw std::runtime_error(error);
    constexpr float y = 3.7320508f, x = y*272/480, z = 10500.f/10300.f;
    constexpr std::array<float,16> camera{x,0,0,0, 0,0,z,1, 0,y,0,0,
                                         0,-980*y,4400*z-2080000.f/10300.f,4400};
    constexpr std::array<float,16> world{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    using Clips = std::vector<std::pair<unsigned,std::uint32_t>>;
    const Clips light{{5,11*216000+32*3600}};
    const auto view = [&](const Clips& clips) {
        const auto lighting = room.Lighting(clips);
        std::vector<std::uint8_t> vram(2*1024*1024);
        Require(room.Draw(clips,world,camera,vram,0,&lighting),"Room chest rendering failed");
        return vram;
    };
    const auto capture = [&](const RoomObjectMotions& objects, unsigned big, unsigned small) {
        auto clips = light;
        objects.Append(clips);
        Require(clips.size()==3 && clips[1].first==small && clips[2].first==big,
                "Incorrect chest visibility tracks");
        return view(clips);
    };
    const auto delta = [&](const auto& a, const auto& b) {
        unsigned pixels = 0;
        for (unsigned j=0; j<272; ++j) for (unsigned i=0; i<480; ++i) {
            const unsigned p=4*(j*512+i);
            if (!std::equal(a.begin()+p,a.begin()+p+3,b.begin()+p)) ++pixels;
        }
        return pixels;
    };
    RoomObjectMotions objects;
    auto off = light;
    off.emplace_back(21,0);
    off.emplace_back(19,0);
    const auto original = view(off);
    Require(capture(objects,19,21)==original,"Unexpected chest at home entry");
    for (unsigned which=0; which<2; ++which) {
        const unsigned control = 8+3*which;
        objects.Select(control);
        auto closed = capture(objects,which ? 19 : 18,which ? 20 : 21);
        const auto visible = delta(original,closed);
        Require(visible>0,"Hidden chest did not appear");
        objects.Select(control+1);
        unsigned moving = 0;
        auto previous = closed;
        for (unsigned t=0; t<=61; ++t) {
            if (t==0 || t==24 || t==32 || t==40 || t>=60) {
                auto clips = light;
                objects.Append(clips);
                const auto& motion = clips[2-which];
                Require(motion.first==which && motion.second==std::min(t*160u,9600u),
                        "Lid playback did not use its own open clip and clock");
                auto frame = view(clips);
                if (t==61) Require(frame==previous,"Chest did not hold the final pose");
                else if (t && delta(frame,previous)) ++moving;
                previous=std::move(frame);
            }
            objects.Advance(room);
        }
        const unsigned opened = delta(closed,previous);
        Require(moving>=2 && opened,"No visible lid motion");
        objects.Select(control+2);
        Require(capture(objects,19,21)==original,"Closed chest remained on the floor");
        std::cout << "Chest control=" << control << " visible=" << visible << " moving=" << moving
                  << " open=" << opened << " hidden=1\n";
    }
    objects.Select(9);
    for (unsigned i=0; i<24; ++i) objects.Advance(room);
    objects.Select(12);
    objects.Advance(room);
    auto both = light;
    objects.Append(both);
    Require(both.size()==3 && both[1]==Clips::value_type{1,160} && both[2]==Clips::value_type{0,4000},
            "Opening the second chest restarted the first");
    objects.Select(10);
    Require(capture(objects,19,1)!=original,"Turning off one chest also cleared the other");
    objects = {};
    Require(capture(objects,19,21)==original,"Returning home retained a chest");
    std::cout << "Chest entry=2 controls=6 clocks=2 reset=2\n";
    return 0;
}
} // namespace
