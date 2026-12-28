// Start on the roof reached by the production outing code. The gift belongs to
// this location and to this actor's vocabulary, not to the opening gift pool.
void PrepareOutingGift(gameplay::RoomTalkState& talk,const recovered::PackageView& font,
                       bool here=false,bool linked=false) {
    auto teach=[&](const std::string& word,unsigned category,unsigned expected) {
        std::vector<unsigned> messages,answers;
        Check(talk.BeginTeaching(),"Prepare an outing word");
        FinishTeaching(talk,font,word,word,{category},messages,answers);
        const auto row=talk.learned_word_row();
        Check(talk.finished() && talk.ordinary_source_return() && row && *row==expected,"Teaching return");
        if(here) {
            Check(std::count(answers.begin(),answers.end(),0x449d)==1 &&
                  std::count(messages.begin(),messages.end(),0x44d0)==1 &&
                  talk.vocabulary().HasField(*row,10) && talk.vocabulary().HasField(163,10) &&
                  talk.vocabulary().FieldInt(*row,10)==talk.vocabulary().FieldInt(163,10),
                  "The location question did not associate the learned word");
        }
    };
    if(!here) teach("\x82\xdc\x82\xbf",7,163); // まち
    if(here || !linked) teach("\x82\xb2\x82\xcd\x82\xf1",11,164); // ごはん
    if(here) teach("\x82\xcd\x82\xc8",17,165); // はな
}


// The return script reads this same slot again after the inventory closes.
void DiscardNewSouvenir(gameplay::RoomInventory& bag,int slot,unsigned before) {
    auto wait=[&](auto ready) {
        for(int i=0;i<180 && !ready();++i) bag.Step(0);
        Check(ready(),"The gift menu did not reach the requested state");
    };
    auto key=[&](unsigned button) { bag.Step(button); bag.Step(0); };
    constexpr unsigned circle=0x2000,down=0x40,right=0x20,cross=0x4000;
    bag.Open(slot,0);
    wait([&]{return bag.list_ready();});
    Check(bag.selected_item() && bag.selected_item()->slot==slot && bag.action_count()==5 &&
          before && bag.count()==before,"Wrong souvenir in the home bag");
    const auto gift=*bag.selected_item();
    key(circle);
    wait([&]{return bag.actions_ready();});
    for(int i=0;i<3;++i) key(down);
    Check(bag.action_cursor()==3,"Missing discard action at home");
    key(circle);
    wait([&]{return bag.active_discard_choice()==0;});
    key(right);
    Check(bag.active_discard_choice()==1,"Cannot decline the discard question");
    key(circle);
    wait([&]{return bag.actions_ready();});
    Check(!bag.requested_action() && bag.action_cursor()==3 && bag.selected_item() &&
          bag.selected_item()->slot==slot && bag.selected_item()->fields==gift.fields,
          "Declining discard changed the delivered item");
    key(circle);
    wait([&]{return bag.active_discard_choice()==0;});
    key(circle);
    wait([&]{return bag.requested_action()==16;});
    const auto* pending=bag.action_item();
    Check(pending && pending->slot==slot && pending->id==gift.id && pending->fields==gift.fields &&
          pending->name==gift.name && pending->description==gift.description && !bag.PlacementWord(slot,6),
          "Wrong pending discard or item removed before confirmation");
    gameplay::RoomSceneModels models;
    gameplay::RoomCalendarItems calendar;
    std::string error;
    if(!models.StoreGift(calendar,bag,slot,error)) throw std::runtime_error(error);
    bag.CompleteAction();
    Check(bag.list_ready() && !bag.requested_action() && !bag.slot_item(slot) &&
          bag.count()+1==before,"Discard did not free the selected slot");
    key(cross);
    Check(bag.closed(),"Gift menu remained open after discard");
    if(before==gameplay::RoomInventory::slot_count)
        std::cout<<"Souvenir discard slot "<<slot<<" item "<<gift.id<<" declined 1 action 16 kept "<<bag.count()<<std::endl;
}

enum class GiftSetup { usual, full, repeat_place, last_slot, discard };

struct OutingGiftCase {
    unsigned draw,answer;
    bool prepared=true,linked=false;
    GiftSetup setup=GiftSetup::usual;
    unsigned first_lessons=0;
};

