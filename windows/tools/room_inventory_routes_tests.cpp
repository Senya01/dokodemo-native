#include "gameplay/room_inventory.h"
#include "gameplay/room_inventory_renderer.h"
#include "gameplay/room_calendar_items.h"
#include "gameplay/room_scene_models.h"
#include "gameplay/room_scene_rows.h"
#include "test_font.h"
#include "recovered/rng_native.h"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace dokodemo;
using namespace dokodemo::gameplay;
constexpr unsigned circle=0x2000, cross=0x4000, right=0x20, down=0x40;

void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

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
void CheckGiftScreens(const RoomInventory& source, const RoomInventoryRenderer& renderer,
                      const recovered::PackageView& font) {
    // Start holding Right on the very frame the room changes to the bag.
    // The tenth subsequent sample is the first repeat, in all four modes.
    for(unsigned mode=0;mode<4;++mode) {
        auto check_bag=source;
        if(mode<2) check_bag.Open(0,right,mode==1);
        else check_bag.OpenGift(mode==2 ? 0:-1,right);
        for(unsigned n=1;n<10;++n) check_bag.Step(right,n==9);
        const unsigned initial=mode==3 ? 4:1;
        check(check_bag.list_ready() && check_bag.filter()==initial,
              "Tab moved while the bag was opening");
        check_bag.Step(right);
        std::cout<<"Input bag mode "<<mode<<" first "<<check_bag.filter()<<'\n';
        check(check_bag.filter()==initial+1,"The bag lost the opening press");
        for(unsigned n=1;n<40;++n) check_bag.Step(right);
        check(check_bag.filter()==5,"An inventory repeat wrapped the last filter");
        check_bag.Step(0);
        check_bag.Step(right);
        check(check_bag.filter()==1,"A released filter button could not wrap");
        std::string first_filter;
        for(unsigned count=1;count<=37;++count) {
            DirectionRepeats room;
            for(unsigned n=0;n<count;++n) room.Tick(right);
            check_bag=source;
            if(mode<2) check_bag.Open(0,right,mode==1,room.samples());
            else check_bag.OpenGift(mode==2 ? 0:-1,right,room.samples());
            for(unsigned n=0;n<10;++n) check_bag.Step(right,n==9);
            check(check_bag.filter()==initial,"Premature filter change");
            check_bag.Step(right);
            check(check_bag.filter()==initial+unsigned(count%2==0),"First repeat lost the room phase");
            first_filter.push_back(check_bag.filter()==initial?'2':'1');
            check_bag.Step(right);
            check(check_bag.filter()==initial+1,"Missing filter repeat after entry");
        }
        std::cout<<"First move bag "<<mode<<' '<<first_filter<<'\n';
    }
    auto bag=source;
    const auto draw=[&] {
        std::vector<std::uint8_t> pixels(512*272*4);
        check(renderer.Draw(bag,font,pixels,0),"Cannot draw GAME67");
        return pixels;
    };
    // Current-date order differs from storage order and includes a tie.
    // These gifts are unplaced. Store resets their candidate mark.
    constexpr unsigned up=0x10,left=0x80;
    constexpr int days[]{18,21,19,21,17,20,16};
    for (int i=1;i<=6;++i)
        check(bag.AwardGift(i%5,i<5?1:2,"AKI",2026,11,days[i])==i,"Missing dated gift");
    bag.Open(0,0);
    bag.Step(0);
    key(bag,left);
    const auto focus=[&](unsigned row,int slot) {
        check(bag.list_ready() && !bag.requested_action() && !bag.action_item() &&
              bag.selection()==row && bag.selected_item() && bag.selected_item()->slot==slot &&
              bag.scroll_offset()==float(62*(row>2 ? row-2 : 0)),"Wrong rebuilt row or cursor");
    };
    const auto status=[&](unsigned event,int slot) {
        select(bag,event-13);
        check(bag.requested_action()==event && bag.action_item() &&
              bag.action_item()==bag.selected_item() && bag.action_item()->slot==slot &&
              !bag.PlacementWord(slot,7),"Command retained a stale item or used a visible row as a slot");
        bag.CompleteAction();
        check(bag.slot_item(slot)->category==(event==15 ? 2 : 1),"Wrong candidate status");
    };
    check(bag.filter()==5 && bag.count()==7,"Missing date tab");
    focus(0,1);
    const auto unmarked=draw();
    status(15,1);
    focus(0,1);
    check(draw()!=unmarked,"Date tab did not repaint the new status");
    status(14,1);
    focus(0,1);
    check(draw()==unmarked,"Date tab retained the old mark");
    unsigned row=0;
    for (int slot:{1,3,5,2,0,4,6}) {
        focus(row,slot);
        if (slot!=4) status(15,slot);
        focus(row++,slot);
        key(bag,down);
    }
    focus(0,1);
    key(bag,left);
    check(bag.filter()==4 && bag.count()==6,"Missing marked candidates");
    focus(0,0);
    // Compare the icon and date inside the selected third row. Avoid the
    // adjacent description, which can wrap through the edge of its row.
    const auto bottom=[&] {
        const auto frame=draw();
        std::vector<std::uint8_t> result;
        for (int y=205;y<247;++y) {
            const auto line=frame.begin()+4*y*512;
            result.insert(result.end(),line+4*40,line+4*110);
            result.insert(result.end(),line+4*380,line+4*458);
        }
        return result;
    };
    key(bag,up);
    focus(5,6);
    const auto last=bottom();
    key(bag,up);
    focus(4,5);
    check(bottom()!=last,"Candidate samples cannot distinguish the two gifts");
    status(14,5);
    focus(4,6);
    check(bottom()==last,"Next candidate did not replace the removed row on screen");
    status(14,6);
    focus(3,3);
    key(bag,down);
    focus(0,0);
    status(14,0);
    focus(0,1);
    status(14,1);
    focus(0,2);
    key(bag,up);
    focus(1,3);
    status(14,3);
    focus(0,2);
    status(14,2);
    key(bag,circle);
    check(!bag.count() && !bag.selected_item() && bag.list_ready() && !bag.requested_action(),
          "Empty candidate list accepted a stale command");
    key(bag,right);
    focus(0,1);
    check(bag.filter()==5 && bag.count()==7 && draw()==unmarked,"Date tab changed after candidate edits");
    bag=source;

    // A full bag can trade its last gift. The receipt starts at the bottom
    // of the All tab but sorts first by date, above the older tied rows.
    {
        constexpr int last_slot=RoomInventory::slot_count-1;
        constexpr float end_offset=62.f*(last_slot-1);
        for (int i=1;i<=last_slot;++i)
            check(bag.AwardGiftOnDate(i%5,(i/5)%5,"AKI",0x261118)==i,"Missing full-bag gift");
        check(bag.GiftDestination(last_slot)==last_slot,"Full bag lost the offered slot");
        bag=bag.WithGiftSwap(last_slot,source.OfferGift(0),0x261119);
        bag.OpenGift(last_slot,0);
        bag.Step(0);
        const auto receipt_focus=[&](unsigned filter,unsigned row,int slot,float offset) {
            check(bag.viewing_gift() && bag.list_ready() && bag.filter()==filter &&
                  bag.count()==RoomInventory::slot_count && bag.selection()==row &&
                  bag.selected_item() && bag.selected_item()->slot==slot && bag.scroll_offset()==offset,
                  "Wrapped receipt selection is outside the viewport");
        };
        receipt_focus(1,last_slot,last_slot,end_offset);
        const auto tail=draw();
        bag.Step(down);
        receipt_focus(1,0,0,0.f);
        check(draw()!=tail,"Wrapping Down did not repaint the first receipt row");
        bag.Step(0);
        bag.Step(up);
        receipt_focus(1,last_slot,last_slot,end_offset);
        check(draw()==tail,"Wrapping Up did not restore the last receipt row");
        key(bag,left);
        receipt_focus(5,0,last_slot,0.f);
        const auto newest=draw();
        bag.Step(up);
        receipt_focus(5,last_slot,last_slot-1,end_offset);
        check(draw()!=newest,"The date tab hid the oldest selected gift");
        bag.Step(0);
        bag.Step(down);
        receipt_focus(5,0,last_slot,0.f);
        check(draw()==newest,"The date tab did not return to the received gift");
        key(bag,circle);
        receipt_focus(5,0,last_slot,0.f);
        key(bag,cross);
        const auto closed=bag.TakeGiftEvent();
        check(bag.closed() && closed && closed->id==35 && closed->argument==-1,
              "Closing the full receipt did not return to the exchange");

        // The home bag sorts the receipt first by date, but last by slot.
        // Its ID duplicates slot 0, so checking the ID alone can miss a bad deletion.
        constexpr int older=last_slot-1;
        const int received_id=source.slot_item(0)->id;
        check(bag.slot_item(older)!=nullptr,"Missing dated gift before receipt");
        const int older_id=bag.slot_item(older)->id;
        bag.Open(-1,0);
        bag.Step(0);
        key(bag,left);
        focus(0,last_slot);
        check(bag.filter()==5 && bag.count()==RoomInventory::slot_count &&
              bag.selected_item()->id==received_id && older_id!=received_id,"Wrong full home bag");
        status(15,last_slot);
        key(bag,up);
        focus(last_slot,older);
        status(15,older);
        const auto marked_tail=draw();
        select(bag,3);
        wait(bag,[&]{ return bag.active_discard_choice()==0; });
        key(bag,right); key(bag,circle); // No
        wait(bag,[&]{ return bag.actions_ready(); });
        check(bag.action_cursor()==3 && !bag.requested_action(),"Decline lost Discard");
        key(bag,down); key(bag,circle); // Return
        wait(bag,[&]{ return bag.list_ready(); });
        focus(last_slot,older);
        check(draw()==marked_tail,"Decline changed the date list or its focus");

        // Follow the first held Up repeat with a Left edge, keeping Up held.
        for (int tick=0;tick<11;++tick) bag.Step(up);
        focus(last_slot-2,older-2);
        bag.Step(up|left);
        bag.Step(0);
        focus(0,older);
        check(bag.filter()==4 && bag.count()==2,"Missing marked gifts after scrolling");
        status(14,older);
        focus(0,last_slot);
        check(bag.count()==1 && bag.selected_item()->id==received_id,"Unmark did not advance to the receipt");
        select(bag,3);
        wait(bag,[&]{ return bag.active_discard_choice()==0; });
        key(bag,circle);
        wait(bag,[&]{ return bag.requested_action()==16; });
        check(bag.action_item() && bag.action_item()->slot==last_slot && bag.action_item()->id==received_id,
              "Discard targeted the filtered row or the previously declined gift");
        bag.CompleteAction();
        check(!bag.count() && !bag.selected_item() && !bag.slot_item(last_slot) &&
              bag.slot_item(older) && bag.slot_item(older)->id==older_id && bag.slot_item(older)->category==1,
              "Discard changed the wrong marked gift");
        key(bag,right);
        focus(0,0);
        check(bag.filter()==5 && bag.count()==last_slot && bag.selected_item()->id==received_id,
              "Discard lost the older duplicate or retained the exchanged gift");
        key(bag,cross);
    }
    bag=source;
    bag.Open(0,0);
    bag.Step(0);
    const auto normal=draw();
    key(bag,cross);
    bag.OpenGift(0,0);
    bag.Step(0);
    const auto received=draw();
    check(received!=normal && bag.viewing_gift() && bag.selected_item()->slot==0,
          "The receipt still shows the ordinary commands");
    key(bag,cross);
    const auto event=bag.TakeGiftEvent();
    check(event && event->id==35 && event->argument==-1,"Wrong receipt event");
    bag.OpenGift(-1,0);
    bag.Step(0);
    key(bag,right);
    key(bag,right);
    const auto offer=draw();
    check(bag.filter()==1 && bag.selected_item()->slot==0 && offer!=received && offer!=normal,
          "Missing offer title or controls on the same row");
    key(bag,circle);
    wait(bag,[&]{return bag.actions_ready();});
    const auto actions=draw();
    key(bag,circle);
    wait(bag,[&]{return bag.active_confirmation()==0;});
    const auto prompt=draw();
    check(offer!=actions && offer!=prompt && actions!=prompt,"Missing offer SELECT or TRC");

    // Scroll directly to a last item beyond both the initial viewport and
    // a storage gap, then browse back without enabling mutation commands.
    bag=source;
    for (unsigned i=1;i<=3;++i)
        check(bag.AwardGift(i,1,"AKI",2026,11,19)==int(i),"Missing prior gift");
    const auto& item=*bag.slot_item(0);
    bag.StoreOutingGift(9,unsigned(item.id),item.fields[3]&0x0fffffffu,0x261120,item.name,item.description);
    bag.OpenGift(9,0);
    bag.Step(0);
    const auto scrolled=draw();
    check(bag.selection()==4 && bag.scroll_offset()==186.f && bag.selected_item()->slot==9,
          "Receipt did not open at the received row");
    key(bag,0x10);
    key(bag,0x10);
    check(bag.selection()==2 && bag.scroll_offset()>124.f && bag.scroll_offset()<186.f &&
          draw()!=scrolled && !bag.requested_action(),"Read-only inventory did not scroll");

    // Reuse the five gifts and the gap before slot 9. An offer can be
    // selected immediately after wrapping in either direction.
    key(bag,cross);
    const auto receipt=bag.TakeGiftEvent();
    check(bag.closed() && receipt && receipt->argument==-1,"Missing receipt close");
    bag.OpenGift(-1,0);
    bag.Step(0);
    key(bag,0x80); // Marked -> stored
    check(bag.filter()==3 && bag.count()==5 && !bag.selection(),"Missing stored offers");
    const auto top=draw();
    bag.Step(0x10);
    check(bag.selection()==4 && bag.selected_item()->slot==9 && bag.scroll_offset()==186.f &&
          draw()!=top,"Wrapped offer was hidden below the viewport");
    key(bag,down);
    check(!bag.selection() && bag.scroll_offset()==0.f && draw()==top,
          "Wrapped offer was hidden above the viewport");
    key(bag,down);
    key(bag,down);
    check(bag.selection()==2 && bag.scroll_offset()>0.f && bag.scroll_offset()<62.f,
          "An already visible offer lost its scrolling animation");
    for (unsigned i=0;i<3;++i) key(bag,0x10);
    select(bag,0);
    wait(bag,[&]{return bag.active_confirmation()==0;});
    key(bag,circle);
    wait(bag,[&]{return bag.closing();});
    const auto offered=bag.TakeGiftEvent();
    check(offered && offered->id==35 && offered->argument==9 && bag.slot_item(9),
          "Confirmed the wrong wrapped offer or removed it early");
    std::cout<<"Visible focus gift rows 5 selected "<<offered->argument<<" retained "<<bool(bag.slot_item(9))<<std::endl;
}
#include "room_inventory_away_test.inc"
}

