#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace dokodemo::model { struct DakSection; }
namespace dokodemo::gameplay {
std::array<float,3> SampleRoomCurve(const model::DakSection& track,std::uint32_t time);

struct PokepiTexture;
struct RoomBlendHistory;
struct RoomDrawQueue;
class RoomShadows;
struct RoomLight {
    std::array<float, 3> position{}, color{};
    std::array<float, 3> spot_direction{};
    float spot_exponent = -1, quadratic_attenuation = 0;
    bool casts_shadow = false;
    float linear_attenuation = 0;
    float SpotFactor(const std::array<float,3>& unit_to_light, float distance_squared) const;
};

struct RoomLighting {
    std::array<float, 3> ambient{};
    std::vector<RoomLight> points;
    RoomShadows* shadows = nullptr;
    RoomBlendHistory* history = nullptr;
    RoomDrawQueue* queue = nullptr;
};

struct RoomPoseBlend {
    unsigned clip, time;
    float weight;
    int previous_secondary = -1;
    unsigned previous_secondary_time = 0;
};

struct RoomJointLayer {
    const std::vector<unsigned> &nodes;
    int clip;
    unsigned time;
};

struct RoomMaterialVariant {
    std::int32_t node = -1;
    std::array<std::int32_t,4> source_materials{};
    unsigned phase = 0;
};

struct RoomActorRegion {
    bool inside;
    std::array<float,2> target;
};

struct RoomMotionSoundKey {
    unsigned tick;
    std::uint32_t word;
    int node;
};

struct RoomMotionEffectKey {
    unsigned tick;
    int node;
    std::uint32_t control;
    std::array<int,3> offset;
};

struct RoomMotionEffectSpawn {
    unsigned resource;
    std::array<float,3> position;
};

// A caller may ask for the horizontal extent of the pose in one
// horizontal band. Use the submitted triangles, after skin animation.
struct RoomDrawBand {
    float top, bottom, left_limit, right_limit;
    float left=480, right=0, left_top=272, right_top=272;
};
struct WalkerBounds;
class RoomMesh {
  public:
    bool Load(const std::filesystem::path &path, std::string &error, bool build_actor_regions = false);
    bool NodeWorld(unsigned node, const std::vector<std::pair<unsigned, uint32_t>>& active_clips,
                   std::array<float,16>& out, const RoomPoseBlend* blend = nullptr, const RoomJointLayer* layer = nullptr) const;
    bool ContainsActor(const std::array<float,2>& point) const;
    bool InsideRectangularObstacle(const std::array<float,2>& point) const;
    RoomActorRegion QueryActorRegion(const std::array<float,2>& point) const;
    bool DirectActorRoute(const std::array<float,2>& from, const std::array<float,2>& to) const;
    std::vector<std::array<float,2>> ActorRoute(const std::array<float,2>& from,
                                               const std::array<float,2>& to) const;
    RoomLighting Lighting(unsigned clip, uint32_t time) const { return Lighting({{clip, time}}); }
    RoomLighting Lighting(const std::vector<std::pair<unsigned, uint32_t>>& active_clips) const;
    std::vector<RoomMotionSoundKey> SoundKeys(unsigned clip) const;
    std::vector<RoomMotionEffectKey> EffectKeys(unsigned clip) const;
    uint32_t Duration(unsigned clip) const;
    bool Draw(const std::vector<std::pair<unsigned, uint32_t>> &active_clips,
              const std::array<float, 16> &root, const std::array<float, 16> &view_projection,
              std::vector<uint8_t> &vram, size_t offset, const RoomLighting *lights = nullptr,
              const RoomPoseBlend *blend = nullptr, const RoomJointLayer *layer = nullptr,
              const RoomMaterialVariant* variant = nullptr, RoomDrawBand* band = nullptr) const;
    bool MeasureWalker(WalkerBounds& bounds, const std::array<float,16>& root, unsigned clip, uint32_t time,
                       const RoomPoseBlend* blend, const RoomJointLayer* layer) const;
    struct BackgroundCache;
    bool DrawBackground(const std::vector<std::pair<unsigned,uint32_t>>& active_clips,
                        const std::array<float,16>& view, std::vector<uint8_t>& vram, size_t offset,
                        const RoomLighting& lights, std::shared_ptr<BackgroundCache>& cache) const;
    bool DrawSign(const std::array<float,16>& root, const std::array<float,16>& camera,
                  const std::vector<PokepiTexture>& glyphs, uint32_t diffuse, uint32_t emission,
                  const RoomLighting& lighting,
                  std::vector<uint8_t>& vram, size_t offset) const;
    bool SignWorlds(const std::vector<unsigned>& markers,
                    const std::vector<std::pair<unsigned,uint32_t>>& clips,
                    std::vector<std::array<float,16>>& out) const;

  private:
    struct Data;
    std::shared_ptr<const Data> data_;
};

// ASC parameter 10 controls four switches and two three-state gift chests.
// Commands for another object leave the first playback position alone.
class RoomObjectMotions {
public:
    RoomObjectMotions();
    void Select(unsigned value);
    void Append(std::vector<std::pair<unsigned,std::uint32_t>>& clips) const;
    std::vector<std::pair<unsigned,std::uint32_t>> HomeClips(
            unsigned season,std::uint32_t light_time,bool lamp_on,std::uint32_t lamp_time) const {
        // The seasonal track also animates the window. LIGHT_ON only
        // overrides the ambient and indoor lights. Object controls follow both.
        std::vector<std::pair<unsigned,std::uint32_t>> clips{{4+season,light_time}};
        if (lamp_on) clips.emplace_back(11,lamp_time);
        Append(clips);
        return clips;
    }
    void Advance(const RoomMesh& background);
private:
    struct Motion { unsigned clip=0; std::uint32_t time=0; bool selected=false; };
    std::array<Motion,6> objects_{};
};
} // namespace dokodemo::gameplay