constexpr OutingGiftCase outing_gift_cases[]{
    {0,1},{34,2},                // the unrestricted word editor
    {35,1,true,true},{69,2,true,true}, // the location's relation group
    {35,2},{69,1},               // no group, use the location itself
    {70,1},{99,2},
    {0,1,false},                 // no suitable word, cancel the proposed lesson
    {70,1,true,false,GiftSetup::full},
    {0,2,true,false,GiftSetup::repeat_place},
    {70,1,true,false,GiftSetup::last_slot},
    {70,2,true,false,GiftSetup::discard},
    {70,1,false,false,GiftSetup::usual,1},{70,2,false,false,GiftSetup::usual,1},
    {70,1,false,false,GiftSetup::usual,2},{70,2,false,false,GiftSetup::usual,2},
};

// At the roof the two souvenir groups can both lack a matching word.
// Complete the two editors together, or cancel the second and resume
// with just the first word on a later controlled contact.
void TeachSouvenirWords(gameplay::RoomTalkState& talk,const recovered::PackageView& font,
                        gameplay::RoomInventory& bag,unsigned initial,
                        delivery_program::ObservedProgram& delivered) {
    auto& words=talk.vocabulary();
    const std::string place="\x82\xdc\x82\xbf",person="\x82\xcd\x82\xc8";
    const auto* old=bag.slot_item(0);
    Check((initial==1 || initial==2) && old && bag.count()==1 && !bag.slot_item(1) &&
          words.FirstOutingMatch(0x16f1)<0 && words.FirstOutingMatch(0x1733)<0,
          "Expected an untouched roof vocabulary and opening gift");
    const auto before=*old;
    const auto serial=talk.learned_word_serial();
    const auto check_words=[&](unsigned total) {
        Check(words.FirstOutingMatch(0x16f1)==163 && words.FirstOutingMatch(0x1733)==(total==2?164:-1) &&
              words.FieldText(163,1)==place && words.FieldText(163,2)==place &&
              words.FieldInt(163,7)==64 && words.FieldInt(163,8)==32 && !words.HasField(165,1) &&
              (total==1 ? !words.HasField(164,1) : words.FieldText(164,1)==person && words.FieldText(164,2)==person),
              "Wrong souvenir vocabulary or duplicate registration");
    };
    for(unsigned previous=0;previous<2;previous+=initial) {
        const auto total=previous?2u:initial;
        const auto trace=talk_sweep::Track(talk,true);
        unsigned returned=0,editors=0,prompt=0,bridge=0,last=0;
        talk.BindOutingGiftReturn([&](bool handled) {
            Check(handled,"Unclaimed souvenir lesson");
            ++returned;
        });
        Check(talk.BeginOutingGift(bag),"Could not start the souvenir lesson");
        std::vector<unsigned> questions;
        unsigned buttons=0;
        bool answered=false;
        for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
            if(talk.random_requested()) talk.SupplyRandom(0);
            if(talk.word_entry_requested()) {
                const auto ordinal=previous+(++editors);
                Check(ordinal<=2 && editors==prompt,"Editor opened without a matching prompt");
                const std::string word=ordinal==1?place:total==2?person:"";
                talk.FinishWordEntry(word,word);
            }
            if(!talk.answer_visible()) answered=false;
            if(!buttons && !answered && talk.answer_interactive()) {
                questions.push_back(unsigned(talk.answer_options().size()));
                Check(talk.answer_cursor()==0,"Unexpected souvenir lesson answer");
                buttons=0x2000;
                answered=true;
            } else buttons=0;
            talk.Step(buttons,true,true,&font,false,{},nullptr,true);
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            Check(!talk.ordinary_frontier() && !talk.outing_scene_request() && !talk.inventory_requested(),
                  "A lesson must finish before the souvenir transfer");
            if(talk.message_pc() && last!=talk.message_pc()) {
                last=talk.message_pc();
                if(last==0x9389) ++prompt;
                if(last==0x122b5) {
                    Check(!previous && editors==1 && !bridge,"Wrong prompt between the two lessons");
                    check_words(1);
                    ++bridge;
                }
            }
        }
        talk.BindOutingGiftReturn({});
        const auto* kept=bag.slot_item(0);
        const std::vector<unsigned> menus=previous?std::vector<unsigned>{3,8,5,3,5}:
            initial==1?std::vector<unsigned>{3,2,5,3}:std::vector<unsigned>{3,2,5,3,8,5,3,5};
        Check(talk.finished() && talk.ordinary_source_return() && returned==1 && questions==menus &&
              last==0x7d5fa && editors==2-previous && prompt==editors && bridge==1-previous &&
              talk.contact_location().scene==12 && talk.learned_word_serial()==serial+total &&
              kept && before.id==kept->id && before.fields==kept->fields && before.name==kept->name &&
              before.description==kept->description && bag.count()==1 && !bag.slot_item(1),
              "Incomplete souvenir lesson or early transfer");
        delivery_program::RecordProgram(delivered,*trace);
        check_words(total);
        words.RestoreSaveTables(words.DictionarySaveTable(),words.QuestionSaveTable());
        check_words(total);
        std::cout<<"Souvenir lesson first "<<initial<<" previous "<<previous<<" editors "<<editors
                 <<" prompts "<<prompt<<" bridge "<<bridge<<" choices "<<questions.size()
                 <<" words "<<total<<" restored 1 scene 12 services "<<talk_sweep::DispatchIds(trace->services)<<std::endl;
    }
}

