#pragma once

#include "cb2a_scene.h"
#include "room_sound.h"
#include <array>
#include <string>

namespace dokodemo::recovered { class PackageView; }

namespace dokodemo::gameplay {

// Two confirmed participants use the eight-sector control at 43ECC.
// The receiver's target is supplied by the exchange, never by the animation.
class RoomGiftRoulette {
public:
    using Labels=std::array<std::string,8>;
    RoomGiftRoulette(Labels labels,unsigned local,unsigned actor,std::string player,std::string nickname);
    void Start(unsigned target);
    // True on the update that emits event 36, once.
    bool Advance(std::vector<RoomSound>& sounds);

    const Labels& labels() const { return labels_; }
    unsigned local() const { return local_; }
    int target() const { return target_; }
    unsigned actor() const { return actor_; }
    const std::string& player() const { return player_; }
    const std::string& nickname() const { return nickname_; }
    float position() const { return position_; }
    unsigned degrees() const { return unsigned(position_*360.f/720.f)%360; }
    unsigned ticks() const { return ticks_; }
    unsigned celebration() const { return celebration_; }
    bool complete() const { return celebration_!=0; }
private:
    Labels labels_;
    unsigned local_,actor_;
    std::string player_,nickname_;
    float position_=0, settle_=-1;
    int target_=-1,last_tick_=-1;
    unsigned speed_=0,turns_=0,ticks_=0,celebration_=0;
    bool braking_=false;
};

class RoomGiftRouletteRenderer {
public:
    bool Load(const std::filesystem::path& directory,std::string& error);
    const std::array<float,3>& camera(unsigned actor) const { return cameras_.at(actor); }
    float fov() const { return fov_; }
    const std::array<float,3>& speaker_pose() const { return pose_; }
    bool DrawBackground(std::vector<std::uint8_t>& vram,std::size_t offset) const {
        return scene_.Draw(9,{{9,1}},vram,offset);
    }
    bool Draw(const RoomGiftRoulette& wheel,const recovered::PackageView& font,
              std::vector<std::uint8_t>& vram,std::size_t offset) const;
private:
    Cb2aScene scene_;
    std::array<unsigned,5> seals_{};
    std::array<std::array<unsigned,3>,2> ink_{};
    std::array<std::array<float,3>,5> cameras_{};
    float fov_=0;
    std::array<float,3> pose_{};
};

} // namespace dokodemo::gameplay