int main(int argc, char** argv) try {
    using namespace dokodemo::gameplay;
    check(argc==4, "Expected game assets, font and test directory");
    const std::filesystem::path assets=argv[1], media=assets/"post-profile";
    CheckAwayInventory(assets);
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
    const auto font=dokodemo::load_test_font(argv[2]);
    const auto draw=[&] {
        std::vector<std::uint8_t> pixels(512*272*4);
        check(renderer.Draw(bag,font,pixels,0), "Cannot draw the active inventory");
        check(pixels[(512*3+4)*4]==143 && pixels[(512*80+100)*4]==220, "Header or selected row missing");
        return pixels;
    };

    check(bag.AwardGift(0,0,"AKI",2026,11,18)==0, "First gift");
    CheckGiftScreens(bag,renderer,font);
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

    // Reopen Discard while holding Right. Count ten action closing frames,
    // one prepare frame and ten prompt opening frames.
    for (bool late : {false,true}) {
        bag.Step(circle | (late ? 0u : right));
        for (unsigned i=0;i<21;++i) bag.Step(right);
        check(bag.active_discard_choice()==0,"Discard did not open on Yes");
        if (late) {
            bag.Step(right);
            check(bag.active_discard_choice()==0,"Right repeated early at age 21");
        }
        bag.Step(right|circle); // At age 22 the repeat takes priority.
        check(bag.active_discard_choice()==1 && !bag.requested_action(),
              "A simultaneous Circle accepted Yes instead of moving to No");
        bag.Step(circle);
        check(bag.active_discard_choice()==1,"Releasing Right repeated Circle");
        bag.Step(0);
        key(bag,circle);
        wait(bag,[&]{ return bag.actions_ready(); });
        check(bag.action_cursor()==3 && !bag.requested_action() && bag.count()==1 &&
              bag.selected_item() && bag.selected_item()->slot==0 && bag.selected_item()->id==18 &&
              bag.ExchangeableGifts()==std::vector<unsigned>{0},"Held decline lost the marked gift");
    }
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

    // Keep slot 0 as an unrelated stored item. Gift 102 can only use
    // spot 17, whose 1200 units accommodate four 300-unit copies.
    for (int slot=1;slot<=5;++slot)
        check(bag.AwardGift(4,2,"AKI",2026,11,19)==slot && bag.slot_item(slot)->id==102,
              "Missing duplicate gift");
    bag.Open(0,0);
    bag.Step(0);
    dokodemo::recovered::RngNativeOwner reference;
    rng.ApplyInitializerTimeT32(255,1,"Duplicate placement");
    reference.ApplyInitializerTimeT32(255,1,"Duplicate placement draw count");
    const auto place=[&](int slot,int draws) {
        select(bag,0);
        check(bag.requested_action()==13 && bag.action_item() && bag.action_item()->slot==slot,
              "Wrong placement target among duplicate gifts");
        if (!models.PlaceGift(media,calendar,bag,slot,rng,error)) throw std::runtime_error(error);
        bag.CompleteAction();
        for (int i=0;i<draws;++i) reference.NextC3234();
        check(rng.Snapshot().seed==reference.Snapshot().seed,"Unexpected placement draw count");
    };
    const auto full=[&] {
        std::vector<int> centers;
        std::vector<unsigned> handles;
        for (int slot=1;slot<=5;++slot) {
            const auto* row=bag.slot_item(slot);
            check(row && row->id==102,"Lost a duplicate");
            if (!row->fields[7]) continue;
            const auto handle=row->fields[6];
            check(row->fields[7]==0x20000011u && handle>=0x20000000u && handle<0x20000064u &&
                  std::find(handles.begin(),handles.end(),handle)==handles.end(),
                  "Wrong spot or shared model handle");
            handles.push_back(handle);
            const int x=int(row->fields[9]&0x0fffffffu);
            centers.push_back(x&0x08000000 ? x-0x10000000 : x);
        }
        std::sort(centers.begin(),centers.end());
        check(centers==std::vector<int>{-450,-150,150,450},"Direct placement lost an exact fit");
    };
    // One location draw, ten passes over n-2 pairs when n>2, and n+1 gaps.
    // Equality on the fourth placement must bypass the subset search.
    constexpr int draws[]{3,4,15,26};
    for (int slot=1;slot<=4;++slot) {
        key(bag,down);
        place(slot,draws[slot-1]);
    }
    full();
    check(bag.ExchangeableGifts()==std::vector<unsigned>{0,5},"Unexpected displacement at capacity");

    // Characterize current Windows overflow separately. Its strict subset
    // comparison leaves three copies. All 15 nonempty masks consume a draw.
    key(bag,down);
    place(5,30);
    const auto stored=bag.ExchangeableGifts();
    check(stored.size()==3 && stored.front()==0 && stored.back()<5 && bag.PlacementWord(5,6),
          "Unexpected overflow selection");
    for (auto slot:{stored[1],stored[2]})
        check(!bag.PlacementWord(int(slot),6) && bag.PlacementWord(int(slot),9)==0x20000000u,
              "Displaced copy retained a model or offset");

    // Replacing a stored copy in the remaining gap is direct placement again.
    key(bag,right);
    check(bag.filter()==2 && bag.count()==3,"Wrong placed count after overflow");
    key(bag,right);
    key(bag,down);
    place(int(stored[1]),26);
    full();
    check(bag.filter()==3 && bag.count()==2 && bag.ExchangeableGifts()==std::vector<unsigned>{0,stored[2]},
          "Refilling the gap displaced another gift");
    key(bag,cross);

    std::cout << "Gift placed, stored, marked, retained, discarded and slot reused. Five graph round trips.\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