void CheckOutingGift(gameplay::RoomTalkState& talk,const recovered::PackageView& font,
                     const std::filesystem::path& game,OutingGiftCase route,
                     delivery_program::ObservedProgram& delivered,unsigned actor=0) {
    const auto& expected=deliveries.at(actor);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"Outing transfer");
    auto inventory=std::make_unique<gameplay::RoomInventory>();
    std::string error;
    if(!inventory->Load(game,error)) throw std::runtime_error(error);
    Check(inventory->AwardGift(0,0,"Toro",2026,1,1)==0,"Expected opening inventory slot");
    constexpr int capacity=gameplay::RoomInventory::slot_count;
    const bool full=route.setup==GiftSetup::full;
    const bool last_slot=route.setup==GiftSetup::last_slot;
    const bool repeat_place=route.setup==GiftSetup::repeat_place;
    const bool discard=route.setup==GiftSetup::discard;
    const int occupied=full ? capacity : (last_slot || discard) ? capacity-1 : 1;
    std::vector<gameplay::RoomInventoryItem> originals;
    for(int i=0;i<occupied;++i) {
        if(i) inventory->StoreOutingGift(i,18,0,0x0260101,"Existing","Kept");
        const auto* old=inventory->slot_item(i);
        Check(old && old->slot==i,"Missing original gift");
        originals.push_back(*old);
    }
    if(!full) Check(!inventory->slot_item(occupied),"Expected a vacant delivery slot");
    const auto source=talk.outing_descriptor()->word;
    if(route.linked) {
        Check(source==163,"Expected the learned location");
        PrepareOutingGift(talk,font,true,true);
    }
    if(route.first_lessons) TeachSouvenirWords(talk,font,*inventory,route.first_lessons,delivered);
    const auto expected_item=route.first_lessons && route.answer==2 ? 115 :
        int(expected.first_eligible.at(route.answer-1));
    const auto serial=talk.learned_word_serial();
    unsigned returns=0;
    // Exclude the setup lessons and the trip to the destination.
    const auto visits=talk_sweep::Track(talk,true);
    talk.BindOutingGiftReturn([&](bool handled){if(handled) ++returns;});
    Check(talk.BeginOutingGift(*inventory) && !talk.BeginOutingGift(*inventory),"Missing gift owner");
    unsigned last=0,editors=0,answers=0,buttons=0,scenes=0,inventory_visits=0,gift_choices=0,preludes=0;
    std::vector<unsigned> commands,seen,selections,host;
    bool answered=false;
    for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
        if(auto n=talk.random_requested()) {
            const bool select=*n==100 && !preludes;
            if(select) ++preludes;
            talk.SupplyRandom(select?route.draw:0);
        }
        if(talk.word_entry_requested()) {
            ++editors;
            if(repeat_place) {
                Check(!actor && source==163 && editors==1,"Missing place for the repeated answer");
                const auto& words=talk.vocabulary();
                const std::string name(words.FieldText(source,1)),reading(words.FieldText(source,2));
                Check(name=="\x82\xdc\x82\xbf" && name==reading,"Missing edited location name");
                talk.FinishWordEntry(name,reading);
            } else talk.FinishWordEntry("","");
        }
        if(!talk.answer_visible()) answered=false;
        if(!buttons && !answered && talk.answer_interactive()) {
            if(last==expected.prompt && talk.answer_cursor()+1<route.answer) buttons=0x40;
            else {
                if(last==expected.prompt) {
                    Check(talk.answer_options().size()==2,"Missing choice between outing presents");
                    ++gift_choices;
                }
                ++answers;
                buttons=0x2000;
                answered=true;
            }
        } else buttons=0;
        talk.Step(buttons,true,true,&font,false,{},actor?&rng:nullptr,true);
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Gift frontier "+std::to_string(*pc));
        if(talk.message_pc() && last!=talk.message_pc()) {
            last=talk.message_pc();
            seen.push_back(last);
            if(last==0x121ec && repeat_place) {
                const auto& title=talk.vocabulary().FieldText(source,1);
                const auto first=talk.text().find(title);
                Check(!title.empty() && first!=std::string::npos &&
                      talk.text().find(title,first+title.size())!=std::string::npos,
                      "The player and companion did not refer to the same place");
            }
            const auto& panels=expected.panels;
            if(auto line=std::find(panels.begin(),panels.end(),last);line!=panels.end()) {
                const bool guest=(line-panels.begin())%2==0;
                Check(talk.secondary_speaker()==guest && talk.message_style()==unsigned(guest),
                      "Wrong speaker owner or style");
                Check(talk.cols()==8 && talk.rows()==4,"Expected the eight-column delivery layout");
            }
            if(!actor && last==0x11f89)
                Check(talk.secondary_speaker() && talk.message_style()==1,"Wrong visitor question");
            if(last==expected.home) Check(!talk.secondary_speaker() && !talk.message_style(),"Wrong primary speech record");
            if(last==expected.home)
                Check(talk.cols()==9 && talk.rows()==4,"Home balloon kept the delivery layout");
        }
        for(const auto record:talk.TakeScheduledActorSelections()) selections.push_back(record);
        for(unsigned record=0;record<2;++record) if(auto cmd=talk.TakeScheduledActorCommand(record))
            (record ? commands : host).push_back(*cmd);
        if(auto selector=talk.outing_scene_request()) {
            Check(*selector==0 && scenes==0,"Gift should only return home once");
            ++scenes;
            if(actor) {
                Check(!talk.FinishOutingScene(expected.scene) && talk.FinishOutingScene(*selector) &&
                      !talk.FinishOutingScene(*selector),"Wrong scene completion");
            } else CheckOutingSceneWait(talk,*selector,font);
        }
        if(talk.outing_inventory_restore_requested()) Check(talk.FinishOutingInventoryRestore(),"Restore");
        if(auto slot=talk.inventory_requested()) {
            Check(!full && *slot==occupied && inventory_visits==0,"Opened the wrong received gift");
            ++inventory_visits;
            const auto* received=inventory->slot_item(*slot);
            Check(received && received->id==expected_item &&
                  !received->name.empty() && !received->description.empty(),"Wrong received souvenir");
            if(discard) {
                Check(!talk.contact_location().scene,"Discard must run after the return home");
                DiscardNewSouvenir(*inventory,*slot,capacity);
            }
            talk.FinishInventory(!inventory->slot_item(*slot));
        }
    }
    const auto count=[&](unsigned site) { return std::count(seen.begin(),seen.end(),site); };
    const auto item=inventory->slot_item(full?1:occupied);
    for(const auto& old:originals) {
        const auto* kept=inventory->slot_item(old.slot);
        Check(kept && kept->slot==old.slot && kept->id==old.id && kept->fields==old.fields &&
              kept->name==old.name && kept->description==old.description,"Overwrote an existing item");
    }
    for(int i=occupied+1;i<capacity;++i) Check(!inventory->slot_item(i),"Delivered an extra gift");
    if(repeat_place) {
        const auto& words=talk.vocabulary();
        Check(count(0x121e3)==1 && count(0x121ec)==1 && count(0x12210)==1 &&
              !words.HasField(163,10) && !words.HasField(165,1) && talk.learned_word_serial()==serial,
              "Repeating a place created a link or allocated another word");
    }
    // Each story has different text for a refusal before the visit and a warning after it.
    constexpr unsigned refused[]{0x1235e,0x12d91,0x1296a,0x133d0,0x12edc};
    constexpr unsigned warnings[][4]{
        {0x1238a,0x1239a,0x123d7,0x12405},{0x12dcd,0x12ddd,0x12e18,0x12e46},
        {0x129a9,0x129b9,0x129f4,0x12a22},{0x1340c,0x1341c,0x13457,0x13485},
        {0x12f1e,0x12f2e,0x12f6a,0x12f98}
    };
    Check(count(refused[actor])==int(full),"Unexpected pre-visit capacity message");
    for(unsigned line:warnings[actor]) Check(count(line)==int(last_slot),"Incorrect last-slot warning");
    constexpr unsigned removed[]{0x11eca,0x128d9,0x124bc,0x12efc,0x12a20};
    // The common farewell still runs after the gift owner returns.
    constexpr unsigned goodbye[]{0x7d5fa,0x5beec,0x9695,0xa60c,0x95a4};
    Check(count(removed[actor])==int(discard),"Wrong reply after closing the bag");
    if(discard) {
        Check(!item && answers==2 && seen.size()>=2 && seen.back()==goodbye[actor] &&
              seen[seen.size()-2]==removed[actor],"Missing discard reaction or farewell");
    } else if(last_slot) {
        Check(answers==3 && seen.size()>=5 && seen.back()==goodbye[actor] &&
              std::equal(seen.end()-5,seen.end()-1,warnings[actor]),"Missing warning or farewell");
    }
    if(full || last_slot)
        std::cout<<"Gift capacity actor "<<actor<<" retained "<<originals.size()
                 <<" received "<<(inventory_visits?occupied:-1)<<" home "<<scenes
                 <<" refused "<<count(refused[actor])<<" warning "<<count(warnings[actor][3])<<std::endl;
    if(route.first_lessons) {
        const auto label=talk.vocabulary().FieldText(162+route.answer,1);
        Check(item && !label.empty() && item->description.find(label)!=std::string::npos &&
              (route.answer!=1 || item->name.find(label)!=std::string::npos) &&
              !editors && answers==2 && talk.learned_word_serial()==serial,
              "Souvenir lost the newly learned place or person");
        std::cout<<"Souvenir follow-up first "<<route.first_lessons<<" answer "<<route.answer
                 <<" item "<<item->id<<" word "<<162+route.answer<<" editors 0 returns "<<returns
                 <<" services "<<talk_sweep::DispatchIds(visits->services)<<std::endl;
    } else std::cout<<(discard?"Discard gift draw ":repeat_place?"Repeated place gift draw ":
                last_slot?"Last slot gift draw ":"Gift draw ")
             <<route.draw<<" answer "<<route.answer<<" editors "<<editors
             <<" choices "<<answers<<" linked "<<count(0x12129)<<" returns "<<returns<<" item "
             <<(item?item->id:-1)<<" services "<<talk_sweep::DispatchIds(visits->services)<<std::endl;
    Check(talk.finished() && talk.ordinary_source_return() && returns==1,"Outing gift did not return");
    Check(!visits->program.empty() && visits->program.front().site==expected.entry,
          "Wrong outing gift script entry");
    delivery_program::RecordProgram(delivered,*visits);
    if((!route.prepared && !route.first_lessons) || full) {
        Check(commands.empty() && !gift_choices && !scenes && !inventory_visits &&
              talk.contact_location().scene==expected.scene,"Unexpected gift with no word or no vacancy");
        if(!route.prepared) Check(!item && editors==1,"Missing or uncancelled offer to learn a word");
        return;
    }
    if(actor) {
        const auto delta=route.answer-1;
        Check(scenes==1 && gift_choices==1 && inventory_visits==1 &&
              (discard || (item && item->id==int(expected.first_eligible.at(delta)))) &&
              count(expected.home)==1 &&
              selections==std::vector<unsigned>{1,0,1,0,1,0} &&
              commands==std::vector<unsigned>{212+expected.scene,232+expected.scene,39,41,255,256,
                                             257+delta,259+delta,253+delta} &&
              std::count(host.begin(),host.end(),87)==1 && talk.contact_location().scene==0,
              "Incomplete actor gift");
        for(auto line:expected.panels) Check(count(line)==1,"Missing speaker change");
        return;
    }
    if(route.draw<35) Check(count(0x11e53)==1 && editors==1,"Missing word question");
    else if(route.linked) Check(count(0x12129)==2 && count(0x12162)==1 && !editors,
                                "Missing linked location words");
    else Check(count(0x1219d)==1 && !count(0x12129),"Missing location follow-up");
    for(unsigned msg:{0x11f10,0x11f36,0x11f5c,0x11f89,0x11fe2,0x12055,0x1209e,0x11e85})
        Check(count(msg)==1,"Missing a change of speaker or balloon layout");
    const unsigned delta=route.answer-1;
    Check(scenes==1 && inventory_visits==1 && gift_choices==1 && count(0x11e85)==1 &&
          count(0x11ea3)==int(!discard) && talk.contact_location().scene==0 &&
          selections==std::vector<unsigned>{1,0,1,0,1,0} &&
          std::count(host.begin(),host.end(),87)==1 &&
          commands==std::vector<unsigned>{224,244,39,41,255,256,257+delta,259+delta,253+delta} &&
          (discard || (item && item->id==expected_item)),
          "Incorrect gift, actor commands or transfer");
}

