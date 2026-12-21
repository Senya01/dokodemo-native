template<class Step>
void OpenLinkedStayMenu(dokodemo::gameplay::BootToDisplay& boot, const Step& step) {
    for (unsigned i=0;i<60 && !boot.RoomTeaching().menu_open;++i) {
        step(0x20);
        for (unsigned tick=0;tick<9;++tick) step();
    }
    Require(boot.RoomTeaching().menu_open && boot.RoomTeaching().menu_cursor==0,
            "Missing active room menu");
}

template<class Step>
void SaveLinkedStayRoom(dokodemo::gameplay::BootToDisplay& boot, const Step& step, const unsigned& saves) {
    OpenLinkedStayMenu(boot,step);
    const auto rest=[&](unsigned ticks) { while (ticks--) step(); };
    const auto press=[&](unsigned key) { step(key); step(); };
    rest(14);
    press(0x10);
    Require(boot.RoomTeaching().menu_cursor==6,"The active room cannot select System");
    press(0x2000); rest(30); press(0x40); press(0x2000);
    for (unsigned i=0;i<200 && !saves;++i) step();
    Require(saves==1,"System must publish exactly one save");
}
