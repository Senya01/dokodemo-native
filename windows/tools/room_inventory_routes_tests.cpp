#include "gameplay/room_inventory.h"
#include "gameplay/room_inventory_renderer.h"
#include "gameplay/room_calendar_items.h"
#include "gameplay/room_scene_models.h"
#include "gameplay/room_scene_rows.h"
#include "recovered/package_storage_native.h"
#include "recovered/rng_native.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace dokodemo;
using namespace dokodemo::gameplay;
constexpr unsigned circle=0x2000, cross=0x4000, right=0x20, down=0x40;

void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

class Font final : public recovered::PackageStorageLease {
public:
    explicit Font(const char* path) {
        std::ifstream input(path, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(input), {});
        check(!bytes.empty(), "No inventory font");
        known.assign(bytes.size(), 1);
    }
    bool Span(recovered::PackageStorageSpan& result, std::string&) const override {
        result={bytes.data(),known.data(),bytes.size(),reinterpret_cast<std::uintptr_t>(bytes.data()),
                1,1,1,0,true,false};
        return true;
    }
    mutable std::vector<std::uint8_t> bytes, known;
};

void key(RoomInventory& bag, unsigned button) {
    bag.Step(button);
    bag.Step(0);
}

template<typename Ready>
void wait(RoomInventory& bag, Ready ready) {
    for (unsigned tick=0; tick<60 && !ready(); ++tick) bag.Step(0);
    check(ready(), "Inventory animation did not restore control");
}

void select(RoomInventory& bag, unsigned index) {
    key(bag, circle);
    check(bag.actions_visible() && !bag.actions_ready(), "Missing action transition");
    wait(bag, [&]{ return bag.actions_ready(); });
    for (unsigned i=0; i<index; ++i) key(bag, down);
    check(bag.action_cursor()==index, "Wrong action focus");
    key(bag, circle);
    check(bag.action_clip()==14 && !bag.requested_action(), "Action fired before the menu closed");
    wait(bag, [&]{ return !bag.actions_visible(); });
}

void round_trip(const RoomInventory& bag, const std::filesystem::path& assets, int category) {
    // SaveTable returns a reference. The serializer takes the owning array.
    const auto encode=[](const RoomInventory& inventory) {
        return EncodeKscSaveGraph({0x90000001u,{},{inventory.SaveTable()}});
    };
    const auto bytes=encode(bag);
    std::size_t used=0;
    RoomInventory copy;
    std::string error;
    if (!copy.Load(assets,error)) throw std::runtime_error(error);
    const auto graph=DecodeKscSaveGraph(bytes.data(),bytes.size(),used);
    check(graph.children.size()==1 && used==bytes.size(), "Inventory graph shape");
    copy.RestoreSaveTable(graph.children.front());
    check(encode(copy)==bytes, "Inventory graph round trip");
    const auto* row=copy.slot_item(0);
    check(category<0 ? !row : row && row->id==18 && row->category==category,
          "Lost the first gift or changed its category on restore");
}
}

int main(int argc, char** argv) try {
    using namespace dokodemo::gameplay;
    check(argc==4, "Expected game assets, font and test directory");
    const std::filesystem::path assets=argv[1], media=assets/"post-profile";
    RoomInventory bag;
    RoomInventoryRenderer renderer;
    RoomSceneRows scene;
    RoomCalendarItems calendar;
    RoomSceneModels models;
    std::string error;
    if (!bag.Load(assets,error) || !renderer.Load(assets/"inventory",error) || !calendar.Load(media,error))
        throw std::runtime_error(error);
    scene.Load(media);
    calendar.Update(0x261119,0x261119,0x800101);
    if (!models.Bind(media,calendar,scene,bag,error)) throw std::runtime_error(error);
    auto storage=std::make_shared<Font>(argv[2]);
    const auto font=dokodemo::recovered::PackageStorage::Attach(storage,storage->bytes.size());
    const auto draw=[&] {
        std::vector<std::uint8_t> pixels(512*272*4);
        check(renderer.Draw(bag,font,pixels,0), "Cannot draw the active inventory");
        check(pixels[(512*3+4)*4]==143 && pixels[(512*80+100)*4]==220, "Header or selected row missing");
        return pixels;
    };

    check(bag.AwardGift(0,0,"AKI",2026,11,18)==0, "First gift");
    bag.Open(-1,circle);
    bag.Step(circle,false);
    check(bag.opening(), "Opened under the room cover");
    bag.Step(circle);
    bag.Step(0);
    check(bag.list_ready() && bag.count()==1 && bag.selected_item()->id==18, "Held Circle opened a command");
    const auto list=draw();
    select(bag,0);
    check(bag.requested_action()==13 && bag.action_item()->slot==0, "Missing placement");
    dokodemo::recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(255,1,"inventory placement");
    if (!models.PlaceGift(media,calendar,bag,0,rng,error)) throw std::runtime_error(error);
    bag.CompleteAction();
    round_trip(bag,assets,0);
    key(bag,right);
    check(bag.filter()==2 && bag.count()==1 && bag.selected_item()->category==0, "Placed filter");
    select(bag,1);
    check(bag.requested_action()==14 && bag.action_item()->slot==0, "Missing storage action");
    if (!models.StoreGift(calendar,bag,0,error)) throw std::runtime_error(error);
    bag.CompleteAction();
    check(!bag.count(), "Stored item remained placed");
    round_trip(bag,assets,1);
    key(bag,right);
    select(bag,2);
    check(bag.requested_action()==15 && bag.action_item()->slot==0, "Missing gift mark");
    bag.CompleteAction();
    key(bag,right);
    check(bag.count()==1 && bag.selected_item()->category==2 &&
          bag.ExchangeableGifts()==std::vector<unsigned>{0}, "Exchange filter");
    round_trip(bag,assets,2);

    select(bag,3);
    wait(bag,[&]{ return bag.active_discard_choice()==0; });
    const auto prompt=draw();
    check(list!=prompt, "Discard prompt was not painted");
    key(bag,cross);
    key(bag,right);
    check(bag.active_discard_choice()==1, "Discard No not selected");
    key(bag,circle);
    wait(bag,[&]{ return bag.actions_ready(); });
    check(bag.action_cursor()==3 && !bag.requested_action() && draw()!=prompt, "Decline lost focus");
    round_trip(bag,assets,2);
    key(bag,circle);
    wait(bag,[&]{ return bag.active_discard_choice()==0; });
    key(bag,circle);
    wait(bag,[&]{ return bag.requested_action()==16; });
    check(bag.action_item() && bag.action_item()->slot==0, "Premature removal");
    bag.CompleteAction();
    check(!bag.count() && !bag.slot_item(0) && bag.ExchangeableGifts().empty(), "Discard retained a row");
    round_trip(bag,assets,-1);
    key(bag,cross);
    check(bag.closed() && bag.AwardGift(1,1,"AKI",2026,11,19)==0, "Slot was not reclaimed");
    std::cout << "Gift placed, stored, marked, retained, discarded and slot reused. Five graph round trips.\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
