#pragma once

#include "post_profile_mesh.h"

namespace dokodemo::recovered { class RngNativeOwner; }

namespace dokodemo::gameplay {

class RoofScene {
public:
    bool Load(const std::filesystem::path& post_profile_dir, unsigned period,
              recovered::RngNativeOwner& rng, std::string& error);
    // Sample once for both the lit image and the masked receiver pass.
    bool PrepareFrame(unsigned season, std::uint32_t light_time, RoomLighting& lighting);
    bool Draw(const std::array<float,16>& camera, std::vector<std::uint8_t>& vram,
              std::size_t offset, const RoomLighting& lighting,
              bool* changed_pixels = nullptr) const;
    void Advance();

    const RoomMesh& Background() const { return background_; }
    const std::array<float,4>& Placement() const { return placement_; }
    unsigned resource() const { return resource_; }
    const std::vector<std::pair<unsigned,std::uint32_t>>& main_clips() const { return main_clips_; }

private:
    struct Motion {
        bool child = false, loop = false;
        unsigned clip = 0;
        std::uint32_t time = 0, duration = 0;
        unsigned child_phase = 0;
    };

    RoomMesh background_, auxiliary_;
    std::array<float,4> placement_{};
    RoomMaterialVariant child_material_;
    std::vector<Motion> motions_;
    std::vector<std::pair<unsigned,std::uint32_t>> main_clips_;
    unsigned resource_ = 0;
};

class OutingScene {
public:
    static constexpr bool Supports(unsigned selector) { return selector>0 && selector<20 && selector!=12; }
    bool Load(const std::filesystem::path& directory,unsigned selector,unsigned period,std::string& error);
    bool SelectControl(unsigned command);
    std::vector<std::pair<unsigned,std::uint32_t>> ActiveClips(unsigned season,std::uint32_t light_time) const;
    void Advance();
    bool PrepareFrame(unsigned season, std::uint32_t light_time, RoomLighting& lighting);
    bool Draw(const std::array<float,16>& camera, std::vector<std::uint8_t>& vram,
              std::size_t offset, const RoomLighting& lighting,
              bool* changed_pixels = nullptr) const;
    const RoomMesh& Background() const { return background_; }
    const std::array<float,3>& Placement() const { return placement_; }
    const std::vector<std::pair<unsigned,std::uint32_t>>& main_clips() const { return main_clips_; }
    unsigned resource() const { return resource_; }
private:
    RoomMesh background_;
    std::array<float,3> placement_{};
    unsigned resource_=0, lights_=0;
    struct Motion { std::uint32_t time, duration; bool loop; };
    std::vector<Motion> motions_;
    struct Control { Motion motion; unsigned stop; bool active; };
    std::vector<Control> controls_;
    std::vector<std::pair<unsigned,std::uint32_t>> main_clips_;
};

bool ApplySceneControl(unsigned scene, unsigned command, RoomObjectMotions& home, OutingScene& destination);

} // namespace dokodemo::gameplay
