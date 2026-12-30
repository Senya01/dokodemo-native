int CheckLocalFriendsMenus(const std::filesystem::path& game,const std::filesystem::path& input) {
    using namespace dokodemo::gameplay;
    const auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(input),RetailSaveProfile{});
    const auto actor=saved.profile.ReadProfile().actor;
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const auto day=owners.day_words.at(0).children.at(0).word&0x0fffffffu;
    RoomInventory items;
    std::string error;
    if(!items.Load(game/"assets"/"game",error)) throw std::runtime_error(error);
    items.RestoreSaveTable(owners.inventory);
    bool has_gift=false;
    for(int i=0;i<RoomInventory::slot_count;++i) has_gift|=items.slot_item(i)!=nullptr;
    auto clock=saved.profile.SavedAt();
    clock[1]=clock[2]=0;
    clock[3]=12;
    ResumeDayRoom run(game,saved,clock);
    run.Start(day,day);
    unsigned meetings=0,panels=0;
    for(unsigned arg:{7u,8u,9u}) {
        const auto activity=run.room.activity_snapshot().serial;
        const auto previous=run.room.conversation_snapshot().serial;
        run.OpenMenu();
        for(unsigned n=0;n<3;++n) run.Key(0x40);
        Require(run.room.teaching_snapshot().menu_cursor==4,"Friends row was not selected");
        run.Key(0x2000); run.Rest(30);
        for(unsigned n=0;n<arg-6;++n) run.Key(0x40);
        run.Key(0x2000);
        const bool eligible=arg==7 || (arg==9 && has_gift);
        unsigned last=0,lines=0;
        bool answered=false,complete=false,visible=false;
        for(unsigned tick=0;tick<4500;++tick) {
            const auto view=run.room.conversation_snapshot();
            Require(view.serial==previous+1 && view.argument==arg && !view.boundary_pc,
                    "Friends choice lost its room controller");
            if(view.message_revealed && view.message_pc!=last && !view.displayed_lines.empty()) {
                last=view.message_pc;
                ++lines;
                visible|=SpeechPanelDrawn(run);
            }
            if(view.option_count) {
                Require(eligible && !answered && view.option_count==5 &&
                        view.displayed_options.back()=="\x82\xe2\x82\xc1\x82\xcf\x83\x84\x83\x81",
                        "Unexpected meeting menu or missing cancel item");
                run.Key(0x10); run.Key(0x2000);
                Require(run.room.conversation_snapshot().chosen_option==5,"The local venue choice did not cancel");
                answered=true;
                continue;
            }
            if(view.completed) {
                complete=true;
                break;
            }
            run.Step();
        }
        Require(complete && lines && visible && answered==eligible,"Missing visible reply or return from friends action");
        ++panels;
        meetings+=answered;
        run.Until([&]{
            const auto current=run.room.activity_snapshot();
            return current.serial>activity && current.started_command.has_value();
        },"Room activity did not resume after the friends menu");
        std::cout<<"Room meeting "<<actor<<" action "<<arg<<" venue "<<(answered?5:0)<<" lines "<<lines
                 <<" ASC "<<*run.room.activity_snapshot().started_command<<std::endl;
    }
    run.Save();
    const auto actual=DecodeRetailUtilityRequest(ReadRetailSlot(game/"savedata"/"UCJS10002000"),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(actual.actor);
    Require(EncodeKscSaveGraph(after.inventory.children.at(0))==EncodeKscSaveGraph(owners.inventory.children.at(0)),
            "Local meeting changed the saved inventory");
    const auto count=after.contact_count.children.at(0).word-owners.contact_count.children.at(0).word;
    std::cout<<"Room meetings actor "<<actor<<" panels "<<panels<<" eligible "<<meetings
             <<" saved contacts "<<count<<std::endl;
    Require(count==meetings,"Saved contact count does not match the meeting farewell");
    return 0;
}

