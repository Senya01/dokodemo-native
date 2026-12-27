// Load the placed souvenir produced by --session-away-place. Each outcome
// runs in a fresh installation and writes only through the room's System menu.
int CheckTripInventory(const std::filesystem::path& game,const std::filesystem::path& input,unsigned action) {
    using namespace dokodemo::gameplay;
    constexpr unsigned up=0x10, right=0x20, down=0x40, circle=0x2000, cross=0x4000;
    constexpr int roof=12;
    const auto output=game/"savedata"/"UCJS10002000";
    Require(action==0 || action==15 || action==16,"Unknown outing inventory action");
    Require(!std::filesystem::exists(output),"Trip inventory needs a fresh installation");
    const auto original=ReadRetailSlot(input);
    const auto saved=DecodeTestSlot(original);
    const auto initial=saved->profile.SavedAt();
    const auto before=RoomSaveOwners::FromActorGraph(saved->actor);
    const auto& source=before.inventory.children.at(0).children;
    const auto& first=source.at(0).children.at(0);
    const auto& gift=source.at(1).children.at(0).children;
    const int id=int(gift.at(0).word&0x0fffffffu);
    const int first_id=int(first.children.at(0).word&0x0fffffffu);
    const auto mounted=[](std::uint32_t handle) { return handle>=0x20000000u && handle<0x20000064u; };
    Require(saved->profile.ReadProfile().actor==0 && (id==112 || id==117) &&
            first_id!=id && !first.children.at(7).word && gift.size()==10 &&
            !gift[1].text.empty() && !gift[2].text.empty() && gift[4].word>0x20000000u &&
            gift[5].word==0x10000000u && mounted(gift[6].word) && gift[9].word>>28==2 &&
            (id==112 ? gift[7].word==0x20000011u && gift[8].word==0x20000005u
                     : gift[7].word==0x20000006u && !gift[8].word),
            "Expected Toro's placed rooftop souvenir in slot 1");

    const auto field=[](const RoomDepartureEvent& event,std::string_view key) {
        for(const auto& [name,value]:event.values) if(key==name) return value;
        throw std::runtime_error("Missing trip inventory event field");
    };
    const auto open_bag=[&](ResumeDayRoom& owner,unsigned count,int slot,int category) {
        owner.OpenMenu();
        owner.Key(up); owner.Key(up);
        Require(owner.room.teaching_snapshot().menu_cursor==5,"Wrong inventory row on the room menu");
        owner.Key(circle);
        owner.Until([&]{return owner.room.inventory_snapshot().list_ready;},"Inventory did not open");
        auto bag=owner.room.inventory_snapshot();
        Require(bag.filter==1 && bag.count==count && bag.slot==0 && bag.id==first_id && bag.category==1,
                "The first gift or the inventory count changed");
        if(slot>=0) {
            owner.Key(down);
            bag=owner.room.inventory_snapshot();
            Require(bag.list_ready && bag.slot==slot && bag.id==id && bag.category==category,
                    "Unexpected souvenir in the inventory");
        }
    };
    const auto close_bag=[&](ResumeDayRoom& owner,int scene) {
        const auto old=owner.room.activity_snapshot().serial;
        owner.Key(cross);
        owner.Until([&]{
            const auto a=owner.room.activity_snapshot();
            return !owner.room.inventory_snapshot().visible && a.inputs.scene==scene &&
                   a.serial>old && a.started_command;
        },"Closing the inventory did not resume activity in the same scene",6400);
    };
    const auto panel=[&](ResumeDayRoom& owner,unsigned rows) {
        owner.Key(circle);
        owner.Until([&]{return owner.room.inventory_snapshot().actions_ready;},"No item actions");
        const auto current=owner.room.inventory_snapshot();
        Require(!current.action_cursor,"Item actions opened on the wrong row");
        // Up from the first row wraps to the last visible row. This also
        // distinguishes the two menus without reading an internal mode flag.
        owner.Key(up);
        const auto last=owner.room.inventory_snapshot();
        Require(last.actions_ready && last.action_cursor+1==rows,"Incorrect number of item actions");
        return last.action_cursor+1;
    };

    auto run=std::make_unique<ResumeDayRoom>(game,*saved,initial);
    run->Start(1,1);
    Require(!run->room.activity_snapshot().inputs.scene,"Trip did not start at home");
    run->OpenMenu(); run->Key(down); run->Key(circle);
    run->Until([&]{return run->room.conversation_snapshot().option_count>=2;},"No destination choices");
    const auto home=run->room.activity_snapshot().serial;
    run->Key(circle);
    run->Until([&]{
        const auto a=run->room.activity_snapshot();
        return a.inputs.scene==roof && a.serial>home && a.started_command && a.remaining_ticks>3;
    },"Toro did not reach the rooftop",6400);
    Require(run->destination && field(*run->destination,"kind")==roof,"Wrong outing destination");
    open_bag(*run,2,1,0);
    const auto away_rows=panel(*run,3);
    run->Key(circle);
    run->Until([&]{return run->room.inventory_snapshot().list_ready;},"Outing cancel did not return to the list");
    const auto cancelled=run->room.inventory_snapshot();
    Require(cancelled.slot==1 && cancelled.id==id && cancelled.category==0 && run->inventory_actions.empty(),
            "Cancellation changed the placed souvenir");

    panel(*run,3);
    run->Key(down);
    Require(!run->room.inventory_snapshot().action_cursor,"Outing cursor did not wrap down");
    run->Key(down); run->Key(circle);
    run->Until([&]{return run->room.inventory_snapshot().discard_choice==0;},"No discard confirmation");
    run->Key(right);
    Require(run->room.inventory_snapshot().discard_choice==1,"Could not select No");
    run->Key(circle);
    run->Until([&]{return run->room.inventory_snapshot().actions_ready;},"Decline did not reopen item actions");
    const auto declined=run->room.inventory_snapshot();
    Require(declined.action_cursor==1 && declined.slot==1 && declined.id==id && declined.category==0 &&
            run->inventory_actions.empty(),"Declining discard changed the item or lost its action focus");

    if(action==0) run->Key(down);
    if(action==15) run->Key(up);
    run->Key(circle);
    if(action==16) {
        run->Until([&]{return run->room.inventory_snapshot().discard_choice==0;},"No second discard confirmation");
        Require(run->inventory_actions.empty(),"The souvenir was removed before confirmation");
        run->Key(circle);
    }
    run->Until([&]{return run->room.inventory_snapshot().list_ready;},"No inventory after the final choice");
    const auto result=run->room.inventory_snapshot();
    const unsigned count=action==16 ? 1 : 2;
    const int category=action==0 ? 0 : action==15 ? 2 : -1;
    Require(result.count==count && (action==16 ? result.slot==0 && result.id==first_id && result.category==1
                                             : result.slot==1 && result.id==id && result.category==category),
            "Wrong live inventory after the outing action");
    const auto events=run->inventory_actions.size();
    Require(events==unsigned(action!=0) && !run->saves,"Unexpected inventory action or automatic save");
    if(action) {
        const auto& event=run->inventory_actions.front();
        Require(field(event,"event")==int(action) && field(event,"id")==id && field(event,"slot")==1 &&
                event.text.size()==1,"Wrong applied outing inventory event");
    }
    close_bag(*run,roof);

    // Observe the actual 3A91 registration during the manual return, including
    // the no-placement case. The room reports an inventory slot, not a model handle.
    run->OpenMenu(); run->Key(down);
    Require(run->room.teaching_snapshot().menu_cursor==2,"Return home was unavailable");
    const auto away=run->room.activity_snapshot().serial;
    int rebound=-2;
    for(unsigned tick=0;tick<6400;++tick) {
        run->Step(tick==1?circle:0);
        for(const auto& event:run->room.departure_events()) if(std::string_view(event.name)=="inventory") {
            Require(rebound==-2,"Room inventory was registered twice");
            rebound=field(event,"slot");
        }
        const auto a=run->room.activity_snapshot();
        if(!a.inputs.scene && a.serial>away && a.started_command) break;
    }
    const auto returned=run->room.activity_snapshot();
    Require(!returned.inputs.scene && returned.serial>away && returned.started_command &&
            (action ? rebound==-1 : rebound>=0),"Wrong model registration or activity on the return home");
    run->Save();
    Require(run->saves==1 && run->inventory_actions.size()==events,"Repeated item action or save");
    const auto written=ReadRetailSlot(output);
    const auto reload=DecodeTestSlot(written);
    Require(reload->profile.ReadProfile().actor==0 && reload->profile.SavedAt()==initial,
            "The saved companion or calendar changed");
    const auto after=RoomSaveOwners::FromActorGraph(reload->actor);
    const auto& rows=after.inventory.children.at(0).children;
    Require(rows.size()==source.size() && EncodeKscSaveGraph(rows.at(0).children.at(0))==EncodeKscSaveGraph(first),
            "The original gift changed during the outing");
    int slot=-1;
    for(std::size_t i=1;i<rows.size();++i) {
        const auto& fields=rows[i].children.at(0).children;
        if(!fields.at(0).word) continue;
        Require(action!=16 && slot<0 && fields.size()==10,"An unexpected gift survived the outing");
        for(unsigned j=0;j<=4;++j)
            Require(fields[j].word==gift[j].word && fields[j].text==gift[j].text,
                    "The saved souvenir lost its identity, text or acquisition date");
        slot=int(i);
        // Bind allocates the handle again. Only the placement and transform persist.
        Require(fields[8].word==gift[8].word && (action==0
                ? mounted(fields[6].word) && fields[5].word==gift[5].word &&
                  fields[7].word==gift[7].word && fields[9].word==gift[9].word && rebound==slot
                : fields[5].word==0x10000001u && !fields[6].word && !fields[7].word &&
                  fields[9].word==0x20000000u),"Wrong saved souvenir placement or exchange mark");
    }
    Require((slot<0)==(action==16),"Wrong saved souvenir count");
    if(action) {
        const auto& row=rows.at(action==16?1:slot).children.at(0);
        const auto bytes=EncodeKscSaveGraph(row);
        const auto& receipt=run->inventory_actions.front().text.front();
        Require(bytes.size()==receipt.size() && !std::memcmp(bytes.data(),receipt.data(),bytes.size()),
                "The saved row differs from the outing action");
    }
    run.reset();

    auto cold=std::make_unique<ResumeDayRoom>(game,*reload,initial);
    cold->Start(1,1);
    cold->Rest(12);
    Require(!cold->room.activity_snapshot().inputs.scene && Visible(cold->frame,((cold->frames-1)%2)*surface).visible,
            "No visible home scene after reloading the outing");
    open_bag(*cold,count,slot,category);
    const auto home_rows=panel(*cold,5);
    cold->Key(circle);
    cold->Until([&]{return cold->room.inventory_snapshot().list_ready;},"Home action cancel failed");
    close_bag(*cold,0);
    Require(!cold->saves && cold->inventory_actions.empty() && ReadRetailSlot(input)==original &&
            ReadRetailSlot(output)==written,"Viewing the restored bag changed a gift or slot");
    std::cout<<"Trip inventory actor 0 scene "<<roof<<" item "<<id<<" action "<<action
             <<" rows "<<away_rows<<" cancelled 1 declined 1 events "<<events<<" rebound "<<rebound
             <<" slot "<<slot<<" category "<<category<<" items "<<result.count<<" home rows "<<home_rows
             <<" saves 1 reload "<<cold->restored<<std::endl;
    return 0;
}
