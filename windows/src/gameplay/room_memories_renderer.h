#pragma once

#include "cb2a_scene.h"
#include <array>

namespace dokodemo::recovered { class PackageView; }
namespace dokodemo::gameplay {
class RoomMemories;
struct RoomMemoriesSnapshot;
struct RoomMemoryPage;
class RoomNotebookDiary;

class RoomMemoriesRenderer {
public:
    bool Load(const std::filesystem::path& game, std::string& error);
    bool Draw(const RoomMemories& controller, const recovered::PackageView& font,
              std::vector<std::uint8_t>& vram, std::size_t offset) const;

    bool DrawDiary(const RoomNotebookDiary& diary, const recovered::PackageView& font,
                   std::vector<std::uint8_t>& vram, std::size_t offset) const;

private:
    struct Picture {
        std::uint32_t offset;
        std::uint16_t size, layout;
        std::array<std::uint8_t,32> digest;
    };
    bool LoadPicture(const Picture& picture) const;
    bool DrawList(const RoomMemoriesSnapshot&, const recovered::PackageView& font,
                  std::vector<std::uint8_t>& vram, std::size_t offset) const;
    bool DrawPage(const RoomMemoriesSnapshot&, const recovered::PackageView& font,
                  std::vector<std::uint8_t>& vram, std::size_t offset) const;

    bool DrawRecord(const Cb2aScene& scene, bool current, unsigned actor, const RoomMemoryPage& page,
                    unsigned index, unsigned count, const recovered::PackageView& font,
                    std::vector<std::uint8_t>& vram, std::size_t offset) const;

    Cb2aScene scene_, question_;
    std::filesystem::path archive_;
    std::array<std::vector<Picture>,5> pictures_;
    std::array<unsigned,5> seals_{};
    std::string overwrite_, number_, empty_, list_date_, separator_, page_date_;
    std::array<std::vector<unsigned>,2> break_classes_;
    // Keep only the selected photograph decoded between frames.
    mutable std::uint32_t picture_offset_=0;
    mutable int width_=0, height_=0;
    mutable std::vector<std::uint8_t> pixels_;
};
}