// Start from a genuine System slot. Each process receives the previous
// six files only and follows the ordinary local menu with no peer.
int CheckIntroduction(const std::filesystem::path& game,const std::filesystem::path& input,unsigned stage,
                      unsigned duplicate=0,std::string_view mode={}) {
    using namespace dokodemo::gameplay;
    auto saved=DecodeRetailUtilityRequest(ReadRetailSlot(input),RetailSaveProfile{});
    const auto actor=saved.profile.ReadProfile().actor;
    auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const bool registered = duplicate==601;
    if(duplicate && !registered) {
        // Separate controlled input. A distant existing record exercises a
        // search past holes in the 100-card table. The input slot is read only.
        auto& cards=owners.dictionary.children.at(0).children;
        auto& card=cards.at(699).children.at(0).children;
        Require(duplicate==699 && stage==2 && card.size()==30 && !card[0].word && !card[1].word,"Expected an empty last card");
        card[0].word=0x20000104;
        card[1]=card[2]={0x50000000u,"A",{}};
        card[3].word=0x20000001;
        card[7].word=0x20000004;
        card[8].word=0x20000002;
        saved.actor=owners.ToActorGraph();
    }
    const auto day=owners.day_words.at(0).children.at(0).word&0x0fffffffu;
    auto clock=saved.profile.SavedAt();
    clock[1]=0;
    clock[2]=registered?5:stage;
    clock[3]=12;
    const auto check=[&](const RoomSaveOwners& state,bool present) {
        const auto& rows=state.questions.children.at(0).children;
        Require(rows.size()==20,"Wrong question capacity");
        for(unsigned i=0;i<rows.size();++i) {
            const auto& fields=rows[i].children.at(0).children;
            Require(fields.size()==7,"Wrong question structure");
            for(unsigned j=0;j<fields.size();++j) {
                unsigned expected=0;
                if(present && !i) {
                    if(!j) expected=0x2020040a;
                    if(j==2) expected=state.day_words[1].children.at(0).word+720;
                }
                Require(fields[j].word==expected && fields[j].text.empty(),"Wrong saved birthday question");
            }
        }
    };
    if(registered) CheckVisitorCard(owners,VisitorReply(mode));
    else check(owners,stage==1);
    ResumeDayRoom run(game,saved,clock);
    if(stage==2) {
        run.keyboard=std::make_unique<TitleRenderer>();
        std::string error;
        if(!run.keyboard->LoadSoftkey(game/"assets/game/title",error)) throw std::runtime_error(error);
    }
    run.Start(day,day);
    struct Choice { unsigned rows,cursor; std::string first; };
    const std::string offer="\x82\xb2\x8f\xd0\x89\xee \x8e\x6e\x82\xdf\x82\xe9";
    const std::string recipient="\x8f\x89\x82\xdf\x82\xc4\x82\xcc\x90\x6c\x82\xd6";
    const std::string finish="\x8e\xbf\x96\xe2\x82\xcc\x97\x70\x88\xd3\x82\xa8\x82\xed\x82\xe8";
    const std::string birthday="\x92\x61\x90\xb6\x93\xfa";
    const std::string keep=birthday+"\x82\xf0\x95\xb7\x82\xb1\x82\xa4\x81\x49";
    for(unsigned visit=duplicate?2u:0u;visit<(stage==0?2u:3u);++visit) {
        const bool retry=stage==2 && visit==1;
        const bool typed_owner=stage==2 && visit==2;
        const bool owner=(visit==1 && stage!=0) || typed_owner;
        const bool start=stage==0 && visit==1;
        const auto activity=run.room.activity_snapshot().serial;
        auto next=run.room.conversation_snapshot().serial+1;
        run.OpenMenu();
        for(unsigned n=0;n<3;++n) run.Key(0x40);
        Require(run.room.teaching_snapshot().menu_cursor==4,"Friends row was not selected");
        run.Key(0x2000); run.Rest(30);
        run.Key(0x2000);
        std::vector<Choice> menu{{3,1,offer},{2,0,recipient}};
        if(stage==1) menu.push_back({2,visit==2?1u:0u,keep});
        if(stage!=1 || visit) menu.push_back({5,stage==0?1u:0u,finish});
        menu.push_back({3,2,offer});
        if(start) menu={{3,0,offer}};
        if(owner) menu={{3,0,offer},{2,1,"\x82\xcd\x82\xb6\x82\xdf\x82\xc4\x82\xcc\x90\x6c"}};
        if(typed_owner) menu.back().cursor=0;
        if(duplicate) menu.back().rows=3;
        if(retry) menu.insert(menu.begin()+1,Choice{2,0,menu.back().first}); // First-time visitor, then player.
        const std::string player(saved.profile.ReadProfile().player.text());
        unsigned blocked=0,press=0,reply=0,player_messages=0;
        unsigned editor=0,reopen=0,retry_at=0;
        const unsigned expected_lines=actor==2 || actor==4 ? 3 : 2;
        unsigned conflict=0,conflict_lines=0,mentions=0;
        unsigned asked=0,lines=0,last=0;
        unsigned waiting=0,actions=0,idles=0;
        const auto prompt_drawn=[&] {
            return SyoukaiPromptDrawn(run.frame,((run.frames-1)%2)*surface);
        };
        bool visible=false,complete=false;
        for(unsigned tick=0;tick<6000;++tick) {
            const auto view=run.room.conversation_snapshot();
            if(view.boundary_pc) throw std::runtime_error("Introduction stopped at "+std::to_string(view.boundary_pc));
            Require(view.serial==next && view.argument==2,"Introduction lost the room controller");
            // Sample both alternating surfaces from mid-wait through the timeout.
            if(start && waiting>=1800)
                Require(prompt_drawn()==view.introduction_navigation,
                        "Friends Circle prompt missing or left on screen after timeout");
            if((retry || typed_owner) && view.word_entry_interactive) {
                Require(asked==2 && !editor && !view.introduction_navigation && view.introduction_title,
                        "Wrong name editor during an introduction");
                editor=tick;
                if(typed_owner) {
                    const auto tap=[&](unsigned key){ run.Step(); run.Step(key); run.Step(); };
                    const auto letter=[&](unsigned position) {
                        tap(0x2000);
                        run.Rest(4);
                        Require(run.room.teaching_snapshot().picking,"Missing Latin group in name editor");
                        for(unsigned i=0;i<position;++i) tap(0x20);
                        tap(0x2000);
                    };
                    // Move from the center kana cell to ABC on the second page.
                    tap(0x10); tap(0x20); tap(0x20);
                    run.Rest(4); // Wait for the second page to finish opening.
                    tap(0x20);
                    const auto page=run.room.teaching_snapshot();
                    Require(page.page==1 && page.row==0 && page.column==1,"Missing ABC on the second page");
                    letter(0);
                    if(!duplicate || conflict) {
                        tap(0x40); letter(1);
                        tap(0x80); letter(2);
                    }
                    tap(0x8000); tap(0x8000);
                    if(duplicate && !conflict) {
                        Require(run.room.teaching_snapshot().written=="A","Duplicate visitor name missing");
                        conflict=editor;
                        editor=0;
                    } else {
                        Require(player=="AKI" && run.room.teaching_snapshot().written==player,
                                "Name entry did not match the saved player");
                    }
                    tap(0x8000);
                } else {
                    run.Step(0x8000);run.Step();run.Step(0x8000);
                }
                continue;
            }
            if(view.introduction_navigation) {
                if(retry && editor && !reopen) {
                    Require(tick>editor+60 && asked==2,"Introduction did not pause before restarting");
                    reopen=tick;
                }
                if(reopen && !retry_at && !view.message_pc && tick>=reopen+12) {
                    retry_at=tick;
                    run.Step(0x2000);
                    continue;
                }
                Require((start || owner) && view.introduction_title,"Unexpected introduction prompt");
                ++waiting;
                if(owner && !blocked && view.message_pc) {
                    blocked=tick;
                    run.Step(0x2000); // Last words are still on screen.
                    continue;
                }
                if(owner && !press && !view.message_pc && waiting>=12) {
                    Require(blocked && tick>blocked+1,"Introduction did not wait for the speech panel");
                    Require(prompt_drawn(),"Missing Friends Circle prompt before the identity request");
                    press=tick;
                    run.Step(0x2000);
                    continue;
                }
                if(view.dialogue_motion) {
                    if(*view.dialogue_motion==74) ++idles;
                    else ++actions;
                }
            }
            if(view.message_revealed && view.message_pc!=last && !view.displayed_lines.empty()) {
                last=view.message_pc;
                if(conflict && !editor) {
                    constexpr unsigned messages[][3]={
                        {0xbcb3,0xbcd1}, {0xc804,0xc824}, {0xbbe4,0xbbf7,0xbc1e},
                        {0xc959,0xc977}, {0xc60c,0xc61f,0xc649}
                    };
                    Require(conflict_lines<expected_lines && view.message_pc==messages[actor][conflict_lines],
                            "Wrong name conflict message");
                    if(++conflict_lines<expected_lines) {
                        Require(view.word_operands.size()==1 && view.word_operands.front().row==int(duplicate) &&
                                view.word_operands.front().field==1 && view.word_operands.front().length==1 &&
                                view.message.find("A\x82\xb3\x82\xf1")!=std::string::npos,
                                "Duplicate name did not come from the visitor record");
                        ++mentions;
                    }
                }
                if(owner && asked==menu.size() && reply && view.message.find(player)!=std::string::npos) ++player_messages;
                ++lines;
                visible|=SpeechPanelDrawn(run);
            }
            if(view.option_count) {
                Require(asked<menu.size(),"Unexpected introduction question");
                const auto& choice=menu[asked++];
                if(owner && asked>=2) {
                    Require(press && !view.introduction_navigation && view.introduction_title &&
                            view.displayed_options.at(duplicate?2:1).find(player)!=std::string::npos,
                            "Missing player name in finish option");
                    Require(!prompt_drawn(),"Friends Circle prompt remained over the identity menu");
                    if(asked==2) reply=tick;
                    else Require(retry && retry_at && tick>retry_at && tick<=retry_at+600,
                                 "No fresh identity question after a blank name");
                }
                Require(view.option_count==choice.rows && view.displayed_options.front()==choice.first,
                        "Wrong local introduction choices");
                if(stage==0 && asked==3)
                    Require(view.displayed_options.at(1)==birthday,"Missing birthday choice");
                for(unsigned n=0;n<choice.cursor;++n) run.Key(0x40);
                run.Key(0x2000);
                Require(run.room.conversation_snapshot().chosen_option==int(choice.cursor)+1,
                        "The introduction did not accept the requested option");
                continue;
            }
            if(owner && press && !reply && tick>press+600)
                throw std::runtime_error("No identity question after Circle during introduction");
            if(view.completed) {
                complete=true;
                break;
            }
            run.Step();
        }
        Require(visible && lines && asked==menu.size(),"Incomplete introduction exchange");
        Require(complete,"Menu conversation still active after the introduction");
        if(owner) {
            const auto closed=run.room.conversation_snapshot();
            Require(reply>press && player_messages==2 && !closed.introduction_title &&
                    !closed.introduction_navigation,"Missing introduction owner response");
            if(typed_owner) {
                Require(editor>reply && !reopen && !retry_at,"Player name did not close the introduction");
                if(duplicate) {
                    Require(conflict>reply && conflict<editor && conflict_lines==expected_lines && mentions+1==conflict_lines,
                            "Duplicate name did not reopen the editor");
                    std::cout<<"Name conflict actor "<<actor<<" row "<<duplicate<<" editor "<<conflict<<" messages "<<conflict_lines
                             <<" referrals "<<mentions<<" reopened "<<editor<<std::endl;
                }
                else std::cout<<"Entered owner actor "<<actor<<" editor "<<editor<<" characters 3"<<std::endl;
            }
            if(retry) {
                Require(editor>reply && reopen && retry_at,"Missing resumed introduction after a blank name");
                std::cout<<"Name retry actor "<<actor<<" editor "<<editor<<" reopened "<<reopen
                         <<" retry "<<retry_at<<std::endl;
            }
            if(!duplicate) std::cout<<"Owner introduction actor "<<actor<<" early "<<blocked<<" prompt "<<press<<" reply "<<reply
                     <<" mentions "<<player_messages<<" banners closed"<<std::endl;
        }
        if(start) {
            const auto closed=run.room.conversation_snapshot();
            Require(waiting>3630 && !closed.introduction_title && !closed.introduction_navigation &&
                    idles==actions+1 && actions>0,"Introduction ended before its deadline or left a banner");
            std::cout<<"Timed introduction actor "<<actor<<" ticks "<<waiting<<" actions "<<actions
                     <<" idle "<<idles<<" banners closed"<<std::endl;
        }
        run.Until([&]{
            const auto current=run.room.activity_snapshot();
            return current.serial>activity && current.started_command.has_value();
        },"Room activity did not resume after the introduction");
        if(duplicate)
            std::cout<<"Visitor retry actor "<<actor<<" choices "<<asked<<" owner mentions "<<player_messages
                     <<" ASC "<<*run.room.activity_snapshot().started_command<<std::endl;
        else std::cout<<"Question actor "<<actor<<" stage "<<stage<<" visit "<<visit<<" choices "<<asked
                 <<" lines "<<lines<<" ASC "<<*run.room.activity_snapshot().started_command<<std::endl;
    }
    run.Save();
    const auto actual=DecodeRetailUtilityRequest(ReadRetailSlot(game/"savedata"/"UCJS10002000"),RetailSaveProfile{});
    const auto after=RoomSaveOwners::FromActorGraph(actual.actor);
    if(registered)
        Require(EncodeKscSaveGraph(after.questions.children.at(0))==EncodeKscSaveGraph(owners.questions.children.at(0)),
                "Retry changed a previously answered question");
    else check(after,stage==0);
    for(unsigned row=600;row<700;++row) {
        const auto& original=owners.dictionary.children.at(0).children.at(row).children.at(0);
        const auto& restored=after.dictionary.children.at(0).children.at(row).children.at(0);
        Require(EncodeKscSaveGraph(original)==EncodeKscSaveGraph(restored),
                "A local introduction changed a visitor card");
    }
    Require(after.contact_count.children.at(0).word==owners.contact_count.children.at(0).word,
            "Preparing a question advanced the contact counter");
    Require(EncodeKscSaveGraph(after.inventory.children.at(0))==EncodeKscSaveGraph(owners.inventory.children.at(0)),
            "Preparing a question changed the inventory");
    if(registered) std::cout<<"Restored guest actor "<<actor<<" unchanged cards 100"<<std::endl;
    else if(duplicate) std::cout<<"Visitor fixture actor "<<actor<<" unchanged cards 100"<<std::endl;
    else std::cout<<"Question slot actor "<<actor<<" stage "<<stage<<" prepared "<<(stage==0)<<" fields 140 unchanged cards 100"<<std::endl;
    return 0;
}

