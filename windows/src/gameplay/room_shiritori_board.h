#pragma once

#include "cb2a_scene.h"
#include "room_shiritori.h"

namespace dokodemo::recovered { class PackageView; }

namespace dokodemo::gameplay {

// The display survives the final packet for the duration of the result.
// It retains no channel and cannot trigger a further play or acknowledgement.
class ShiritoriBoard {
public:
    ShiritoriBoard(const std::filesystem::path& directory,unsigned local,
                   const ShiritoriPlayer& own,const ShiritoriPlayer& peer);
    void Observe(const RoomShiritori& match);
    void Advance(std::vector<RoomSound>& effects);
    bool Draw(ShiritoriState result,bool cancel,const recovered::PackageView& font,
              std::vector<std::uint8_t>& vram,std::size_t offset) const;

    unsigned local() const { return local_; }
    unsigned selected() const { return selected_; }
    unsigned remaining() const { return remaining_; }
    unsigned count() const { return count_; }
    std::optional<unsigned> eliminated() const { return out_; }
    unsigned smoke_frame() const { return smoke_; }
    float position() const { return position_; }
    float collapse() const { return collapse_; }
private:
    Cb2aScene scene_;
    unsigned local_,selected_=0,remaining_=2,turns_=0,count_=0;
    std::optional<unsigned> out_;
    std::array<ShiritoriPlayer,2> players_;
    std::string last_;
    std::array<std::string,2> words_;
    std::array<unsigned,2> word_turns_{};
    std::array<std::uint8_t,50> seats_{};
    unsigned arrow_=0, smoke_=15;
    float position_=0, target_=0, collapse_=0;
    bool collapsing_=false,preserve_word_=false;
};

} // namespace dokodemo::gameplay
