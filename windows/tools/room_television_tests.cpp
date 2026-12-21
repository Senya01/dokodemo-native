#include "gameplay/post_profile_mesh.h"
#include "gameplay/room_television.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>

using namespace dokodemo::gameplay;

namespace {
uint32_t Bits(float value) {
    uint32_t raw;
    std::memcpy(&raw, &value, sizeof(raw));
    return raw;
}
void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) try {
    Check(argc == 2, "Expected game package directory");
    // 87BA4 return samples retained for seeds 0,1,2 in the scalar VFPU
    // qualification. Apply 881F8 with the actual TV_ON trailer 71/2/.1.
    Check(Bits(SampleRoomLightNoise(0, 0x71, 2, .1f)) == 0x32c00000, "TV first sample");
    Check(Bits(SampleRoomLightNoise(160, 0x71, 2, .1f)) == 0x3c049850, "TV second sample");
    Check(Bits(SampleRoomLightNoise(320, 0x71, 2, .1f)) == 0x3c849840, "TV third sample");
    Check(std::abs(SampleRoomLightNoise(80, 0x71, 2, .1f) - .003265143f) < .000001f,
          "TV Hermite midpoint");

    RoomMesh room;
    std::string error;
    if (!room.Load(std::filesystem::path(argv[1]) / "assets/game/post-profile/bg_room.bin", error))
        throw std::runtime_error(error);
    Check(room.Duration(12) == 96000 && room.Duration(13) == 12800, "TV clip binding");
    const auto before = room.Lighting(4, 0);
    const auto on = room.Lighting({{4,0},{12,320}});
    const auto off = room.Lighting({{4,0},{13,160}});
    Check(on.ambient == before.ambient && off.ambient == before.ambient, "TV changed room ambient");
    const auto match = [](const RoomLight& light) {
        return std::abs(light.position[0]+1751.355f) < 1 && std::abs(light.position[1]+1134.07f) < 1
               && std::abs(light.position[2]-506.019f) < 1;
    };
    auto tv = std::find_if(on.points.begin(), on.points.end(), match);
    Check(tv != on.points.end() && tv->color == std::array<float,3>{3,3,4},
          "TV did not light its authored node");
    Check(std::abs(tv->quadratic_attenuation - .000001f) < 1.e-12f, "TV quadratic attenuation");
    const auto& axis = tv->spot_direction;
    const std::array<float,3> away{-axis[0], -axis[1], -axis[2]};
    Check(std::abs(tv->SpotFactor(axis,1000.f*1000) - 1) < .00001f &&
          std::abs(tv->SpotFactor(axis,2000.f*2000) - .25f) < .00001f &&
          tv->SpotFactor(away,1000.f*1000) == 0, "TV beam direction or distance falloff");
    Check(std::none_of(off.points.begin(), off.points.end(), match), "TV_OFF retained TV light");
    constexpr float y = 3.7320508f, x = y*272/480, z = 10500.f/10300.f;
    const std::array<float,16> camera{x,0,0,0, 0,0,z,1, 0,y,0,0,
                                      950*x,-980*y,4400*z-2080000.f/10300.f,4400};
    const std::array<float,16> identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    std::vector<uint8_t> frame_off(2*1024*1024), frame_on(frame_off.size());
    const auto brighter = room.Lighting({{4,0},{12,2880}});
    Check(room.Draw({{4,0},{12,2880}},identity,camera,frame_on,0,&brighter) &&
          room.Draw({{4,0},{13,160}},identity,camera,frame_off,0,&off), "TV room draw");
    // ASC444 approaches authored coordinate 5, then faces -30 degrees.
    // Include the actual actor mesh; the room contains unlit surfaces.
    RoomMesh toro;
    if (!toro.Load(std::filesystem::path(argv[1]) / "assets/game/post-profile/actor-0.bin", error))
        throw std::runtime_error(error);
    const std::array<float,16> actor_pose{.8660254f,-.5f,0,0,.5f,.8660254f,0,0,0,0,1,0,-1200,-100,0,1};
    Check(toro.Draw({},actor_pose,camera,frame_on,0,&brighter) &&
          toro.Draw({},actor_pose,camera,frame_off,0,&off), "TV actor draw");
    unsigned changed = 0;
    for (unsigned row = 0; row < 272; ++row)
        for (unsigned col = 0; col < 480; ++col) {
            const auto at = (row*512+col)*4;
            changed += !std::equal(frame_off.begin()+at,frame_off.begin()+at+3,frame_on.begin()+at);
        }
    Check(changed > 0,"TV light did not affect the actor or room mesh");
    std::cout << "TV source light samples, spotlight direction, quadratic attenuation, ON/OFF "
                 "and ambient isolation passed. Changed room RGB pixels: " << changed << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