class HoldGiftReady final : public dokodemo::gameplay::RoomMeetingChannel {
public:
    HoldGiftReady(std::unique_ptr<RoomMeetingChannel> channel,std::filesystem::path marker)
        : channel_(std::move(channel)), marker_(std::move(marker)) {}

    dokodemo::gameplay::MeetingConnection Poll() override { return channel_->Poll(); }
    bool FirstParticipant() const override { return channel_->FirstParticipant(); }
    bool HasPendingOutput() const override { return channel_->HasPendingOutput(); }
    std::optional<std::vector<std::uint8_t>> Receive() override { return channel_->Receive(); }
    bool Send(const std::vector<std::uint8_t>& message) override {
        // Offers and receipts go over the real channel. The exchange's
        // type-3 readiness message waits until the test cancels.
        if (message.size()!=1 || message.front()!=3) return channel_->Send(message);
        if (!reached_) {
            std::ofstream file(marker_);
            if (!file) throw std::runtime_error("Cannot record the prepared gift offer");
            reached_=true;
        }
        return false;
    }
private:
    std::unique_ptr<RoomMeetingChannel> channel_;
    std::filesystem::path marker_;
    bool reached_=false;
};

enum class BadShiritoriMove { none, wrong_link, repeated_word, terminal_n };

class ShiritoriTestPeer final : public dokodemo::gameplay::RoomMeetingChannel {
public:
    ShiritoriTestPeer(BadShiritoriMove move,bool& delivered) : move_(move), delivered_(delivered) {}
    dokodemo::gameplay::MeetingConnection Poll() override {
        return dokodemo::gameplay::MeetingConnection::connected;
    }
    bool FirstParticipant() const override { return true; }
    bool HasPendingOutput() const override { return false; }
    bool Send(const std::vector<std::uint8_t>& message) override {
        if (!introduced_) {
            if (!version_) {
                Require(message==std::vector<std::uint8_t>{0x53,1,0},"Expected a Shiritori version check");
                version_=true;
                reply_=std::vector<std::uint8_t>{0x53,1,1};
            } else {
                Require(message.size()>=6 && message[0]==0x54 && message[1]==0 &&
                        message.size()==4u+message[2]+message[3],"Expected only the Toro player's display fields");
                introduced_=true;
                reply_=std::vector<std::uint8_t>{0x54,1,1,1,'A','B'};
            }
            return true;
        }
        Require(!played_ && message.size()>2 && message.front()==1,"Expected one genuine local word before the test reply");
        played_=true;
        return true;
    }
    std::optional<std::vector<std::uint8_t>> Receive() override {
        if (reply_) return std::exchange(reply_,std::nullopt);
        if (!played_ || delivered_) return {};
        // Both いぬ (wrong link) and もも (repeat) have valid readings.
        // あん is in the same position but has a forbidden final kana.
        const std::string_view reply=move_==BadShiritoriMove::wrong_link ? "\x82\xa2\x82\xca" :
            move_==BadShiritoriMove::repeated_word ? "\x82\xe0\x82\xe0" : "\x82\xa0\x82\xf1";
        std::vector<std::uint8_t> packet{1,std::uint8_t(reply.size())};
        packet.insert(packet.end(),reply.begin(),reply.end());
        packet.insert(packet.end(),reply.begin(),reply.end());
        delivered_=true;
        return packet;
    }
private:
    std::optional<std::vector<std::uint8_t>> reply_;
    bool version_=false,introduced_=false;
    BadShiritoriMove move_;
    bool& delivered_;
    bool played_=false;
};

void CheckMeetingBag(ResumeDayRoom& room,int expected,int other) {
    room.OpenMenu(); room.Key(0x10); room.Key(0x10);
    Require(room.room.teaching_snapshot().menu_cursor==5,"The inventory menu did not select");
    room.Key(0x2000);
    room.Until([&]{return room.room.inventory_snapshot().list_ready;},"Could not open the bag");
    auto bag=room.room.inventory_snapshot();
    if (bag.slot==1) {
        Require(bag.id==other,"The unrelated gift differs");
        room.Key(0x40);
        bag=room.room.inventory_snapshot();
    }
    Require(bag.count==2 && bag.slot==0 && bag.id==expected && bag.category==1,
            "The bag did not show the expected gift in the offered slot");
    room.Key(0x40);
    bag=room.room.inventory_snapshot();
    Require(bag.slot==1 && bag.id==other,"The unrelated gift did not survive");
    room.Key(0x4000);
    room.Until([&]{return !room.room.inventory_snapshot().visible;},"The inventory did not close");
    room.Rest(40);
}

void ReportMeetingInventory(const char* checkpoint,const dokodemo::gameplay::KscSaveValue& inventory) {
    const auto bytes=EncodeKscSaveGraph(inventory.children.at(0));
    std::cout<<checkpoint<<" inventory="<<dokodemo::core::sha256_hex(bytes.data(),bytes.size())<<'\n';
}

void CheckMeetingDiary(const dokodemo::gameplay::RoomSaveOwners& state) {
    const auto& card=state.dictionary.children.at(0).children.at(601).children.at(0).children;
    const auto& note=state.diary_staging.children.at(0).children;
    Require(note.size()==7 && note[4].word==0x20000000u && note[4].word==card.at(22).word &&
            note[5].word==0x60000000u && note[5].text==card.at(1).text &&
            note[6].word==0x60000000u && note[6].text==card.at(21).text,
            "The meeting diary does not identify the received companion, owner and nickname");
}

void CheckMeetingCarry(const dokodemo::gameplay::RoomSaveOwners& before,
                       const dokodemo::gameplay::RoomSaveOwners& after,
                       dokodemo::gameplay::MeetingMode mode,bool delivered=false) {
    using namespace dokodemo::gameplay;
    const auto array_equals=[](const KscSaveValue& lhs,const KscSaveValue& rhs) {
        return EncodeKscSaveGraph(lhs.children.at(0))==EncodeKscSaveGraph(rhs.children.at(0));
    };
    if (mode!=MeetingMode::gifts)
        Require(array_equals(before.inventory,after.inventory),"A linked visit changed the previous inventory");
    const auto check_row=[&](unsigned row) {
        Require(array_equals(before.dictionary.children.at(0).children.at(row),
                             after.dictionary.children.at(0).children.at(row)),
                "A linked visit changed a previous word or card");
    };
    check_row(600);
    if(delivered) {
        auto expected=before.dictionary.children.at(0).children.at(601);
        const auto& recorded=after.dictionary.children.at(0).children.at(601);
        auto& fields=expected.children.at(0).children;
        const auto& saved=recorded.children.at(0).children;
        Require(mode==MeetingMode::gifts && fields.at(19).word && saved.at(5).word==saved.at(6).word &&
                (saved.at(5).word>>28)==2,"Invalid gift partner timestamp");
        ++fields.at(20).word;
        fields.at(5)=fields.at(6)=saved.at(5);
        Require(array_equals(expected,recorded),"Linked gift did not update only the partner visit");
    } else if(mode!=MeetingMode::cards) check_row(601);
    if (mode!=MeetingMode::shiritori)
        for (unsigned row=163;row<166;++row) check_row(row);
}

void CheckNoticeLines(const ResumeDayRoom& run,const std::vector<std::string_view>& lines,int y,int step) {
    using namespace dokodemo::gameplay;
    const auto offset=((run.frames-1)%2)*surface;
    std::vector<std::uint8_t> expected(surface);
    for(std::size_t p=0;p<expected.size();p+=4) {
        expected[p]=28; expected[p+1]=34; expected[p+2]=44; expected[p+3]=255;
    }
    Require(y>0 && !lines.empty() && y+(lines.size()-1)*step+18<=272,"Clipped meeting notice");
    for(const auto line:lines) {
        const auto left=240-int(MeasureUiText(line,run.font)/2.f);
        Require(left>=8,"Clipped meeting text");
        DrawUiText(line,left,y,run.font,expected,0,{255,255,255});
        unsigned ink=0;
        for(int row=y;row<y+18;++row) for(int col=left;col<480-left;++col) {
            const auto index=(row*512+col)*4;
            if(expected[index]!=28) ++ink;
            Require(std::equal(expected.begin()+index,expected.begin()+index+4,
                               run.frame.begin()+offset+index),"Unexpected meeting panel");
        }
        Require(ink>36,"Blank meeting text");
        y+=step;
    }
}

void CheckMeetingNotice(const ResumeDayRoom& run,const std::array<std::string_view,3>& lines,
                        int y,int step) {
    CheckNoticeLines(run,{lines.begin(),lines.end()},y,step);
}

void CheckStoryChoice(const ResumeDayRoom& run,bool phone,bool included) {
    CheckMeetingNotice(run,{included ? "Phone number?   Story: Yes [Up]" : "Phone number?   Story: No [Up]",
                            phone ? "No     [Yes]" : "[No]     Yes","Left/Right   Send [Enter]   Back [Esc]"},207,19);
}

void CheckStoryPanel(const ResumeDayRoom& run,const std::string& story,bool choice) {
    CheckNoticeLines(run,{"Include this story on your card?"},48,0);
    if(story.size()==128) {
        const std::string_view full=story;
        CheckNoticeLines(run,{full.substr(0,32),full.substr(32,32),full.substr(64,32),full.substr(96,32)},79,22);
    } else CheckNoticeLines(run,{story},79,0);
    CheckNoticeLines(run,{choice?"No     [Yes]":"[No]     Yes","Left/Right   Set [Enter]   Skip [Esc]"},178,27);
}

