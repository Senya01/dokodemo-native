#pragma once
#include "pokepi_raster.h"
#include "post_profile_mesh.h"
#include <optional>

namespace dokodemo::gameplay {
class DestinationSigns {
public:
    bool Load(const std::filesystem::path& dir, unsigned resource,
              const std::array<std::optional<std::string>,8>& labels, std::string& error);
    bool Draw(const RoomMesh& background, const std::vector<std::pair<unsigned,uint32_t>>& clips,
              const std::array<float,16>& camera, const RoomLighting& lighting,
              std::vector<uint8_t>& vram, size_t offset) const;
    std::size_t count() const { return signs_.size(); }
private:
    struct Sign {
        unsigned diffuse, emission;
        RoomMesh panel;
        std::vector<PokepiTexture> glyphs;
    };
    std::vector<unsigned> markers_;
    std::vector<Sign> signs_;
};
}
