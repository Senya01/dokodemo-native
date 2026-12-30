#include "gameplay/room_menu.h"
#include "gameplay/room_input_gate.h"

int RoomMenuMatrixTests(const std::filesystem::path& game) {
    using dokodemo::gameplay::RoomMenu;
    constexpr unsigned up=0x10, right=0x20, down=0x40, left=0x80, circle=0x2000, cross=0x4000;
    struct Choice { int column, result; };
    struct Row { int index; std::vector<Choice> choices; };
    RoomMenu menu;
    std::string error;
    if (!menu.Load(game/"assets/game/post-profile",error)) throw std::runtime_error(error);
    std::vector<std::uint8_t> vram(2*surface);
    std::set<int> results;
    unsigned actions=0;
    std::array<unsigned,17> dispatches{};
    for (unsigned flags=0; flags!=16; ++flags) {
        const bool away=(flags&1)!=0, archived=(flags&2)!=0;
        const bool mounted=(flags&4)!=0, restricted=(flags&8)!=0;
        // BOOT D8410 / D8480. Keep the physical indices across skipped rows.
        // 12C90 uses 3E35C (banks 1..10). 13468 always permits the fourth entry.
        Row notebook{restricted?1:3,{{0,3},{1,4},{2,6}}};
        if (restricted || archived) notebook.choices.push_back({3,7});
        Row system{restricted?3:6,{{0,13}}};
        if (mounted) system.choices.push_back({1,14}); // 1309C / 13698
        system.choices.push_back({2,15});
        std::vector<Row> rows;
        if (restricted) {
            rows={{0,{{0,16}}},notebook,{2,{{0,5}}},system};
        } else {
            // 128A8 selects one travel row. 12E4C / 12F20 have no active GAME49 session here.
            rows={{0,{{0,0}}},{away?2:1,{{0,away?1:2}}},notebook,
                  {4,{{0,8},{1,9},{2,10},{3,11}}},{5,{{0,5}}},system};
        }
        std::set<std::uint64_t> screens;
        int target=-1;
        auto check=[&](bool ok,const char* message) {
            if (ok) return;
            std::ostringstream out;
            out<<"RoomMenu "<<message<<" away="<<away<<" archived="<<archived<<" mounted="<<mounted
               <<" restricted="<<restricted<<" target="<<target<<" row="<<menu.cursor()
               <<" column="<<menu.column();
            throw std::runtime_error(out.str());
        };
        auto position=[&](int row,int column=0,bool popup=false) {
            const bool friends=popup && !restricted && row==4;
            check(menu.active() && !menu.boundary_pc() && menu.cursor()==row && menu.column()==column &&
                  menu.in_submenu()==popup &&
                  menu.notebook_column()==(popup && row==notebook.index?column:-1) &&
                  menu.friends_column()==(friends?column:-1) && menu.friends_ready()==friends,
                  "unexpected selection");
        };
        auto wait=[&](int frames) {
            for (int i=0;i<frames;++i)
                check(!menu.Step(0) && menu.active() && menu.effects().empty(),"unexpected idle step");
        };
        auto open=[&] {
            menu.Open(0,away,archived,mounted,restricted);
            check(menu.effects()==std::vector<unsigned>{13},"opening cue");
            wait(10);
            position(0);
        };
        auto tap=[&](unsigned button,unsigned cue,int frames=1) {
            check(!menu.Step(button) && menu.effects()==std::vector<unsigned>{cue},"button or cue");
            wait(frames);
        };
        auto close=[&](unsigned button,int expected) {
            const int row=menu.cursor(), column=menu.column();
            const unsigned cue=expected<0?5u:4u;
            check(!menu.Step(button) && menu.effects()==std::vector<unsigned>{cue,14},"closing cue");
            wait(9);
            const auto result=menu.Step(0);
            check(result && *result==expected && !menu.active() && menu.effects().empty(),"closing result");
            check(!menu.Step(0) && menu.effects().empty(),"repeated result");
            using Event=dokodemo::gameplay::RoomInputEvent;
            dokodemo::gameplay::RoomInputGate gate;
            gate.SetMenuEnabled(true);
            const dokodemo::gameplay::RoomInputFrame frame{true,true,false,!restricted};
            check(gate.Step(right,frame)==Event::menu && gate.Step(0,frame)==Event::none,
                  "room did not pass control to the menu");
            const auto response=gate.Step(0,frame,result);
            if(expected<0) {
                check(response==Event::none && gate.Step(0,frame)==Event::none && gate.room_controls_ready(),
                      "cancellation did not release the room");
                return *result;
            }
            constexpr Event event[]{
                Event::teaching,Event::return_home,Event::outing,Event::notebook,Event::notebook,
                Event::inventory,Event::notebook,Event::notebook,Event::friends_action,Event::friends_action,
                Event::friends_action,Event::friends_action,Event::none,Event::options,Event::save_request,
                Event::save_request,Event::departed_action
            };
            const auto follow=gate.Step(0,frame);
            const bool delayed=expected<=2 || (expected>=8 && expected<=11);
            check(response==(delayed?Event::none:event[expected]) &&
                  follow==(delayed?event[expected]:Event::none) && gate.Step(0,frame)==Event::none,
                  "menu dispatched the wrong owner or repeated a result");
            const auto owner=[](Event value) {
                switch(value) {
                case Event::teaching: return "teaching";
                case Event::return_home: return "return_home";
                case Event::outing: return "outing";
                case Event::notebook: return "notebook";
                case Event::inventory: return "inventory";
                case Event::options: return "options";
                case Event::friends_action: return "friends_action";
                case Event::save_request: return "save_request";
                case Event::departed_action: return "departed_action";
                default: throw std::runtime_error("Missing menu owner");
                }
            };
            std::cout<<"Room menu pick "<<flags<<' '<<row<<' '<<column<<' '<<*result<<' '
                     <<owner(response==Event::none ? follow : response)<<' '<<(response==Event::none ? 2:1)<<'\n';
            ++dispatches[*result];
            return *result;
        };

        // 94F90 counts held samples even while a menu clip has control.
        // At ages 10, 12, ... the selection may repeat, but may not wrap.
        auto hold=[&](unsigned button,int frames) {
            for(int i=0;i<frames;++i)
                check(!menu.Step(button) && menu.active() && menu.effects().empty(),
                      "premature motion on held direction");
        };
        unsigned repeats=0;
        auto repeat=[&](unsigned button) {
            check(!menu.Step(button) && menu.effects()==std::vector<unsigned>{6},
                  "missing directional repeat");
            ++repeats;
        };
        menu.Open(0,away,archived,mounted,restricted);
        hold(down,10);
        position(0);
        repeat(down);
        position(rows[1].index);
        hold(down,1);
        repeat(down);
        position(rows[2].index);
        wait(1);
        close(cross,-1);

        // A press on the opening sample itself has age 11 on the first input frame.
        menu.Open(right|down,away,archived,mounted,restricted);
        hold(down,11);
        position(0);
        repeat(down);
        position(rows[1].index);
        wait(1);
        close(cross,-1);

        menu.Open(0,away,archived,mounted,restricted);
        hold(up,13);
        position(0);
        wait(1);
        tap(up,6);
        position(rows.back().index);
        close(cross,-1);

        // Every submenu takes 21 frames. Accept an age-20 repeat as it becomes
        // ready. Releasing during the clip must discard all earlier samples.
        open();
        for (const auto& row:rows) {
            position(row.index);
            if (row.choices.size()>1) {
                tap(circle,4,0);
                hold(down,20);
                repeat(down);
                position(row.index,row.choices[1].column,true);
                hold(down,1);
                if (row.choices.size()==2) {
                    hold(down,7);
                    position(row.index,row.choices.back().column,true);
                } else {
                    repeat(down);
                    position(row.index,row.choices[2].column,true);
                }
                wait(1);
                tap(left,5);
                tap(right,4,0);
                hold(down,16);
                wait(1);
                hold(down,10);
                position(row.index,0,true);
                repeat(down);
                position(row.index,row.choices[1].column,true);
                wait(1);
                tap(cross,5);
            }
            tap(down,6);
        }
        close(cross,-1);

        std::cout<<"Room menu repeats "<<flags<<' '<<repeats<<'\n';

        // The room hands off its current sample. Exercise both repeat
        // phases over short and long presses, including the hidden row.
        unsigned resumed=0;
        std::string first_move;
        for (unsigned count=1;count<=37;++count) {
            dokodemo::gameplay::DirectionRepeats room;
            for (unsigned n=1;n<count;++n) room.Tick(down);
            room.Tick(right|down);
            menu.Open(right|down,away,archived,mounted,restricted,room.samples());
            hold(down,10);
            position(0);
            const bool due=(count%2)==0;
            check(!menu.Step(down) && menu.effects().size()==unsigned(due),"first room repeat");
            position(rows[unsigned(due)].index);
            first_move.push_back(menu.effects().empty()?'2':'1');
            check(!menu.Step(down) && menu.effects().size()==unsigned(!due),"second room repeat");
            position(rows[1].index);
            wait(1);
            close(cross,-1);
            ++resumed;
        }
        check(resumed==37,"incomplete room handoff");
        std::cout<<"First move menu "<<flags<<' '<<first_move<<'\n';
        std::cout<<"Input menu "<<flags<<" lengths "<<resumed<<'\n';

        // Check both wrap directions and both ways to leave a popup before committing anything.
        open();
        for (auto it=rows.rbegin();it!=rows.rend();++it) {
            tap(up,6);
            position(it->index);
        }
        for (const auto& row:rows) {
            position(row.index);
            if (row.choices.size()>1) {
                tap(right,4,21);
                position(row.index,0,true);
                for (auto it=row.choices.rbegin();it!=row.choices.rend();++it) {
                    tap(up,6);
                    position(row.index,it->column,true);
                }
                for (const auto& choice:row.choices) {
                    position(row.index,choice.column,true);
                    tap(down,6);
                }
                position(row.index,0,true);
                tap(up,6);
                tap(away?cross:left,5);
                position(row.index);
            }
            tap(down,6);
        }
        position(0);
        close(away?left:cross,-1);

        // Capture the home Notebook in both archive states. The departed
        // four-choice version is a control even without an archive.
        if(!away && mounted && (!restricted || !archived)) {
            auto capture=[&](const RoomMenu& state) {
                std::fill(vram.begin()+surface,vram.end(),std::uint8_t{});
                check(state.Draw(vram,surface),"notebook capture");
            };
            // MMENU uses unscaled white face sprites above a tinted backing
            // when selected. Bounds are inclusive and exclude the shadow.
            auto label=[&](int x,int y,int w,int h,std::array<int,5> expected,int minimum) {
                std::array<int,5> ink{0,480,272,-1,-1};
                int backing=0;
                for(int j=y;j<y+h;++j) for(int i=x;i<x+w;++i) {
                    const auto* p=vram.data()+surface+4*(512*j+i);
                    if(p[0]==255 && p[1]==255 && p[2]==255) {
                        ++ink[0];
                        ink[1]=std::min(ink[1],i); ink[2]=std::min(ink[2],j);
                        ink[3]=std::max(ink[3],i); ink[4]=std::max(ink[4],j);
                    }
                    if(restricted ? (p[0]<40 && p[1]>=100 && p[2]<70) :
                                     (p[0]>215 && p[1]<100 && p[2]<61)) ++backing;
                }
                check(ink==expected,"wrong or clipped Notebook label");
                check(backing>=minimum,"Notebook label missing its selected backing");
            };
            open();
            tap(down,6);
            if(!restricted) tap(down,6);
            wait(8);
            position(notebook.index);
            capture(menu);
            const int parent_y=restricted?80:109;
            label(9,parent_y,108,33,{511,16,parent_y+8,115,parent_y+27},1000);
            const std::vector<std::uint8_t> parent(vram.begin()+surface,vram.end());
            auto compare=[&](int y,int from,int width) {
                const auto p=parent.data()+4*(512*y+from);
                check(std::equal(p,p+4*width,vram.data()+surface+4*512*y),
                      "lost or displaced Notebook parent");
            };
            tap(circle,4,0);
            for(int f=0;f<=21;++f) {
                if(f) wait(1);
                capture(menu);
                // Even at full width popup node 105 begins at x=117.
                for(int y=0;y<272;++y) compare(y,0,117);
            }
            tap(up,6);
            position(notebook.index,notebook.choices.back().column,true);
            capture(menu);
            if(restricted || archived) {
                const int y=restricted?122:149;
                label(151,y,160,30,{587,158,y+6,294,y+22},1000);
            } else label(167,135,96,31,{312,174,143,250,159},300);
            tap(cross,5);
            position(notebook.index);
            if(!restricted) {
                auto closing=menu;
                check(!closing.Step(cross),"early parent close");
                for(int f=1;f<=5;++f) check(!closing.Step(0),"short parent close");
                capture(closing);
                // Clip 1 frame 5 translates the parent 76 pixels left.
                for(int y=115;y<138;++y) compare(y,76,41);
            }
            close(cross,-1);
        }

        // Simultaneous edges are outside the single-button count. The Windows
        // input path can combine Right with a face button on the same frame.
        open();
        hold(right|circle,1); // Right suppresses Circle on the first direct command.
        wait(1);
        position(0);
        for (std::size_t n=0;n<rows.size() && rows[n].index!=notebook.index;++n) tap(down,6);
        position(notebook.index);
        tap(right|cross,4,21);
        position(notebook.index,0,true);
        tap(right|cross,5);
        position(notebook.index);
        close(cross,-1);

        // Every ready position, including the parent of an openable submenu.
        // Codes 0..6 are main rows, 7..34 are physical submenu cells,
        // 35..51 are returned commands and 52 means the menu closed on cancel.
        const auto cursor=[&] {
            check(menu.active() && !menu.boundary_pc(),"lost menu while sampling cursor");
            return menu.in_submenu()?7+4*menu.cursor()+menu.column():menu.cursor();
        };
        constexpr unsigned probes[]={up,down,left,right,cross,circle};
        const auto terminal=[](int result){ return result==-1?52:35+result; };
        for (std::size_t i=0;i<rows.size();++i) {
            const auto& row=rows[i];
            const bool popup=row.choices.size()>1;
            for (int j=-1;j<(popup?int(row.choices.size()):0);++j) {
                const bool parent=popup && j<0;
                const auto& choice=row.choices[j<0?0:j];
                target=parent?-1:choice.result;
                std::vector<int> ends;
                int start=-1;
                for (unsigned button:probes) {
                    open();
                    for (std::size_t n=0;n<i;++n) tap(down,6);
                    position(row.index);
                    if (j>=0) {
                        tap(circle,4,21);
                        for (int n=0;n<j;++n) tap(down,6);
                    }
                    wait(8);
                    position(row.index,j<0?0:choice.column,j>=0);
                    if (start<0) start=cursor();
                    check(cursor()==start,"button probes started on different entries");
                    if (button==circle && !parent) {
                        std::fill(vram.begin()+surface,vram.end(),std::uint8_t{});
                        check(menu.Draw(vram,surface),"drawing selection");
                        const auto frame=Visible(vram,surface);
                        check(frame.visible && screens.insert(frame.hash).second,"blank or indistinguishable selection");
                        ends.push_back(terminal(close(button,target)));
                        results.insert(target);
                        ++actions;
                        continue;
                    }
                    if (button==left || button==cross) {
                        if (j<0) {
                            ends.push_back(terminal(close(button,-1)));
                            continue;
                        }
                        tap(button,5);
                        position(row.index);
                    } else if (button==up || button==down) {
                        tap(button,6);
                        const auto next=[&](std::size_t n,std::size_t count) {
                            return (n+(button==up?count-1:1))%count;
                        };
                        if (j<0) position(rows[next(i,rows.size())].index);
                        else position(row.index,row.choices[next(j,row.choices.size())].column,true);
                    } else if (parent) {
                        tap(button,4,21);
                        position(row.index,0,true);
                    } else {
                        hold(button,1);
                        wait(1);
                        position(row.index,j<0?0:choice.column,j>=0);
                        check(cursor()==start,"Right changed a command or submenu");
                    }
                    ends.push_back(cursor());
                    if (menu.in_submenu()) tap(cross,5);
                    close(cross,-1);
                }
                std::cout<<"Room menu buttons "<<flags<<' '<<start;
                check(ends.size()==6,"missing room menu probe");
                for (std::size_t n=0;n<ends.size();++n) std::cout<<' '<<probes[n]<<' '<<ends[n];
                std::cout<<'\n';
            }
        }
    }
    // One occupied home session after the introduction. Keep both controllers
    // alive across Save and Return to Title, outside the per-cell counts.
    {
        using Event=dokodemo::gameplay::RoomInputEvent;
        const dokodemo::gameplay::RoomInputFrame home{true,true,false,true};
        dokodemo::gameplay::RoomInputGate gate;
        dokodemo::gameplay::DirectionRepeats directions;
        gate.SetMenuEnabled(true);
        const auto sample=[&](unsigned buttons,Event expected=Event::none,std::optional<int> result={}) {
            directions.Tick(buttons);
            const auto closed=menu.active()?menu.Step(buttons):std::optional<int>{};
            const auto event=gate.Step(buttons,home,closed);
            Require(closed==result && event==expected,"Unexpected input during Save and Return to Title");
            if(event==Event::menu) menu.Open(buttons,false,false,true,false,directions.samples());
        };
        for(int command:{14,15}) {
            sample(right,Event::menu);
            for(int i=0;i<10;++i) sample(0);
            sample(up); sample(0); sample(circle);
            for(int i=0;i<21;++i) sample(0);
            sample(command==14?down:up);
            Require(menu.in_submenu() && menu.cursor()==6 && menu.column()==command-13,
                    "System did not select the expected occupied-room command");
            sample(0);
            for(int i=0;i<10;++i) sample(circle); // Confirm and hold through the closing clip.
            sample(circle,Event::save_request,command);
            Require(!menu.active() && !gate.room_controls_ready(),"System command released control early");
            if(command==14) {
                gate.SaveCompleted(); // Same-tick success notification from PostProfile.
                Require(gate.room_controls_ready() && !gate.shows_save_notice(),"Save kept the room locked");
                sample(circle); // Still held, so no fresh contact with the resident.
                sample(0);
            }
        }
    }
    // D9818 has 17 dispatch addresses, but no menu entry selects the no-op at index 12.
    Require(actions==172 && results==std::set<int>{0,1,2,3,4,5,6,7,8,9,10,11,13,14,15,16},
            "Incomplete room menu action matrix");
    Require(dispatches==std::array<unsigned,17>{8,4,4,16,16,16,16,12,8,8,8,8,0,16,8,16,8},
            "Unexpected dispatch frequencies for the 16 menu contexts");
    std::cout<<"Room menu contexts 16 selections "<<actions<<" results "<<results.size()<<"\n";
    std::cout<<"Room menu dispatch";
    for(unsigned count:dispatches) std::cout<<' '<<count;
    std::cout<<'\n';
    return 0;
}