// All three rooms inspect the draft, hold Right and withdraw. On the second
// review one peer declines and the isolated sender cancels during matching.
unsigned StoryReviewKey(unsigned tick,unsigned side) {
    switch(tick) {
    case 5: case 6: return 0x2010; // Up takes priority over a simultaneous Send.
    case 8: case 9: return 0x20;
    case 11: return 0x4000;
    case 13: return 0x10;
    case 15: return side==2?0:0x20;
    case 17: case 18: return 0x2000;
    default: return 0;
    }
}


void CheckCardChoice(const ResumeDayRoom& run,bool share) {
    CheckMeetingNotice(run,{"Include your phone number?",share ? "No     [Yes]" : "[No]     Yes",
                            "Left/Right   Send [Enter]   Back [Esc]"},207,19);
}

// Event 30 is exercised from the saved list. Both players decline first.
// One player then removes the peer and the other keeps the original entry.
int CheckFriendRemoval(const std::filesystem::path& install, unsigned side, bool cold) {
    using namespace dokodemo::gameplay;
    Require(side==1 || side==2,"Invalid friend deletion participant");
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto request=ReadRetailSlot(slot);
    const auto initial=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    const auto state=RoomSaveOwners::FromActorGraph(initial.actor);
    const auto& original=state.dictionary.children.at(0).children.at(601).children.at(0);
    const bool remove=side==1;
    const auto name=side==1?"SORA":"HANA";
    const int day=int(state.day_words[0].children.at(0).word&0x0fffffffu);
    ResumeDayRoom run(install,initial,initial.profile.SavedAt());
    run.Start(day,day);
    const auto book=[&] { return run.room.notebook_snapshot(); };
    run.OpenSection(0,9);
    const auto shows=[&](bool empty) {
        const auto page=book();
        return page.list_ready && page.resource==9 && page.count==unsigned(!empty) &&
            (empty ? page.row<0 : page.row==601 && page.written==name);
    };
    Require(shows(remove && cold),"Wrong saved card before the visit");
    const auto cleared=[](const KscSaveValue& row) {
        return row.children.size()==30 && std::all_of(row.children.begin(),row.children.end(),
            [](const auto& item){ return !item.word && item.text.empty() && item.children.empty(); });
    };
    if (cold) {
        Require(remove ? cleared(original) : original.children.at(20).word==0x20000001u &&
                original.children.at(13).text==name,"Cold contact state or surviving alias differs");
        run.Key(0x2000);
        Require(remove ? shows(true) && book().action_cursor<0 : book().action_cursor==0,
                "Empty list accepted details or retained card could not open");
        if (!remove) {
            run.Key(0x2000);
            Require(book().detail && book().written==name,"Kept contact lost its card");
            run.Key(0x4000);
        }
        run.CloseSection();
        Require(ReadRetailSlot(slot)==request,"Inspecting a cold notebook wrote to disk");
        std::cout<<"Friend removal cold "<<side<<" remaining "<<!remove<<" checked fields 30"<<std::endl;
        return 0;
    }
    const auto question=[&] {
        run.Key(0x2000);
        Require(book().action_cursor==0,"Friend commands did not open on details");
        run.Key(0x40);
        Require(book().action_cursor==1,"Missing Delete on a removable card");
        run.Key(0x2000);
        run.Until([&]{return book().delete_choice==0;},"No deletion confirmation",50);
        run.Key(0x4000);
        Require(book().delete_choice==0 && book().row==601,"Cross accepted the confirmation");
    };
    question();
    run.Key(0x20);
    Require(book().delete_choice==1,"No was not selected");
    run.Key(0x2000);
    run.Until([&]{return book().action_cursor==1;},"No did not restore the command",50);
    run.Key(0x40);
    Require(book().action_cursor==2,"Cancel was not selected");
    run.Key(0x2000);
    Require(shows(false) && run.erased.empty(),"Declining deletion lost the card");
    run.CloseSection();
    run.OpenSection(0,9);
    Require(shows(false),"A refused deletion did not survive reentry");
    if (remove) {
        question();
        run.Key(0x2000);
        Require(shows(true) && run.erased.size()==1,"Yes did not remove exactly one card");
        const auto& fields=run.erased.front().values;
        Require(fields.size()==3 && fields[0].second==30 && fields[1].second==1 && fields[2].second==601,
                "The notebook did not pass the relative slot to event 30");
        run.Key(0x2000);
        Require(shows(true) && book().action_cursor<0,"Empty notebook still accepts commands");
    }
    run.CloseSection();
    Require(ReadRetailSlot(slot)==request,"The notebook changed disk state before System save");
    run.Save();
    const auto after=RoomSaveOwners::FromActorGraph(
        DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{}).actor);
    const auto& recorded=after.dictionary.children.at(0).children.at(601).children.at(0);
    Require(remove ? cleared(recorded) : EncodeKscSaveGraph(recorded)==EncodeKscSaveGraph(original),
            "Wrong card after writing the notebook");
    CheckMeetingDiary(state);
    Require(EncodeKscSaveGraph(state.diary_staging.children.at(0))==
            EncodeKscSaveGraph(after.diary_staging.children.at(0)),"Deleting a card erased the meeting history");
    std::cout<<"Friend removal saved "<<side<<" refused 1 events "<<run.erased.size()
             <<" remaining "<<!remove<<" diary retained"<<std::endl;
    return 0;
}

#include "room_card_mail_test.inc"
#include "room_card_view_test.inc"

enum class CardVisit { first, repeat, invalid, cancel, after_forget, mail_answer, mail_report, story };

