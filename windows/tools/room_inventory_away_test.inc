// Included after the input helpers in room_inventory_routes_tests.cpp.
void CheckAwayInventory(const std::filesystem::path& assets) {
    constexpr unsigned up=0x10;
    RoomInventory bag;
    std::string error;
    if (!bag.Load(assets,error)) throw std::runtime_error(error);
    check(bag.AwardGift(0,0,"AKI",2026,11,18)==0 && bag.AwardGift(0,1,"AKI",2026,11,19)==1 &&
          bag.slot_item(0) && bag.slot_item(1),
          "Missing inventory rows for the outing");
    const auto first=bag.slot_item(0)->fields;
    const auto second=bag.slot_item(1)->fields;
    bag.Open(-1,circle,true);
    bag.Step(circle);
    bag.Step(circle);
    bag.Step(0);
    check(bag.list_ready() && bag.count()==2 && bag.action_count()==3,
          "An outing must open the list with three available actions");
    // 3691C skips the placement and storage labels and keeps the remaining order.
    for (unsigned row=0; row<3; ++row)
        check(!bag.VisibleActionLabel(row).empty() && bag.VisibleActionLabel(row)==RoomInventory::ActionLabel(row+2),
              "Wrong outing action label");
    check(bag.VisibleActionLabel(3).empty(), "Extra outing action label");

    key(bag,down);
    key(bag,circle);
    wait(bag,[&]{ return bag.actions_ready(); });
    key(bag,cross);
    check(bag.actions_ready() && bag.action_cursor()==0, "Cross dismissed the outing action panel");
    key(bag,up);
    check(bag.action_cursor()==2, "Up did not wrap to the last outing action");
    key(bag,down);
    check(!bag.action_cursor(), "Down did not wrap to the first outing action");
    for (unsigned frame=0; frame<16; ++frame) bag.Step(down);
    bag.Step(0);
    check(bag.action_cursor()==2, "Held Down did not stop at the last outing action");
    key(bag,circle);
    wait(bag,[&]{ return bag.list_ready(); });
    check(!bag.requested_action() && bag.selected_item() && bag.selected_item()->fields==second,
          "Cancelling changed the selected gift");

    select(bag,0);
    check(bag.requested_action()==15 && bag.action_item() && bag.action_item()->slot==1 &&
          bag.action_item()->fields==second, "First outing action must request exchange marking");
    bag.CompleteAction();
    check(bag.selected_item() && bag.selected_item()->category==2 &&
          bag.ExchangeableGifts()==std::vector<unsigned>{1,0}, "Outing exchange priority was lost");
    const auto marked=bag.selected_item()->fields;
    check(marked[5]==0x10000001u && !marked[6] && !marked[7], "Exchange marked a room placement");

    select(bag,1);
    wait(bag,[&]{ return bag.active_discard_choice()==0; });
    key(bag,right);
    check(bag.active_discard_choice()==1, "Could not decline outing discard");
    key(bag,circle);
    wait(bag,[&]{ return bag.actions_ready(); });
    check(bag.action_count()==3 && bag.action_cursor()==1 && !bag.requested_action() &&
          bag.selected_item() && bag.selected_item()->fields==marked,
          "Declining discard lost the gift or the second outing action");
    key(bag,circle);
    wait(bag,[&]{ return bag.active_discard_choice()==0; });
    key(bag,circle);
    wait(bag,[&]{ return bag.requested_action()==16; });
    check(bag.action_item() && bag.action_item()->slot==1 && bag.action_item()->fields==marked,
          "Outing discard removed the wrong row or removed it too early");
    bag.CompleteAction();
    check(bag.count()==1 && !bag.slot_item(1) && bag.selected_item() && bag.selected_item()->fields==first,
          "Discard did not preserve the other gift");
    key(bag,cross);
    check(bag.closed(), "Outing inventory did not close");

    bag.Open(-1,0);
    wait(bag,[&]{ return bag.list_ready(); });
    check(bag.action_count()==5, "Lost home actions after returning from an outing");
    for (unsigned row=0; row<5; ++row)
        check(bag.VisibleActionLabel(row)==RoomInventory::ActionLabel(row), "Wrong home action label");
    for (unsigned row=0; row<2; ++row) {
        auto home=bag;
        select(home,row);
        check(home.requested_action()==13+row && home.action_item() && home.action_item()->slot==0,
              "Home command retained the outing action offset");
    }
}
