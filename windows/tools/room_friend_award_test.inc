// Each session starts at home. GAME49 hands the card to the test.
// Bulk contacts use the real card receiver, each boundary card goes through
// the meeting, the interview and the ordinary contact return.
void CheckCardAwards(const std::filesystem::path& dir,const recovered::PackageView& font,unsigned actor,
                     ObservedProgram& meetings,bool away=false) {
    using gameplay::KscSaveValue;
    using gameplay::RoomInventory;
    using gameplay::RoomVocabulary;
    Check(actor<5,"Unknown notebook award actor");
    const auto profile=[](unsigned species,const char* nickname,const char* player,int gender) {
        gameplay::ProfileText nick,name,phone;
        Check(nick.Assign(nickname) && name.Assign(player),"Invalid notebook award profile");
        return gameplay::AdoptProfile(species,nick,name,gender,1980,1,1,1,phone,{0,0,0,12,19,11,2026});
    };
    const auto owner=profile(actor,"POKE","NANA",2);
    constexpr unsigned minute=14140080; // 2026-11-19 noon, minutes since 2000-01-01.
    recovered::RngNativeOwner rng,selection;
    rng.ApplyInitializerTimeT32(168,1,"Notebook award meeting");
    // Isolate the four BI11 draws from actor-specific acknowledgments.
    selection.ApplyInitializerTimeT32(5790,2,"Notebook award catalogue");
    gameplay::RoomTalkState talk;
    gameplay::ColdRoomActor body;
    RoomInventory bag;
    std::string error;
    if(!talk.Load(dir,owner,error) || !body.Load(dir.parent_path().parent_path().parent_path(),actor,2,error) ||
       !bag.Load(dir.parent_path(),error)) throw std::runtime_error(error);
    auto& words=talk.vocabulary();
    talk.SetCalendarMinute(minute);
    words.StartActorScript(rng.NextC3234(),&rng);
    talk.EnterWithoutIntroduction();
    talk.SetRoomDay(1);
    talk.EnablePeerMeetings();
    body.EnterWithoutInvitation();
    for(unsigned i=0;i<512 && !body.entrance_finished();++i)
        if(!body.Advance()) throw std::runtime_error(body.error());
    Check(body.entrance_finished() && talk.finished() && !gameplay::CountIntroductionFriends(words),
          "Notebook award session did not start at home");
    RoomVocabulary peers[2];
    for(unsigned i=0;i<2;++i) {
        auto& peer=peers[i];
        if(!peer.Load(dir,profile((actor+1)%5,"KUMA",i?"REI":"MINA",int(i+1)),error))
            throw std::runtime_error(error);
        peer.SetCalendarMinute(minute);
        peer.StartActorScript(rng.NextC3234(),&rng);
    }
    const auto empty=bag.SaveTable();
    Check(bag.AwardGift(actor,0,owner.nickname.text(),2026,11,19)==0,"Missing initial inventory item");
    const auto initial=bag.SaveTable();

    // Independent KSC operands. ROBO 32A3 visits catalogue entries in ID
    // order. A card has four unconditional matches. Gender bit 1 adds one.
    // Opinion bits 2 or 4 add eleven, plus fourteen for opposite gender
    // and one for gender bit 1. The first draw exercises a later group.
    struct Tier {
        unsigned count,peer,answer,opinion,flag,bound,index,id;
    };
    constexpr Tier tiers[]{
        {10,0,1,0x084,0x1000,31,21,106},
        {30,1,2,0x042,0x2000,15, 0, 49},
        {50,0,3,0x021,0x4000, 5, 0,116},
        {99,1,4,0x108,0x8000, 4, 0,120}
    };
    // Local operands 0,1,2 of the three messages in the award announcement.
    struct Messages { unsigned friend_name,total,item; };
    constexpr Messages messages[]{
        {0xccba,0xccff,0xcd2f}, {0xd812,0xd853,0xd881}, {0xcbfd,0xcc42,0xcc70},
        {0xda7d,0xdac2,0xdaf4}, {0xd673,0xd6b4,0xd6e2}
    };
    const auto sites=messages[actor];
    constexpr unsigned first_scenes[]{12,19,3,16,11};
    constexpr unsigned receipts[]{0x11e85,0x1287e,0x12456,0x12e9e,0x129d4};
    const auto scene=first_scenes[actor];
    unsigned destination=0,travel_word=0;
    const auto same=[](const KscSaveValue& a,const KscSaveValue& b) {
        return gameplay::EncodeKscSaveGraph(a)==gameplay::EncodeKscSaveGraph(b);
    };
    unsigned key=0x08001000,flags=0,modals=0,returns=0;
    const auto marker=[&] { return words.OwnFriendCard().children.at(29).word; };
    const auto fill=[&](unsigned count) {
        for(auto n=gameplay::CountIntroductionFriends(words);n<count;++n)
            Check(words.ReceiveFriendCard(peers[0].OfferFriendCard(false,++key))==601+n,
                  "Wrong notebook fixture slot");
    };
    std::vector<unsigned> receipt_commands;
    const auto step=[&](unsigned keys) {
        talk.Step(keys,true,body.command_ready(),&font,false,{},&rng);
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Award stopped at "+std::to_string(*pc));
        if(auto command=talk.actor_command()) {
            Check(body.Request(*command),"Missing award actor command");
            if(away && talk.card_award_returning() && *command>=261 && *command<=264)
                receipt_commands.push_back(*command);
        }
        body.SetMood(talk.mood());
        if(away) {
            (void)talk.TakeOutingWideCamera();
            (void)talk.TakeOutingWipe();
        }
    };
    if(away) {
        constexpr unsigned period=2;
        talk.SetOutingEnvironment(false,false,period,0);
        Check(actor ? talk.BeginNamedOuting(period,false,rng) : talk.BeginOuting(period),
              "Could not start notebook outing");
        std::string choice;
        for(unsigned tick=0;tick<16000 && !talk.finished();++tick) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(const auto bound=talk.random_requested()) {
                Check(*bound>0,"Empty notebook outing draw");
                talk.SupplyRandom(rng.NextC3234()%*bound);
            }
            unsigned keys=0;
            if(talk.answer_interactive()) {
                const auto& options=talk.answer_options();
                Check(choice.empty() && options.size()==2 && !options.front().empty() && !talk.answer_cursor(),
                      "Missing first destination or repeated outing question");
                choice=options.front();
                keys=0x2000;
            }
            step(keys);
            if(const auto request=talk.outing_scene_request()) {
                const auto& d=talk.outing_descriptor();
                Check(!destination && *request==scene && d && d->kind==scene && d->destination &&
                      d->label==choice && d->eligibility_word>=0 && !d->written.empty() &&
                      d->written==words.DisplayName(d->word) && talk.outing_labels()[0]==d->title &&
                      talk.FinishOutingScene(scene),"Notebook outing lost the selected destination");
                destination=d->destination;
                travel_word=d->word;
            }
        }
        const auto place=talk.contact_location();
        Check(talk.finished() && talk.ordinary_source_return() && destination && place.scene==scene &&
              place.kind==scene && place.descriptor_id==destination && place.transfer_minute==minute &&
              talk.outing_return_deadline() && (words.FieldInt(travel_word,11)&4) &&
              !talk.card_award_returning() && !talk.outing_inventory_restore_requested(),
              "Notebook meeting started before the destination was published");
    }
    const auto meet=[&](const Tier& tier,unsigned count,bool award,const char* outcome) {
        const auto row=600+count;
        const auto card=peers[tier.peer].OfferFriendCard(false,++key);
        const auto& original=card.children.at(1).text;
        const auto target=flags|(award?tier.flag:0u);
        const auto target_word=target?0x20000000u|target:0u;
        auto player=words.OwnFriendCard();
        auto inventory=bag.SaveTable();
        KscSaveValue registered;
        const auto slot=bag.count();
        const unsigned choices[]{0,0,tier.answer-1,2,modals%2};
        constexpr unsigned lengths[]{5,2,5,7,2};
        const unsigned expected_asks=award?5:4;
        const bool with_story=!away && award && count==10;
        unsigned asks=0;
        bool pressed=false,received=false,drawn=false,opened=false,returned=false;
        bool named=false,total=false,item=false;
        bool home=false,restored=false,receipt=false;
        std::string alias,announced;
        Check(gameplay::CountIntroductionFriends(words)+1==count &&
              marker()==(flags?0x20000000u|flags:0u) && !talk.TakeCardInterviewReturn() &&
              !talk.inventory_requested() && talk.BeginFriendsExchange(7,bag) &&
              !talk.counted_contact() && !talk.friends_reset_contact_timer(),
              "Invalid notebook award preflight");
        for(unsigned tick=0;tick<16000 && !talk.finished();++tick) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(const auto bound=talk.random_requested()) {
                Check(*bound>0,"Empty meeting draw");
                if(asks==4 && !returned) {
                    Check(award && !drawn && *bound==tier.bound && marker()==target_word &&
                          !bag.slot_item(int(slot)) && words.FieldText(row,13)==alias,
                          "Wrong gift predicate count, reservation order or duplicate draw");
                    const auto pick=selection.NextC3234()%*bound;
                    Check(pick==tier.index,"Unexpected notebook gift draw");
                    talk.SupplyRandom(pick);
                    drawn=true;
                } else talk.SupplyRandom(rng.NextC3234()%*bound);
            }
            if(const auto ticket=talk.meeting_request()) {
                Check(!received && asks==1 && ticket->mode==gameplay::MeetingMode::cards &&
                      ticket->venue==0 && words.FriendCardSlot(card)==row,"Wrong notebook award handoff");
                if(with_story) CheckRepeatHandoff(talk,body,font,rng,actor,0,card,row);
                else Check(words.ReceiveFriendCard(card)==row,"Wrong notebook award registration");
                registered=words.FriendCard(row);
                Check(registered.children.size()==30 && registered.children[20].word==0x20000001 &&
                      words.FieldInt(row,0)==0x3224 && words.FieldInt(row,7)==4 &&
                      words.FieldInt(row,9)==(tier.peer?6:9) && !(words.FieldInt(row,11)&2) &&
                      !words.FieldInt(row,12) && !words.HasField(row,13),
                      "Unexpected initial award card");
                received=true;
                talk.FinishPeerMeeting(true,row,false,with_story?"MAPLE":"");
            }
            Check(!talk.gift_requested() && !talk.word_entry_requested(),"Unexpected shortcut in notebook award");
            unsigned keys=0;
            if(talk.answer_interactive()) {
                const auto& options=talk.answer_options();
                Check(!returned && asks<expected_asks && options.size()==lengths[asks] &&
                      !options.at(choices[asks]).empty(),"Unexpected notebook award prompt");
                if(!asks) Check(!received && options==places,"Unexpected notebook award venues");
                else Check(received,"Interview before card transfer");
                if(asks==3) {
                    alias=options[choices[asks]];
                    Check(alias.find(original)==0 && alias.size()>original.size() &&
                          words.FieldInt(row,12)==int(tier.opinion),"Wrong award alias or opinion");
                }
                if(asks==4) Check(drawn && bag.slot_item(int(slot)),"Award question preceded delivery");
                if(!pressed) keys=talk.answer_cursor()==choices[asks]?0x2000:0x40;
            }
            step(keys);
            pressed=keys!=0;
            if(keys==0x2000) {
                Check(talk.answer_closing() && talk.last_answer()==int(choices[asks]+1),"Lost notebook answer");
                ++asks;
            }
            if(talk.visible() && talk.message_pc()==sites.friend_name) {
                const auto& operands=talk.message_word_operands();
                Check(drawn && asks==5 && talk.text().find(alias)!=std::string_view::npos &&
                      operands.size()==1 && operands[0].row==int(row) && operands[0].field==13,
                      "Award announcement did not use the friend's alias");
                named=true;
            }
            if(talk.visible() && talk.message_pc()==sites.total) {
                Check(named && talk.text().find(count==99?std::string(owner.player.text()):std::to_string(count))
                      !=std::string_view::npos,"Wrong notebook milestone announcement");
                total=true;
            }
            if(talk.visible() && talk.message_pc()==sites.item) {
                const auto* gift=bag.slot_item(int(slot));
                Check(total && gift && talk.text().find(gift->name)!=std::string_view::npos,
                      "Award announcement lost the new item name");
                if(away) announced=gift->name;
                item=true;
            }
            if(away && talk.outing_scene_request()) {
                Check(item && !home && !opened && !returned && talk.card_award_returning() &&
                      talk.contact_location().scene==scene && *talk.outing_scene_request()==0 &&
                      !talk.FinishOutingScene(scene) && talk.FinishOutingScene(0) && !talk.FinishOutingScene(0),
                      "Wrong scene handoff during the notebook award");
                home=true;
            }
            // Named outings bind the home models at the scene handoff.
            // Toro's transfer waits separately for the inventory owner.
            if(away && talk.outing_inventory_restore_requested()) {
                Check(!actor && home && !restored && !receipt && talk.card_award_returning() &&
                      talk.FinishOutingInventoryRestore() && !talk.FinishOutingInventoryRestore(),
                      "Unexpected notebook inventory restore");
                restored=true;
            }
            // The receipt at inventory+0x50 has a fixed line. Compare the
            // slot's name to the earlier announcement across the transfer.
            if(away && talk.visible() && talk.message_pc()==receipts[actor]) {
                const auto* gift=bag.slot_item(int(slot));
                Check(home && (actor || restored) && !opened && talk.card_award_returning() &&
                      !talk.contact_location().scene && !talk.secondary_speaker() && !talk.message_style() &&
                      !talk.text().empty() && gift && !announced.empty() && gift->name==announced,
                      "Missing notebook gift at the home receipt");
                receipt=true;
            }
            if(const auto wanted=talk.inventory_requested()) {
                if(away) Check(receipt && talk.card_award_returning(),"Inventory preceded the home receipt");
                Check(award && item && !opened && !returned && *wanted==int(slot) && marker()==target_word &&
                      !talk.TakeCardInterviewReturn(),"Unexpected notebook inventory handoff");
                const auto* gift=bag.slot_item(*wanted);
                const auto property=(tier.id==49 || tier.id==106)?1u:0u;
                const bool named_item=tier.id!=116 && tier.id!=120;
                const std::array<std::uint32_t,10> expected{
                    0x20000000u|tier.id,0x60000000u,0x60000000u,0x20000000u|property,
                    0x20261119u,0x20000000u,0,0,0,0x20000000u
                };
                Check(gift && gift->fields==expected && gift->id==int(tier.id) && gift->category==1 &&
                      !gift->name.empty() && (gift->name.find(original)!=std::string::npos)==named_item &&
                      gift->description.find(original)!=std::string::npos && gift->name.find(alias)==std::string::npos &&
                      gift->description.find(alias)==std::string::npos,
                      "Wrong inventory record or alias substituted into the gift");
                inventory.children.at(0).children.at(slot)=bag.SaveRow(slot);
                bag.Open(*wanted,0);
                bag.Step(0);
                Check(bag.list_ready() && bag.selected_item()==gift && bag.count()==slot+1 &&
                      bag.action_count()==5,"Award did not open the new item at home");
                bag.Step(0x4000);
                bag.Step(0);
                Check(bag.closed() && bag.slot_item(*wanted)==gift && !bag.requested_action(),
                      "Closing the award lost or modified its slot");
                talk.FinishInventory(false);
                opened=true;
                ++modals;
            }
            if(const auto result=talk.TakeCardInterviewReturn()) {
                if(away) Check(!talk.card_award_returning(),"Notebook return retained the transfer owner");
                Check(!returned && received && *result==row && !talk.TakeCardInterviewReturn() &&
                      !talk.finished() && !talk.counted_contact() && !talk.friends_reset_contact_timer() &&
                      asks==expected_asks && drawn==award && opened==award && !alias.empty(),
                      "Notebook award returned early or twice");
                registered.children.at(12)={0x20000000u|tier.opinion,{},{}};
                registered.children.at(13)={0x50000000u,alias,{}};
                player.children.at(29).word=target_word;
                Check(same(registered,words.FriendCard(row)) && same(player,words.OwnFriendCard()),
                      "Unexpected change to the player or the awarded card");
                returned=true;
                ++returns;
            }
        }
        Check(returned && talk.finished() && talk.ordinary_source_return() && talk.counted_contact() &&
              talk.friends_reset_contact_timer() && !talk.meeting_request() && !talk.inventory_requested() &&
              !talk.TakeCardInterviewReturn() && !talk.TakeVisitorContact() && marker()==target_word &&
              gameplay::CountIntroductionFriends(words)==count && same(inventory.children.at(0),bag.SaveTable().children.at(0)),
              "Notebook award lost its caller, marker or inventory");
        if(with_story) {
            gameplay::RoomRumors restored;
            restored.RestoreSaveTable(talk.rumors().SaveTable());
            Check(restored.candidates()==1 && restored.Take(0)==gameplay::RoomRumors::Pair{alias,"MAPLE"} &&
                  !restored.candidates(),"Missing story after notebook award");
            std::cout<<"Story interview actor "<<actor<<" row "<<row<<" reply 0 stored 1 return 1"<<std::endl;
        }
        flags=target;
        if(away) {
            Check(receipt_commands==std::vector<unsigned>{261,263},"Wrong initial gift return poses");
            const auto place=talk.contact_location();
            Check(home && restored==!actor && receipt && !place.scene && !place.kind && !place.descriptor_id &&
                  !talk.outing_return_deadline() && !(words.FieldInt(travel_word,11)&4) &&
                  !talk.outing_scene_request() && !talk.outing_inventory_restore_requested() &&
                  !talk.card_award_returning() && modals==1 && returns==1 && bag.count()==2,
                  "Notebook award did not release the destination and return home");
            std::cout<<"Actor "<<actor<<" away notebook friends "<<count<<" scene "<<scene
                     <<" descriptor "<<destination<<" restores "<<unsigned(restored)<<" receipt "<<unsigned(receipt)
                     <<" flags "<<flags<<" gift "<<tier.id<<" slot "<<slot<<" asks "<<asks
                     <<" returns "<<returns<<std::endl;
            return;
        }
        std::cout<<"Actor "<<actor<<" notebook friends "<<count<<" outcome "<<outcome
                 <<" flags "<<flags<<" candidates "<<(drawn?tier.bound:0)<<" gift "<<(opened?int(tier.id):-1)
                 <<" slot "<<(opened?int(slot):-1)<<" asks "<<asks<<std::endl;
    };
    if(away) {
        fill(tiers[0].count-1);
        meet(tiers[0],tiers[0].count,true,"awarded");
        return;
    }
    // Keep the optional trip used to set up the destination out of this record.
    const auto script=talk_sweep::Track(talk,true);
    for(const auto& tier:tiers) {
        fill(tier.count-2);
        meet(tier,tier.count-1,false,"below");
        const auto reset=[&] {
            Check(talk.ForgetFriend(tier.count) && !talk.ForgetFriend(tier.count) &&
                  gameplay::CountIntroductionFriends(words)==tier.count-1 &&
                  marker()==(flags?0x20000000u|flags:0u),"Deleting the last card changed the award marker");
        };
        if(tier.count==10) {
            bag.RestoreSaveTable(empty);
            meet(tier,10,false,"empty");
            reset();
            for(int i=0;i<RoomInventory::slot_count;++i)
                Check(bag.AwardGift(actor,0,owner.nickname.text(),2026,11,19)==i,"Could not fill inventory");
            meet(tier,10,false,"full");
            reset();
            bag.RestoreSaveTable(initial);
        }
        meet(tier,tier.count,true,"awarded");
        // Preserve the earned mark across a real table restore, then cross
        // the same threshold with a different first-time card.
        words.RestoreSaveTables(words.DictionarySaveTable(),words.QuestionSaveTable());
        bag.RestoreSaveTable(bag.SaveTable());
        reset();
        meet(tier,tier.count,false,"claimed");
    }
    Check(flags==0xf000 && modals==4 && returns==14 && bag.count()==5 &&
          gameplay::CountIntroductionFriends(words)==99,"Incomplete notebook award sequence");
    RecordProgram(meetings,*script);
    std::cout<<"Actor "<<actor<<" notebook awards "<<modals<<" returns "<<returns
             <<" flags "<<flags<<" items "<<bag.count()<<std::endl;
}