int CheckRecordExchange(const std::filesystem::path& install,const std::filesystem::path& source,
                        unsigned port,unsigned side,dokodemo::gameplay::MeetingMode mode,
                        const std::filesystem::path& ready_gate={},
                        BadShiritoriMove bad_move=BadShiritoriMove::none,
                        bool linked=false,CardVisit visit=CardVisit::first) {
    using namespace dokodemo::gameplay;
    const bool gifts=mode==MeetingMode::gifts, words=mode==MeetingMode::shiritori;
    namespace fs=std::filesystem;
    Require(port && port<=65535 && side<=2,"Invalid private meeting port or participant");
    const bool cancel_pair=!ready_gate.empty();
    Require(!cancel_pair || (gifts && side && fs::is_directory(ready_gate)),"Invalid paired gift cancellation");
    const bool bad_reply=bad_move!=BadShiritoriMove::none;
    Require(!bad_reply || (words && side==1),"Invalid rejected reply case");
    const bool story=visit==CardVisit::story;
    const bool retry=visit==CardVisit::repeat, damaged=visit==CardVisit::invalid;
    const bool abort_choice=visit==CardVisit::cancel, refuse=damaged || abort_choice;
    Require(visit==CardVisit::first || (!linked && mode==MeetingMode::cards && (side || story)),
            "Only a card meeting supports another consent decision");
    const bool exchanges=side && !cancel_pair && !bad_reply && !refuse;
    Require(!linked || (side && !bad_reply),"A linked visit requires both fixture participants");
    const bool forgotten=visit==CardVisit::after_forget;
    const unsigned mail_stage=visit==CardVisit::mail_answer?2u:visit==CardVisit::mail_report?3u:0u;
    const bool reuse=(linked && mode!=MeetingMode::cards) || retry || damaged || forgotten || mail_stage;
    const bool seed_link=linked && !reuse;
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto input=ReadRetailSlot(source);
    Require(reuse || !fs::exists(slot.parent_path()),"The LAN test needs a fresh private slot");
    const auto previous=reuse ? ReadRetailSlot(slot) : input;
    // The title and meeting work run while this profile is still live.
    // Keep every decoded slot outside the caller's stack frame.
    const auto saved_owner=DecodeTestSlot(previous);
    auto& saved=*saved_owner;
    auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    auto profile=saved.profile.ReadProfile();
    Require(profile.actor==0,"A Toro slot is required for the Toro meeting menu");
    auto& rows=owners.dictionary.children.at(0).children;
    auto& card=rows.at(600).children.at(0).children;
    const char* player=side==1 ? "HANA" : "SORA";
    const char* peer=side==1 ? "SORA" : "HANA";
    if (reuse) {
        const auto& present=rows.at(601).children.at(0).children;
        Require(profile.player.text()==player && (forgotten ? !present.at(0).word : present.at(1).text==peer),
                "Linked visit did not cold-load the previous player and friend");
    } else {
        Require(profile.player.Assign(player),"Could not prepare the test identity");
        card.at(1)={0x50000000u,player,{}};
        card.at(2)=card.at(1);
        if (mode==MeetingMode::cards) {
            const char* phone=side==1 ? "111" : "222";
            Require(profile.phone.Assign(phone),"Could not prepare the test phone number");
            card.at(25)={0x50000000u,phone,{}};
        }
        saved.profile.Adopt(profile);
    }
    int local_id=-1, peer_id=-1, other_id=-1;
    KscSaveValue expected_inventory;
    if (gifts || seed_link) {
        RoomInventory definitions;
        std::string error;
        if (!definitions.Load(install/"assets/game",error)) throw std::runtime_error(error);
        const auto date=saved.profile.SavedAt();
        const auto own_round=side==1 ? 0u : 2u;
        Require(definitions.AwardGift(0,own_round,"TORO",int(date[6]),int(date[5]),int(date[4]))==0,
                "Cannot prepare the private offered gift");
        local_id=definitions.slot_item(0)->id;
        const auto acquired=definitions.slot_item(0)->fields[4]&0x0fffffffu;
        Require(definitions.AwardGift(0,1,"TORO",int(date[6]),int(date[5]),int(date[4]))==1,
                "Cannot prepare the unrelated gift");
        other_id=definitions.slot_item(1)->id;
        if (reuse) {
            Require(EncodeKscSaveGraph(definitions.SaveTable().children.at(0))==
                    EncodeKscSaveGraph(owners.inventory.children.at(0)),
                    "Linked visit changed the offered bag before the exchange");
        } else owners.inventory=definitions.SaveTable();
        auto expected=definitions;
        Require(definitions.AwardGift(0,2-own_round,"TORO",int(date[6]),int(date[5]),int(date[4]))==2,
                "Cannot verify the recipient's original gift");
        peer_id=definitions.slot_item(2)->id;
        Require(local_id!=peer_id && other_id!=local_id && other_id!=peer_id,"Gift fixture needs distinct items");
        expected_inventory=exchanges ? expected.WithGiftSwap(0,definitions.OfferGift(2),acquired).SaveTable()
                                     : owners.inventory;
    }
    constexpr std::array<std::string_view,3> chain_a{
        "\x82\xe8\x82\xb7", "\x82\xdf\x82\xbe\x82\xa9", "\x82\xa2\x82\xca"};
    constexpr std::array<std::string_view,3> chain_b{
        "\x82\xb7\x82\xb8\x82\xdf", "\x82\xa9\x82\xa2", "\x82\xca\x82\xe8\x82\xa6"};
    auto learned=side==1 ? chain_a : chain_b;
    if (bad_move==BadShiritoriMove::repeated_word) learned[0]="\x82\xe0\x82\xe0"; // もも
    if ((words && !reuse) || seed_link) {
        const auto exemplar=rows.at(163);
        for (unsigned index=0;index<learned.size();++index) {
            auto row=exemplar;
            auto& fields=row.children.at(0).children;
            fields[0].word=0x20005024u;
            fields[1]={0x50000000u,std::string(learned[index]),{}};
            fields[2]=fields[1];
            fields[11].word=0x20000000u;
            const auto k=ShiritoriKana(learned[index]);
            Require(k.has_value(),"Invalid shiritori test word");
            fields[18].word=0x20000082u|((*k)[0]<<8);
            rows.at(163+index)=std::move(row);
        }
    }
    const auto story_bytes=[](const KscSaveValue& ref) {
        return EncodeKscSaveGraph({0x90000001u,{},{ref}});
    };
    std::string draft=side?"RAIN":"CLOUD";
    if(story) {
        auto& notes=owners.contact_history.at(0).children.at(0).children;
        Require(notes.size()==5 && std::all_of(notes.begin(),notes.end(),[](auto& n){return !n.word;}),
                "Story fixture must start with five empty entries");
        if(side==2) {
            draft.clear();
            for(unsigned k=0;k<64;++k) { draft+='\x82'; draft+=char(0x9f+k); }
        }
        notes[0]={0x60000000u,draft,{}};
    }
    if (words && !linked) shiritori_cold_checks::Seed(owners);
    if (!reuse) {
        saved.actor=owners.ToActorGraph();
        WriteRetailSlot(slot,install,BuildRetailUtilityRequest(saved.profile,saved.actor,saved.word_history));
    }
    const auto baseline=ReadRetailSlot(slot);
    Require(!reuse || baseline==previous,"Linked visit rewrote its disk checkpoint during setup");
    auto calendar=saved.profile.SavedAt();
    if(mail_stage) {
        card_mail::CheckRows(owners,calendar,side,mail_stage-1);
        card_mail::SetTime(calendar,side,mail_stage);
    }
    const auto previous_day=int(owners.day_words[0].children.at(0).word&0x0fffffffu);
    bool reply_delivered=false;
    ContinuousRoom run(install,saved,calendar);
    auto opener=dokodemo::platform::MakeLanMeetingOpener(std::uint16_t(port),true);
    unsigned opens=0;
    if (refuse) {
        run.room.BindMeetingOpener([&opens](MeetingPlace) -> std::unique_ptr<RoomMeetingChannel> {
            ++opens;
            return {};
        });
    } else if (bad_reply) {
        run.room.BindMeetingOpener([&reply_delivered,bad_move](MeetingPlace) {
            return std::make_unique<ShiritoriTestPeer>(bad_move,reply_delivered);
        });
    } else if (cancel_pair) {
        const auto marker=ready_gate/std::to_string(side);
        run.room.BindMeetingOpener([opener,marker](MeetingPlace place) -> std::unique_ptr<RoomMeetingChannel> {
            auto channel=opener(place);
            if (!channel) return {};
            return std::make_unique<HoldGiftReady>(std::move(channel),marker);
        });
    } else run.room.BindMeetingOpener(std::move(opener));
    run.Start(previous_day,previous_day);
    auto activity=run.room.activity_snapshot().serial;
    run.OpenMenu();
    run.Key(0x40); run.Key(0x40); run.Key(0x40);
    Require(run.room.teaching_snapshot().menu_cursor==4,"Room did not select the friends menu");
    run.Key(0x2000); run.Rest(30); run.Key(0x40);
    if (gifts || words) run.Key(0x40);
    if (gifts) run.Key(0x40);
    run.Key(0x2000);
    bool choosing_gift=false, meeting=false, closed=false, received=false;
    int gift_seat=-1;
    bool saw_seats=false;
    bool gift_stopped=false,offer_selected=false,offer_confirmed=false;
    unsigned gift_views=0,gift_events=0,receipt_updates=0;
    std::array<int,3> room_speaker{};
    bool gift_stage=false,gift_preview=false,gift_started=false,gift_restored=false;
    bool choosing_phone=false,share=false,unavailable=false;
    CardViewCheck card_view;
    card_view.owner=player;
    card_view.nickname=profile.nickname.text();
    const bool willing=side==((retry || forgotten || mail_stage) ? 2u : 1u);
    unsigned phone_frame=0,questions=0,interviews=0;
    unsigned waiting_frames=0;
    bool gift_answered=false;
    std::vector<std::string> played;
    unsigned own_rows=0;
    const auto expected_interviews=exchanges && mode==MeetingMode::cards ? 1u : 0u;
    card_mail::Dialogue mail{mail_stage,side};
    bool spoke_story=false;
    const auto prompts=mail_stage ? mail.Prompts() : retry ? 1u : story && side==2 ? 5u : 3u;
    for (unsigned i=0;i<5500 && !(closed && interviews==expected_interviews &&
                                run.room.activity_snapshot().serial>activity &&
                                run.room.activity_snapshot().started_command);++i) {
        const auto conversation=run.room.conversation_snapshot();
        // Choose the first of the five actual venue options. Once GAME49
        // is active, the no-partner scenario sends a fresh Cross edge.
        const bool select=!meeting && !choosing_gift && conversation.option_count==5 && i%12==0;
        unsigned gift_key=0;
        if(gifts && choosing_gift) {
            const auto bag=run.room.inventory_snapshot();
            if(bag.visible) {
                Require(bag.offering!=bag.viewing_gift && bag.discard_choice<0,
                        "A gift meeting opened ordinary inventory actions");
                if(bag.offering && i%5==1) {
                    Require(!meeting && !received && !gift_events,"Offer remained live after its event");
                    if(bag.list_ready && bag.filter==4) {
                        Require(!bag.count && bag.slot==-1,"Fixture unexpectedly had a marked gift");
                        gift_key=0x80; // Left goes to stored gifts.
                    } else if(bag.list_ready || bag.actions_ready || bag.offer_choice>=0) {
                        Require(bag.filter==3 && bag.count==2 && !bag.selection &&
                                bag.slot==0 && bag.id==local_id && !bag.action_cursor && bag.offer_choice<=0,
                                "Wrong gift tab, selection or offer command");
                        if(bag.actions_ready) offer_selected=true;
                        if(bag.offer_choice==0) offer_confirmed=true;
                        gift_key=0x2000;
                    }
                }
                if(bag.viewing_gift) {
                    Require(received && gift_stopped && bag.filter==1 && bag.count==2 && !bag.selection &&
                            bag.slot==0 && bag.id==peer_id && bag.category==1 && !bag.actions_ready,
                            "Received item was missing or editable");
                    if(bag.list_ready) {
                        // A read-only view ignores Circle. It must still be
                        // waiting after the former 90-update notice expired.
                        ++receipt_updates;
                        if(receipt_updates==1) gift_key=0x2000;
                        if(receipt_updates==96) gift_key=0x4000;
                    }
                }
            }
        }
        // Keep the unpaired process idle until the transition has opened.
        if(!side && !words && meeting && !closed && ++waiting_frames==50)
            CheckMeetingNotice(run,{"Waiting for another player","Choose the same place on this network.",
                                    "Esc: return to room"},gifts?22:207,gifts?21:19);
        const bool waiting_cancel=!side && (words ? i%23==0 : waiting_frames==60);
        const bool ready_cancel=cancel_pair && side==1 && fs::exists(ready_gate/"1") && fs::exists(ready_gate/"2");
        const bool cancel=meeting && !closed && (waiting_cancel || ready_cancel);
        const auto prompt_time=i-phone_frame;
        // Hold Right across two updates. The return visit reverses consent.
        const bool right=choosing_phone && willing && (prompt_time==2 || prompt_time==3);
        const bool accept=choosing_phone && prompt_time==(story?20u:5u);
        const auto story_key=story && choosing_phone?StoryReviewKey(prompt_time,side):0u;
        if(conversation.boundary_pc)
            throw std::runtime_error("Meeting stopped at "+std::to_string(conversation.boundary_pc));
        const bool interview=closed && received && mode==MeetingMode::cards;
        const bool reply=interview && conversation.option_count && i%5==1;
        const bool gift_reply=gifts && closed && received && conversation.option_count && !gift_answered && i%5==1;
        if(gift_reply) Require(conversation.option_count==2,"Unexpected gift question");
        if(mail_stage && interview) mail.Observe(conversation,questions,reply);
        if(story && interview && conversation.message_revealed && !conversation.displayed_lines.empty() &&
           conversation.message.find("RAIN")!=std::string::npos) {
            Require(side==2 && questions==4,"Story arrived in the wrong interview");
            spoke_story=true;
        }
        if (reply) {
            std::cout<<"Friend interview option count "<<conversation.option_count<<std::endl;
            if(!mail_stage)
                Require(questions<prompts && conversation.option_count==std::array<unsigned,5>{2,5,7,2,2}[questions],
                        "Unexpected card interview choice");
            ++questions;
        }
        // A fresh Cross after mutual approval or during the close cannot
        // discard the card or skip the announcement and event-33 wait.
        const bool interrupt_card=(card_view.approved && i==card_view.approved) ||
                                  (card_view.closing && i==card_view.closing);
        run.Step(story_key ? story_key : gift_key ? gift_key : right ? 0x20 : accept && abort_choice ? 0x6000 :
                 accept || select || reply || gift_reply ? 0x2000 : cancel || interrupt_card ? 0x4000 : 0);
        if(story && choosing_phone) {
            if(prompt_time==5 || prompt_time==6 || prompt_time==8 || prompt_time==9 || prompt_time==13 || prompt_time==15)
                CheckStoryPanel(run,draft,prompt_time==8 || prompt_time==9 || (prompt_time==15 && side!=2));
            if(prompt_time==11 || prompt_time==17 || prompt_time==18)
                CheckStoryChoice(run,willing,prompt_time>=17 && side!=2);
        }
        if(gift_reply) gift_answered=run.room.conversation_snapshot().chosen_option==1;
        if(mail_stage && reply)
            Require(run.room.conversation_snapshot().chosen_option==1,"Lost the first mail interview choice");
        card_view.Observe(run,install,i+1,mode==MeetingMode::cards,exchanges,meeting && !closed);
        for (const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            if(gifts && name=="meeting-stage-open") {
                Require(!gift_stage && gift_events==1 && !meeting,"Gift stage opened out of order");
                for(unsigned n=0;n<3;++n) room_speaker[n]=event.values.at(n).second;
                gift_stage=true;
            } else if(name=="meeting-gift-preview") {
                Require(gift_stage && !gift_preview && !meeting && event.values.at(0).second==32,
                        "Missing or repeated PRESENT opening");
                gift_preview=true;
            } else if(gifts && name=="meeting-stage-command" && event.values.at(0).second==272) {
                Require(gift_preview && !meeting && !gift_started && !gift_restored,
                        "Wrong ASC272 admission");
                gift_started=true;
            } else if(gifts && name=="meeting-stage-close") {
                Require(gift_started && !gift_restored && meeting,"Unbalanced gift stage");
                for(unsigned n=0;n<3;++n)
                    Require(event.values.at(n).second==room_speaker[n],"Gift changed the room actor");
                if(exchanges)
                    Require(event.values.at(3).second==900 && event.values.at(4).second==0,
                            "Actor missed PRESENT coordinate 344");
                gift_restored=true;
            } else if (name=="meeting-card-phone") {
                Require(!meeting && !choosing_phone && card_view.preview && mode==MeetingMode::cards &&
                        !event.values.at(0).second,"Unexpected card decision or default");
                phone_frame=i;
                choosing_phone=true;
                if(story) CheckStoryChoice(run,false,false);
                else CheckCardChoice(run,false);
            } else if (name=="meeting-card-selection") {
                Require(choosing_phone && !meeting && right && !share && event.values.at(0).second,
                        "Card consent changed without a fresh press");
                share=true;
                if(story) CheckStoryChoice(run,true,false);
                else CheckCardChoice(run,true);
            } else if (name=="meeting-identity-unavailable") {
                Require(damaged && !unavailable && !meeting && choosing_phone && accept,
                        "Card identity failed outside the expected decision");
                unavailable=true;
            } else if (name=="meeting-open") {
                Require(!refuse,"Card session opened without a usable identity or consent");
                if(mode==MeetingMode::cards) {
                    Require(choosing_phone && accept && share==willing,"Card opened before a phone decision");
                    choosing_phone=false;
                    std::cout<<"Card phone participant "<<side<<" default private shared "<<share<<std::endl;
                }
                Require(!gifts || (gift_views==1 && gift_events==1 && gift_started),
                        "Channel opened before the GAME67 offer and speaker");
                Require(!meeting && event.values.at(0).second==int(mode) && event.values.at(1).second==0,
                        "Source meeting command supplied the wrong mode or venue");
                meeting=true;
                std::cout<<"GAME49 selected "<<(words?"shiritori":gifts?"gift exchange":"card exchange")
                         <<" and venue 0"<<std::endl;
            } else if (name=="meeting-gift-choice") {
                Require(!choosing_gift && gifts && event.values.front().second==2,
                        "The two stored gifts did not reach the offer prompt");
                choosing_gift=true;
            } else if (name=="meeting-gift-view") {
                Require(gifts && choosing_gift && !closed && gift_views==gift_events &&
                        (gift_views==0 ? !meeting && event.values.at(0).second==-1 &&
                            event.values.at(1).second==4 && !event.values.at(2).second :
                         gift_views==1 && received && event.values.at(0).second==0 &&
                            event.values.at(1).second==1 && event.values.at(2).second==2 &&
                            event.values.at(3).second==peer_id),
                        "Wrong GAME67 request or repeated screen");
                ++gift_views;
            } else if (name=="meeting-gift-event") {
                Require(gifts && gift_views==gift_events+1 && event.values.at(0).second==35 &&
                        (gift_events==0 ? !meeting && offer_selected && offer_confirmed &&
                            event.values.at(1).second==0 :
                         gift_events==1 && received && receipt_updates==96 && event.values.at(1).second==-1),
                        "Wrong GAME67 event or missing user input");
                if(!gift_events) std::cout<<"GAME67 offer slot 0 event 35"<<std::endl;
                ++gift_events;
            } else if (name=="meeting-gift-approved") {
                Require(exchanges && gifts && meeting && gift_seat<0 && !closed && !received &&
                        event.values.at(0).second==0,"Invalid approval for gift roulette");
                gift_seat=event.values.at(1).second;
                Require(gift_seat==0 || gift_seat==1,"Unknown gift roulette seat");
            } else if (name=="meeting-gift-stopped") {
                Require(gift_seat>=0 && !gift_stopped && !received && !closed &&
                        event.values.at(0).second==36 && event.values.at(1).second==1-gift_seat &&
                        event.values.at(2).second==(gift_seat ? 239 : 232),
                        "The gift roulette did not stop on the peer's sector");
                gift_stopped=true;
                std::cout<<"Gift wheel seat "<<gift_seat<<" target "<<1-gift_seat
                         <<" ticks "<<event.values.at(2).second<<" event 36"<<std::endl;
            } else if (name=="meeting-gift-received") {
                Require(exchanges && gifts && gift_stopped && !received &&
                        event.values.at(0).second==0 && event.values.at(1).second==peer_id,
                        "Gift was not replaced by the peer's item");
                received=true;
                std::cout<<"Received gift "<<peer_id<<" in exchange for "<<local_id<<std::endl;
            } else if (name=="meeting-gift-return") {
                Require(received && !closed && gift_views==2 && gift_events==2 && event.values.at(0).second==0 &&
                        !run.room.inventory_snapshot().visible,"Gift returned before the receipt closed");
                activity=run.room.activity_snapshot().serial;
                closed=true;
                std::cout<<"GAME67 receipt slot 0 event 35 arg -1 held "<<receipt_updates<<" returned"<<std::endl;
            } else if (name=="meeting-shiritori-word") {
                Require(side && words && event.values.at(0).second==int(played.size()+1) &&
                        event.text.size()==2 && event.text[0]==event.text[1],
                        "Shiritori did not consume the test word and reading");
                const bool own=event.values.at(1).second!=0;
                const auto& expected=own ? learned : side==1 ? chain_b : chain_a;
                const auto word=std::find(expected.begin(),expected.end(),event.text[0]);
                Require(word!=expected.end() &&
                        std::find(played.begin(),played.end(),event.text[0])==played.end(),"Word repeated or belongs to the wrong player");
                const auto kana=ShiritoriKana(event.text[1]);
                Require(kana && (played.empty() || (*ShiritoriKana(played.back()))[1]==(*kana)[0]),
                        "Shiritori did not match the previous final kana");
                played.push_back(event.text[0]);
                if (own) own_rows|=1u<<(word-expected.begin());
            } else if (name=="meeting-shiritori-finished") {
                Require(exchanges && words && event.values.at(0).second==(side==1?-1:1) &&
                        event.values.at(1).second==int(played.size()) && played.size()>=5 && played.size()<=6,
                        "Shiritori did not finish on the unmatched tail");
                received=closed=true;
                std::cout<<"Shiritori finished, result "<<event.values.at(0).second<<", "<<played.size()
                         <<" accepted words"<<std::endl;
            } else if (name=="meeting-card-seats") {
                const int local=event.values.at(0).second;
                Require(!saw_seats && meeting && !closed && mode==MeetingMode::cards &&
                        (local==0 || local==1) && event.values.at(1).second==(local^1),
                        "Card did not enumerate two distinct seats before its receipt");
                saw_seats=true;
            } else if (name=="meeting-card-received") {
                Require(saw_seats && side && event.values.at(0).second==601 && event.values.at(1).second==1,
                        "Card was not mutually acknowledged in row 601");
                received=closed=true;
                std::cout<<"Received and acknowledged friend row 601"<<std::endl;
            } else if (name=="meeting-card-interview") {
                Require(interview && ++interviews==1 && questions==prompts && event.values.at(0).second==601,
                        "Friend card interview ended early or twice");
                activity=run.room.activity_snapshot().serial;
            } else if (name=="meeting-closed") {
                Require(!closed && (!refuse || (choosing_phone && accept && !meeting)) &&
                        !exchanges && event.values.at(0).second==int(!side || (cancel_pair && side==1) || abort_choice),
                        "Unexpected connection failure or close");
                closed=true;
            }
        }
    }
    Require(bool(card_view.preview)==(mode==MeetingMode::cards) &&
            gift_answered==(gifts && exchanges) && bool(card_view.returned)==(mode==MeetingMode::cards && exchanges),
            "Card presentation did not match the meeting outcome");
    if(interviews!=expected_interviews || questions!=prompts*expected_interviews) {
        const auto status=run.room.conversation_snapshot();
        throw std::runtime_error("Missing card interview after "+std::to_string(questions)+" replies at "+
            std::to_string(status.message_pc)+" on topic "+std::to_string(status.topic_pc));
    }
    Require(meeting!=refuse && closed && received==exchanges && run.room.activity_snapshot().serial>activity &&
            ReadRetailSlot(slot)==baseline,"Exchange did not return to activity or saved without a request");
    if(mode==MeetingMode::cards) {
        Require(card_view.preview && card_view.restored>card_view.preview,"MEISHI did not restore the room actor");
        std::cout<<"MEISHI ASC 266 ready before GAME61 room restored exchange "<<unsigned(exchanges)<<std::endl;
    }
    if(mail_stage) mail.Verify();
    if(story) {
        Require(spoke_story==(side==2),"Story did not reach only the intended peer");
        if(!side) {
            run.Save();
            const auto snapshot=DecodeTestSlot(ReadRetailSlot(slot));
            const auto state=RoomSaveOwners::FromActorGraph(snapshot->actor);
            Require(story_bytes(state.contact_history[0])==story_bytes(owners.contact_history[0]),
                    "Cancelled card consumed the reviewed story");
            std::cout<<"Reviewed story side 0 included 1 sent 0 received 0 retained 1 prompts 0\n";
        }
    }
    if (words) {
        if (bad_reply)
            Require(reply_delivered && played.size()==1 && played.front()==learned.front(),
                    "An invalid reply was not delivered or was accepted");
        if (!side) Require(played.empty(),"A cancelled match without a partner played a word");
        run.Save();
        const auto stored=DecodeTestSlot(ReadRetailSlot(slot));
        const auto after=RoomSaveOwners::FromActorGraph(stored->actor);
        shiritori_cold_checks::Check(owners,after,side,exchanges,played.size(),calendar);
        const auto& dictionary=after.dictionary.children.front().children;
        for (unsigned index=0;index<learned.size();++index) {
            const auto& fields=dictionary.at(163+index).children.front().children;
            Require(fields.at(1).text==learned[index] && fields.at(2).text==learned[index] &&
                    bool(fields.at(11).word&8)==(exchanges && bool(own_rows&(1u<<index))),
                    "Saved shiritori word or usage mark differs from the match");
        }
        Require(ReadRetailSlot(source)==input,"Shiritori changed the source test slot");
        if (bad_reply) std::cout<<"Shiritori rejected reply "<<unsigned(bad_move)<<" and returned without marking words\n";
        if (!side) std::cout<<"Shiritori cancelled waiting and returned without marking words\n";
        if (linked) {
            CheckMeetingCarry(owners,after,mode);
            ReportMeetingInventory("linked_inventory",after.inventory);
        }
        return 0;
    }
    if (gifts) {
        Require(gift_restored,"Gift exchange left its speaker on stage");
        std::cout<<"PRESENT event 32 ASC 272 room restored exchange "<<unsigned(exchanges)<<std::endl;
        Require(gift_views==1+unsigned(exchanges) && gift_events==gift_views &&
                receipt_updates==(exchanges?96u:0u),"Missing gift confirmation or unexpected receipt");
        if (cancel_pair) {
            Require(fs::exists(ready_gate/"1") && fs::exists(ready_gate/"2"),"Cancelled before both gifts were prepared");
            std::cout<<"Prepared gift exchange closed without committing (participant "<<side<<")\n";
        }
        CheckMeetingBag(run,exchanges?peer_id:local_id,other_id);
        run.Save();
        const auto replacement=DecodeTestSlot(ReadRetailSlot(slot));
        const auto after=RoomSaveOwners::FromActorGraph(replacement->actor);
        Require(EncodeKscSaveGraph(after.inventory.children.at(0))==
                EncodeKscSaveGraph(expected_inventory.children.at(0)),
                "Unexpected saved inventory row or gift ownership");
        const auto& initial=owners.inventory.children.at(0).children;
        const auto& final=after.inventory.children.at(0).children;
        for (unsigned row=1;row<RoomInventory::slot_count;++row)
            Require(EncodeKscSaveGraph(initial.at(row).children.at(0))==
                    EncodeKscSaveGraph(final.at(row).children.at(0)),
                    "Gift exchange changed an unrelated slot");
        Require(ReadRetailSlot(source)==input,"The source slot changed while exchanging gifts");
        ReportMeetingInventory("saved_gift",after.inventory);
        if (linked) CheckMeetingCarry(owners,after,mode,exchanges);
        return 0;
    }
    run.OpenSection(0,9);
    auto page=run.room.notebook_snapshot();
    if (refuse) {
        Require(!opens && damaged==unavailable && share &&
                page.count==unsigned(damaged) && page.row==(damaged ? 601 : -1) &&
                (!damaged || page.written==peer) && ReadRetailSlot(slot)==baseline && ReadRetailSlot(source)==input,
                "Refused card changed the notebook, saved without permission or used the channel");
        if (abort_choice)
            Require(!fs::exists(install/"savedata"/"dokodemo-card-id.bin"),"A declined visit created an identity");
        std::cout<<"Card preflight "<<(damaged ? "invalid" : "cancel")
                 <<" opens "<<opens<<" notebook "<<page.count<<" activity resumed\n";
        return 0;
    }
    if (!side) {
        Require(page.count==0 && page.row==-1,"Waiting/cancel created a friend");
        Require(ReadRetailSlot(source)==input,"The source fixture changed");
        std::cout<<"Source cancellation returned to the room with an empty notebook\n";
        return 0;
    }
    Require(page.count==1 && page.row==601 && page.written==peer,"Peer entry did not reach the notebook list");
    run.Key(0x2000);
    Require(run.room.notebook_snapshot().action_cursor==0,"No details command after a card exchange");
    run.Key(0x2000);
    Require(run.room.notebook_snapshot().detail && run.room.notebook_snapshot().written==peer,
            "Peer's card did not open");
    run.Key(0x4000);
    run.CloseSection();
    run.Save();
    const auto replacement=DecodeTestSlot(ReadRetailSlot(slot));
    auto state=RoomSaveOwners::FromActorGraph(replacement->actor);
    if (linked) CheckMeetingCarry(owners,state,mode);
    if(story) {
        auto expected=owners.contact_history.at(0);
        if(side==1) expected.children.at(0).children.at(0)={};
        Require(story_bytes(state.contact_history[0])==story_bytes(expected),
                "Card story release disagrees with final consent");
        std::cout<<"Reviewed story side "<<side<<" included "<<(side==1)<<" sent "<<(side==1)
                 <<" received "<<spoke_story<<" retained "<<(side==2)<<" prompts "<<questions<<'\n';
    }
    CheckMeetingDiary(state);
    const auto& taken=state.dictionary.children.at(0).children.at(601).children.at(0).children;
    card_view.Verify(run,install,taken,side);
    Require(taken.size()==30 && taken.at(1).text==peer && !(taken.at(0).word&2) &&
            replacement->profile.ReadProfile().player.text()==player,"Own identity or peer receipt did not persist");
    Require(taken.at(12).word==0x20000084u && taken.at(13).text==peer,
            "The local opinion or alias did not survive the visit");
    std::cout<<"Interview local "<<side<<" prompts "<<questions<<" completed "<<interviews
             <<" opinion 132 alias matched"<<std::endl;
    if(mail_stage) {
        const auto& original=rows.at(601).children.at(0).children;
        card_mail::CheckInventory(owners,state);
        Require(original.at(20).word==0x20000000u+mail_stage-1 && taken.at(20).word==0x20000000u+mail_stage &&
                original.at(19).word==taken.at(19).word,"Mail lost the peer ID or visit count");
        card_mail::CheckRows(state,replacement->profile.SavedAt(),side,mail_stage);
        std::cout<<"Mail "<<(mail_stage==2?"answered":"reported")<<" side "<<side<<" row 601 prompts "
                 <<questions<<" lines "<<mail.lines<<" fields 140\n";
    }
    if (retry) {
        const auto& original=rows.at(601).children.at(0).children;
        Require(original.at(20).word==0x20000001 && taken.at(20).word==0x20000002 &&
                original.at(19).word==taken.at(19).word &&
                original.at(25).text==(side==1 ? "" : "111") && taken.at(25).text==(side==1 ? "222" : ""),
                "A repeat did not retain the same ID, increment visits and apply current consent");
        std::cout<<"Revisited friend "<<side<<" row 601 same id visits 2 entries 1\n";
    }
    if(!linked && visit==CardVisit::first) {
        const auto key=ReadRetailSlot(slot);
        const auto saves=run.saves;
        run.Until([&]{return run.room.room_controller_free() && run.room.activity_snapshot().remaining_ticks>8;},
                  "No free control after the meeting",6400);
        run.keyboard=std::make_unique<TitleRenderer>();
        std::string error;
        Require(run.keyboard->LoadSoftkey(install/"assets/game/title",error),"Missing meeting keyboard");
        std::vector<std::pair<unsigned,std::string>> lines;
        const auto contact=run.Contact(false,false,{},&lines);
        const auto spoken=std::count_if(lines.begin(),lines.end(),[peer](const auto& item) {
            return item.second.find(peer)!=std::string::npos;
        });
        std::cout<<"After card side "<<side<<" topic "<<std::hex<<contact.topic<<std::dec
                 <<" messages "<<lines.size()<<" names "<<spoken<<" answers "<<contact.answers
                 <<" activity "<<*run.room.activity_snapshot().started_command<<" saves "<<run.saves-saves<<std::endl;
        Require(contact.topic==0x89a8a && lines.size()>=2 && spoken &&
                run.saves==saves && key==ReadRetailSlot(slot),"Card partner was missing from the first free conversation");
    }
    ResumeDayRoom reboot(install,*replacement,calendar);
    reboot.Start(previous_day,previous_day);
    reboot.OpenSection(0,9);
    Require(reboot.room.notebook_snapshot().row==601 && reboot.room.notebook_snapshot().written==peer &&
            ReadRetailSlot(source)==input,"Cold notebook lost its saved friend or changed the source");
    std::cout<<"Protected slot and cold notebook contain "<<peer<<'\n';
    return 0;
}