void CheckNamedDelivery(const std::filesystem::path& dir,const recovered::PackageView& font,unsigned actor) {
    Check(actor>=1 && actor<deliveries.size(),"Invalid actor");
    const auto& expected=deliveries[actor];
    const auto game=dir.parent_path();
    gameplay::AcceptedProfile profile{};
    profile.actor=actor;
    profile.adopted_at={0,0,0,12,19,11,2026};
    profile.nickname.Assign("Pokepi");
    profile.player.Assign("Nana");
    delivery_program::ObservedProgram delivered;
    constexpr OutingGiftCase routes[]{
        {0,1},{0,2},{35,1},{35,2},{70,1},{70,2},
        {70,1,true,false,GiftSetup::full},{70,1,true,false,GiftSetup::last_slot},
        {70,2,true,false,GiftSetup::discard}
    };
    for(const auto route:routes) {
        gameplay::RoomTalkState talk;
        std::string error;
        if(!talk.Load(dir,profile,error)) throw std::runtime_error(error);
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(168,1,"First destination gift");
        talk.vocabulary().StartActorScript(rng.NextC3234(),&rng);
        talk.EnterWithoutIntroduction();
        talk.SetRoomDay(1);
        talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,12,0})));
        for(unsigned i:{0u,1u}) {
            std::vector<unsigned> messages,answers;
            const std::string word=i?"\x82\xdc":"\x82\xc8";
            Check(talk.BeginTeaching(),"Prepare a gift word");
            FinishTeaching(talk,font,word,word,{i?expected.next_category:expected.first_category},messages,answers);
            Check(talk.finished() && talk.ordinary_source_return() && talk.learned_word_row()==163+i,
                  "Missing dictionary entry before trip");
        }
        constexpr unsigned period=2;
        talk.SetOutingEnvironment(false,true,period,1);
        Check(talk.BeginNamedOuting(period,false,rng),"Missing first destination");
        bool accepted=false,arrived=false;
        for(unsigned tick=0;tick<8000 && !talk.finished();++tick) {
            unsigned next=0;
            if(!accepted && talk.answer_interactive()) {
                Check(talk.answer_options().size()==2,"Wrong first outing menu");
                next=0x2000;
                accepted=true;
            }
            Check(!talk.random_requested(),"Destination label draw consumed a display update");
            talk.Step(next,true,true,&font,false,{},&rng);
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto selector=talk.outing_scene_request()) {
                const auto& d=talk.outing_descriptor();
                Check(d && d->kind==*selector && talk.outing_labels()[0]==d->title,
                      "Gift trip lost its destination title");
                Check(!arrived && *selector==expected.scene && talk.FinishOutingScene(*selector),"Wrong first trip");
                arrived=true;
            }
        }
        Check(accepted && arrived && talk.finished() && talk.ordinary_source_return() &&
              talk.contact_location().scene==expected.scene,"No handoff at first destination");
        std::cout<<"Actor "<<actor<<" scene "<<expected.scene<<" draw "<<route.draw<<" answer "<<route.answer<<std::endl;
        CheckOutingGift(talk,font,game,route,delivered,actor);
    }
    delivery_program::roster_sweep::WriteCommands(delivered,actor,delivery_program::roster_sweep::Profile::outing_gifts);
}