int CheckColdMeetingCard(const std::filesystem::path& install,unsigned side,bool retry=false,bool forgotten=false,
                         unsigned mail_stage=0,bool received_gift=false) {
    using namespace dokodemo::gameplay;
    Require(side==1 || side==2,"Invalid cold meeting participant");
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto before=ReadRetailSlot(slot);
    const auto saved=DecodeRetailUtilityRequest(before,RetailSaveProfile{});
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const auto profile=saved.profile.ReadProfile();
    const auto visits=mail_stage?mail_stage:(retry || received_gift)?2u:1u;
    const bool reverse=retry || forgotten || mail_stage>=2;
    const std::string_view own=side==1 ? "HANA" : "SORA", peer=side==1 ? "SORA" : "HANA";
    const std::string_view phone=side==1 ? "111" : "222", peer_phone=side==1 ? "222" : "111";
    Require(profile.actor==0 && profile.player.text()==own && profile.phone.text()==phone,
            "Wrong player identity on cold meeting load");
    const auto& rows=owners.dictionary.children.at(0).children;
    auto sent=rows.at(600).children.at(0);
    const auto& received=rows.at(601).children.at(0);
    Require(sent.children.size()==30 && received.children.size()==30 &&
            sent.children.at(1).text==own && sent.children.at(25).text==phone &&
            received.children.at(1).text==peer &&
            ((side==2)!=reverse ? received.children.at(25).text==peer_phone :
                       !received.children.at(25).word && received.children.at(25).text.empty()) &&
            received.children.at(0).word==0x20003224u && received.children.at(7).word==0x20000004u &&
            (received.children.at(8).word&2) && (received.children.at(19).word>>28)==2 &&
            received.children.at(20).word==(0x20000000u|visits),"Saved friend card or own card differs");
    Require(received.children.at(12).word==0x20000084u && received.children.at(13).text==peer,
            "The selected relationship or alias changed after reloading");
    CheckMeetingDiary(owners);

    const int day=int(owners.day_words[0].children.at(0).word&0x0fffffffu);
    ResumeDayRoom room(install,saved,saved.profile.SavedAt());
    room.Start(day,day);
    room.OpenSection(0,9);
    const auto page=room.room.notebook_snapshot();
    Require(page.count==1 && page.row==601 && page.written==peer,"Cold notebook lost the peer's entry");
    room.Key(0x2000);
    Require(room.room.notebook_snapshot().action_cursor==0,"No details command after a cold load");
    room.Key(0x2000);
    const auto detail=room.room.notebook_snapshot();
    Require(detail.detail && detail.written==peer && ReadRetailSlot(slot)==before,
            "Cold notebook did not open the peer's card intact");
    if((side==2)!=reverse) sent.children.at(25)={};
    const auto savedata=install/"savedata";
    Require(std::filesystem::is_regular_file(savedata/"dokodemo-card-id.bin"),
            "No installation identity on restart");
    sent.children.at(19)={0x20000000u|LocalCardId(savedata),{},{}};
    // The local fields, including relationship and visit count, belong
    // to the recipient. Compare the nine values that must cross intact.
    const auto hash=[](const KscSaveValue& card) {
        KscSaveValue transfer{0x90000009u,{},{}};
        for(unsigned field:{1u,2u,19u,21u,22u,23u,24u,25u,26u})
            transfer.children.push_back(card.children.at(field));
        const auto bytes=EncodeKscSaveGraph(transfer);
        return dokodemo::core::sha256_hex(bytes.data(),bytes.size());
    };
    if(mail_stage) {
        card_mail::CheckRows(owners,saved.profile.SavedAt(),side,mail_stage);
        std::cout<<"Cold mail side "<<side<<" stage "<<mail_stage<<" pending "<<(mail_stage<3)<<" fields 140\n";
    }
    std::cout<<"Card registration cold "<<side<<" row 601 tag 2 visits "<<visits<<" flag 3224 fields 9\n";
    std::cout<<"cold_meeting actor=0 row=601 owner="<<peer<<" nickname=matched"<<"\n";
    std::cout<<"cold_card own="<<own<<" peer="<<peer<<" sent="<<hash(sent)<<" received="<<hash(received)<<'\n';
    return 0;
}

int CheckColdMeetingGift(const std::filesystem::path& install) {
    using namespace dokodemo::gameplay;
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto request=ReadRetailSlot(slot);
    const auto saved=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const int day=int(owners.day_words[0].children.at(0).word&0x0fffffffu);
    RoomInventory inventory;
    std::string error;
    if (!inventory.Load(install/"assets/game",error)) throw std::runtime_error(error);
    inventory.RestoreSaveTable(owners.inventory);
    const auto* offered=inventory.slot_item(0);
    const auto* other=inventory.slot_item(1);
    Require(offered && other,"The cold gift slot lacked either stored item");
    ResumeDayRoom room(install,saved,saved.profile.SavedAt());
    room.Start(day,day);
    CheckMeetingBag(room,offered->id,other->id);
    Require(ReadRetailSlot(slot)==request,"Cold bag wrote the slot");
    ReportMeetingInventory("cold_gift",owners.inventory);
    return 0;
}

int CheckColdMeetingLinks(const std::filesystem::path& install,unsigned side) {
    using namespace dokodemo::gameplay;
    CheckColdMeetingCard(install,side,false,false,0,true);
    CheckColdMeetingGift(install);
    const auto slot=install/"savedata"/"UCJS10002000";
    const auto request=ReadRetailSlot(slot);
    const auto saved=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    const auto owners=RoomSaveOwners::FromActorGraph(saved.actor);
    const int day=int(owners.day_words[0].children.at(0).word&0x0fffffffu);
    const auto& dictionary=owners.dictionary.children.at(0).children;
    ResumeDayRoom room(install,saved,saved.profile.SavedAt());
    room.Start(day,day);
    room.OpenSection(1,8);
    room.Key(0x80);
    std::set<unsigned> visited;
    unsigned used=0;
    for (unsigned i=0;i<3;++i) {
        const auto row=room.room.notebook_snapshot();
        Require(row.tab==13 && row.count==3 && row.row>=163 && row.row<=165 &&
                visited.insert(unsigned(row.row)).second,"Cold word memo lost a linked word");
        const auto& fields=dictionary.at(row.row).children.at(0).children;
        Require(row.written==fields.at(1).text && row.reading==fields.at(2).text,
                "Cold word memo did not display the saved word");
        used+=bool(fields.at(11).word&8);
        room.Key(0x40);
    }
    Require(used>=2 && ReadRetailSlot(slot)==request,"Cold linked room lost its used words or wrote the slot");
    std::cout<<"Cold linked room reopened the friend card, gift bag and three dictionary rows\n";
    return 0;
}
