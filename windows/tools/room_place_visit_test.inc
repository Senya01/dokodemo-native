// A school visit can lead to a word game before a souvenir. A full
// bag keeps the companion at school after the game in all five scripts.
static void WordGameAtSchool(const gameplay::RoomTalkState& source,const gameplay::ColdRoomActor& current,
                             const recovered::PackageView& font,unsigned actor,const std::filesystem::path& data) {
    struct Lines {unsigned open,word,index,close,refusal,farewell;};
    constexpr Lines scripts[]{
        {0x12100,0x12129,0x12133,0x12162,0x1235e,0x7d5fa},
        {0x12b04,0x12b36,0x12b40,0x12b70,0x12d91,0x5beec},
        {0x126d9,0x12702,0x1270c,0x12756,0x1296a,0x9695},
        {0x13130,0x13159,0x13163,0x13194,0x133d0,0xa60c},
        {0x12c3d,0x12c66,0x12c70,0x12cbc,0x12edc,0x95a4},
    };
    const auto& lines=scripts[actor];
    // The unrestricted editor accepts existing spellings. Repeating the
    // location and naming another word take different paths.
    constexpr unsigned repeat[][3]={{0x121e3,0x121ec,0x12210},{0x12bdf,0x12c0d,0x12c28},
        {0x127da,0x127e3,0x12807},{0x1321a,0x1322b,0x13260},{0x12d43,0x12d4a,0x12d6e}};
    constexpr unsigned paired[]{0x44e6,0x4527,0x44f7,0x4406,0x43c3};
    struct Round {unsigned path,entry;};
    for(const auto [path,entry]:{Round{35,0},Round{69,0},Round{0,163},Round{34,164},Round{1,166}}) {
        auto copy=std::make_unique<gameplay::RoomTalkState>(source);
        auto& talk=*copy;
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(168,1,"Local association");
        const auto& words=talk.vocabulary();
        Check(talk.destination_word()==163 && talk.contact_location().scene==9 && words.HasField(163,10) &&
              words.HasField(165,10) && !words.HasField(164,10) && !words.HasField(166,10),
              "Wrong school vocabulary");
        const auto group=words.FieldInt(163,10);
        auto body=std::make_unique<gameplay::ColdRoomActor>(current);
        std::vector<unsigned> candidates{165};
        for(unsigned i=4; !entry && i<=(path==69?17u:5u);++i) {
            const unsigned row=163+i;
            capacity_test::Lesson(talk,*body,font,i,row,false,17);
            Check(words.HasField(row,10) && words.FieldInt(row,10)==group,"Missing new association");
            candidates.push_back(row);
        }
        const auto serial=talk.learned_word_serial();
        auto bag=std::make_unique<gameplay::RoomInventory>();
        std::string reason;
        if(!bag->Load(data,reason)) throw std::runtime_error(reason);
        Check(bag->AwardGift(0,0,"Toro",2026,1,1)==0,"Expected opening inventory slot");
        constexpr int limit=gameplay::RoomInventory::slot_count;
        for(int i=1;i<limit;++i) bag->StoreOutingGift(i,18,0,0x0260101,"Existing","Kept");
        const auto play=[&](unsigned draw,unsigned input,const std::vector<unsigned>& answers) {
            const bool self=input==163;
            const auto completed=input ? (self ? repeat[actor][2] : paired[actor]) : lines.close;
            unsigned returned=0;
            talk.BindOutingGiftReturn([&](bool handled){if(handled) ++returned;});
            Check(talk.BeginOutingGift(*bag),"Cannot start the school visit");
            unsigned last=0,editors=0,offers=0;
            bool drawn=false,refused=false,answered=false;
            // In these two Inu replays, choose the last linked word first.
            // Drawing school next must end the list after 165 or, if 166
            // was linked in the editor, retry and announce 165 after 166.
            const bool school_second=actor==3 && !input && (entry==163 || entry==166);
            unsigned lookups=0;
            std::vector<unsigned> spoken;
            for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
                if(auto bound=talk.random_requested()) {
                    const bool select=!drawn && *bound==100;
                    drawn|=select;
                    unsigned pick=select?draw:0;
                    if(school_second) {
                        const auto pause=talk_sweep::Observe(talk);
                        if(pause.resume==0x12e4) {
                            constexpr unsigned callers[]{0x13dd8,0x13e72,0x13e91};
                            Check(pause.kind==talk_sweep::Kind::lookup && lookups<3 &&
                                  pause.caller==callers[lookups] && *bound+lookups==answers.size()+1,
                                  "Wrong Inu school lookup or candidate count");
                            if(!lookups) pick=*bound-1;
                            ++lookups;
                        }
                    }
                    talk.SupplyRandom(pick);
                }
                if(talk.word_entry_requested()) {
                    Check(input && offers==1 && editors==0,"Unexpected school word editor");
                    ++editors;
                    talk.FinishWordEntry(std::string(words.FieldText(input,1)),std::string(words.FieldText(input,2)));
                }
                Check(!talk.inventory_requested() &&
                      !talk.outing_scene_request(),"Unexpected screen during the school word game");
                unsigned key=0;
                if(input && !editors && talk.answer_interactive()) {
                    constexpr unsigned offer[]{0x8f33,0x8f7e,0x8f7b,0x8f1d,0x8ea6};
                    Check(offers==0 && talk_sweep::Observe(talk).resume==offer[actor] &&
                          talk.answer_options().size()==3 && !talk.answer_cursor(),"Missing school word request");
                    ++offers;
                    key=0x2000;
                } else if(talk.answer_interactive() && !answered) {
                    // Both replies to the full-bag message lead to the same exit.
                    const unsigned index=draw==69;
                    Check(talk_sweep::Observe(talk).resume==lines.refusal-6 && talk.answer_options().size()==2 &&
                          !spoken.empty() && spoken.back()==completed,"Missing full-bag answer");
                    key=talk.answer_cursor()==index?0x2000:0x40;
                    answered=key==0x2000;
                }
                talk.Step(key,true,true,&font,false,{},actor?&rng:nullptr,true);
                if(key) talk.Step(0,true,true,&font,false,{},actor?&rng:nullptr,true);
                if(!talk.error().empty()) throw std::runtime_error(talk.error());
                if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Word game frontier "+std::to_string(*pc));
                if(!talk.message_pc() || last==talk.message_pc()) continue;
                last=talk.message_pc();
                if(last==lines.refusal) {
                    Check(!refused && !spoken.empty() && spoken.back()==completed,"Premature school refusal");
                    refused=true;
                }
                if(input) {
                    if(last==paired[actor] || std::find(std::begin(repeat[actor]),std::end(repeat[actor]),last)
                            !=std::end(repeat[actor])) {
                        const auto& text=talk.text();
                        if(last==paired[actor])
                            Check(text.find(words.FieldText(163,1))!=std::string::npos &&
                                  text.find(words.FieldText(input,1))!=std::string::npos,"Missing school or answer");
                        // Robo repeats the school on the first line. The other
                        // companions do so on their second line.
                        if(last==repeat[actor][actor==1 ? 0 : 1]) {
                            const auto name=words.FieldText(163,1);
                            const auto at=text.find(name);
                            Check(at!=std::string::npos && text.find(name,at+name.size())!=std::string::npos,
                                  "Missing repeated school");
                        }
                        spoken.push_back(last);
                    }
                    continue;
                }
                if(last!=lines.open && last!=lines.word && last!=lines.index && last!=lines.close) continue;
                if(last!=lines.index) {
                    const auto row=last==lines.word?answers.at(spoken.size()/2):163u;
                    const auto spelling=words.FieldText(row,1);
                    Check(!spelling.empty() && talk.text().find(spelling)!=std::string::npos,"Wrong school association");
                }
                spoken.push_back(last);
            }
            Check(drawn && answered && refused && last==lines.farewell && returned==1 &&
                  talk.finished() && talk.ordinary_source_return() && talk.contact_location().scene==9 &&
                  talk.destination_word()==163 && talk.learned_word_serial()==serial && bag->count()==limit,
                  "Incomplete school word game");
            talk.BindOutingGiftReturn({});
            Check(editors==unsigned(input!=0),"Incorrect number of school word entries");
            if(school_second) Check(lookups==answers.size()+1,"Missing Inu school lookup");
            return spoken;
        };
        auto spoken=play(path,entry,candidates);
        if(entry) {
            const bool self=entry==163;
            const auto expected=self?std::vector<unsigned>(std::begin(repeat[actor]),std::end(repeat[actor])):
                                     std::vector<unsigned>{paired[actor]};
            Check(spoken==expected,"Incorrect answer in the school editor");
            const auto saved=words.WithSaveTables(words.DictionarySaveTable(),words.QuestionSaveTable());
            for(const auto* table:{&words,&saved}) {
                for(unsigned row:{163u,164u,165u,166u}) {
                    const bool linked=row==163 || row==165 || row==entry;
                    Check(table->HasField(row,10)==linked && (!linked || table->FieldInt(row,10)==group),
                          "School editor changed the wrong word group");
                }
                Check(!table->HasField(167,1),"School editor created a duplicate");
            }
            std::cout<<"School answer actor "<<actor<<" draw "<<path<<" place 163 word "<<entry
                     <<" paired "<<!self<<" messages "<<spoken.size()<<" restores 1 scene 9 returns 1"<<std::endl;
            if(entry==164 || (actor==3 && entry==166)) candidates.insert(candidates.begin(),entry);
            else if(entry==166) candidates.push_back(entry);
            // Load the exported tables and use the new links in the next round.
            talk.vocabulary()=saved;
            spoken=play(35,0,candidates);
        }
        // The script announces at most eleven entries even when more
        // words share the location's relation group.
        const unsigned count=entry?unsigned(candidates.size()):path==35?3u:11u;
        std::vector<unsigned> expected{lines.open};
        for(unsigned i=0;i<count;++i) expected.insert(expected.end(),{lines.word,lines.index});
        expected.push_back(lines.close);
        Check(spoken==expected,"Incorrect order in the association game");
        std::cout<<(entry?"School replay actor ":"School game actor ")<<actor<<" draw "<<path<<" place 163 linked "<<candidates.size()
                 <<" spoken "<<count<<" labels "<<count<<" scene 9 returns 1"<<std::endl;
    }
}

// Start the two catalog entries with the normal first-day dictionary.
// A school or employer can trigger an immediate outing, even when it was
// not available from the menu at the start of the day.
template<typename Initialize>
void CheckPlaceVisits(const recovered::PackageView& font,unsigned species,const Initialize& initialize,
                      const std::filesystem::path& data) {
    constexpr unsigned roots[]{0x11b96,0x1258d,0x12169,0x12ba0,0x126dc};
    for(unsigned branch=0;branch<5;++branch) {
        const auto root=roots[species]+(branch?0xa3:0);
        const bool trip=branch<2;
        const unsigned descriptor=branch?19:50, destination=branch?4:9;
        const std::string spelling="\x82\xc9\x82\xcc";
        gameplay::RoomTalkState talk;
        gameplay::ColdRoomActor body;
        initialize(talk,body,2,12);
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(168,1,"Visit after a calendar lesson");
        talk.SetOutingEnvironment(false,false,2,0);
        Check(talk.BeginOrdinaryTopic(root),"Missing place conversation");
        OutboundChecks outbound{species};
        CheckArrival speech{arrival_sites[species]};
        unsigned editors=0,answers=0,signs=0;
        bool answered=false,held=false,arrived=false;
        for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(talk.random_requested()) talk.SupplyRandom(0);
            if(arrived) speech.Observe(talk,false);
            if(talk.word_entry_requested()) {
                Check(!editors++ && branch!=3,"Unexpected second place editor");
                talk.FinishWordEntry(spelling,spelling);
            }
            unsigned keys=0;
            if(!talk.answer_visible()) answered=false;
            if(talk.answer_interactive() && !answered && !held) {
                unsigned option=branch && answers==1 ? branch:1;
                Check(option<=talk.answer_options().size(),"Unexpected work question");
                if(talk.answer_cursor()+1!=option) keys=0x40;
                else {
                    ++answers;
                    answered=true;
                    keys=0x2000;
                }
            }
            talk.Step(keys,true,body.command_ready(),&font,false,{},&rng);
            held=keys!=0;
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Place frontier "+std::to_string(*pc));
            outbound.Observe(talk,tick);
            if(auto cmd=talk.actor_command()) Check(body.Request(*cmd),"Unsupported motion in place conversation");
            body.SetMood(talk.mood());
            if(auto scene=talk.outing_scene_request()) {
                Check(trip && !arrived && *scene==destination && talk.visiting_place(),"Wrong calendar scene request");
                const auto& d=talk.outing_descriptor().value();
                Check(d.word==163 && d.destination==descriptor && d.title==spelling &&
                      d.written==spelling && d.description.find("Nana")!=std::string::npos,
                      "Place lost its word or player");
                signs=CheckTravelLabels(talk,*scene);
                Check(talk.FinishOutingScene(*scene),"Could not receive the new place");
                arrived=true;
            }
        }
        outbound.Complete(trip);
        Check(arrived==trip && talk.finished() && talk.ordinary_source_return() && !talk.visiting_place() &&
              talk.contact_location().scene==(trip?destination:0),"The calendar topic did not return");
        const auto& words=talk.vocabulary();
        constexpr int subtypes[]{0x25000,0x23000,0x20006,0,0x20020};
        if(branch==3) Check(!editors && !words.HasField(163,1),"Work at home created a place");
        else Check(editors==1 && words.FieldText(163,1)==spelling && words.FieldText(163,2)==spelling &&
                   words.FieldInt(163,7)==64 && words.FieldInt(163,8)==subtypes[branch] &&
                   bool(words.FieldInt(163,11)&4)==arrived,"Place lesson changed its location flags");
        if(arrived) {
            speech.Complete(false);
            Check(talk.contact_location().descriptor_id==descriptor && talk.outing_return_deadline(),
                  "Missing active place or deadline");
            const auto label=talk.outing_descriptor()->label;
            DriveTravelMenu(talk,body,font,rng,2,species,{});
            // The first extra word comes from a home lesson. Both spellings
            // differ from their readings so the reading question can use them.
            capacity_test::Lesson(talk,body,font,1,164,false,17);
            const auto option="\x16Nana\x16\x82\xcc"+label;
            unsigned repeat=0;
            // Each unchosen mix of descriptors ends with the normal cancel row.
            // Only a player-specific option can lead to this exact record.
            for(unsigned attempt=0;!repeat && attempt<64;++attempt)
                repeat=DriveTravelMenu(talk,body,font,rng,2,species,{{option,destination}});
            Check(repeat==destination,"Player-specific destination never appeared");
            const auto& d=talk.outing_descriptor().value();
            Check(d.destination==descriptor && d.word==163 && d.title==spelling &&
                  d.label==label && d.description.find("Nana")!=std::string::npos &&
                  d.description.find("$_YOU")==std::string::npos,
                  "Personal place lost its name or player on the second visit");
            const auto row=d.word;
            capacity_test::Lesson(talk,body,font,2,165,false,17);
            Check(!words.HasField(164,10) && words.HasField(163,10) && words.HasField(165,10) &&
                  words.FieldInt(165,10)==words.FieldInt(163,10),"Lesson lost its place association");
            // The same trip has one word learned at home, one accepted
            // link and one declined link. Declining must keep the new
            // word in the notebook without assigning a place to it.
            constexpr unsigned prompt[]{0x449d,0x44d5,0x44ae,0x43bb,0x436d};
            constexpr unsigned negative[]{0x451c,0x4555,0x4528,0x4437,0x43f6};
            const auto group=words.FieldInt(163,10);
            const auto serial=talk.learned_word_serial();
            const Answers decline{16,0,0,1};
            TopicProbe exchange;
            const auto asked=capacity_test::Lesson(talk,body,font,3,166,false,17,&decline,{},{},&exchange);
            Check(asked==decline.size() && exchange.options.size()==asked && exchange.options.back().size()==2 &&
                  exchange.messages.count(negative[species]) && talk.learned_word_serial()==serial+1 &&
                  !words.HasField(166,10) && !words.HasField(164,10) &&
                  words.FieldInt(163,10)==group && words.FieldInt(165,10)==group &&
                  talk.destination_word()==row && talk.contact_location().scene==destination,
                  "Declining the location changed another link, the current place or the lesson");
            const auto& question=exchange.messages.at(prompt[species]);
            const auto term=words.FieldText(166,1);
            const auto offset=question.find(term);
            Check(!term.empty() && offset!=std::string::npos &&
                  question.find(spelling,offset+term.size())!=std::string::npos,
                  "Wrong word or destination in the association prompt");
            if(!branch) WordGameAtSchool(talk,body,font,species,data);
            const auto before=words.FieldInt(166,4);
            // Ask twice on the school visit and twice after returning from
            // the employer. Both words are eligible on the first request.
            if(branch) DriveTravelMenu(talk,body,font,rng,2,species,{});
            const unsigned scene=talk.contact_location().scene;
            const auto active=talk.destination_word();
            Check(scene==(branch?0:destination) && (branch?!active:active==row),"Wrong place for reading");
            const auto confirm=[&](int expected) {
                const int home=words.FieldInt(164,4), linked=words.FieldInt(165,4);
                CheckTravelReading(talk,body,font,species,expected);
                const int a=words.FieldInt(164,4)-home, b=words.FieldInt(165,4)-linked;
                Check(a==(expected==164) && b==(expected==165) && talk.contact_location().scene==scene,
                      "Reading did not consume exactly one word");
                return a?164:165;
            };
            // At school the linked word wins, then its confirmation leaves
            // only the home word. Back home the earlier row wins first.
            const auto first=confirm(branch?164:165);
            const auto second=confirm(branch?165:164);
            Check(words.FieldInt(166,4)==before && !words.HasField(166,10),
                  "The declined link took priority over an earlier word");
            CheckTravelReading(talk,body,font,species,166);
            Check(words.FieldInt(166,4)==before+1 && !words.HasField(166,10) &&
                  words.FieldInt(163,10)==group && words.FieldInt(165,10)==group,
                  "The unlinked word did not remain available for the next reading");
            std::cout<<"Unlinked reading actor "<<species<<" descriptor "<<descriptor
                     <<" word 166 after "<<second<<" scene "<<scene<<std::endl;
            if(!branch) DriveTravelMenu(talk,body,font,rng,2,species,{});
            std::cout<<"Personal trip actor "<<species<<" descriptor "<<descriptor<<" scene "<<destination
                     <<" row "<<row<<" home "<<(talk.contact_location().scene==0)
                     <<" readings "<<first<<" "<<second<<" at "<<scene<<std::endl;
        }
        std::cout<<"Place visit actor "<<species<<" branch "<<branch<<" answers "<<answers<<" editors "<<editors
                 <<" descriptor "<<(arrived?descriptor:0)<<" scene "<<(arrived?destination:0)
                 <<" signs "<<signs<<" home "<<(talk.contact_location().scene==0)<<std::endl;
    }
}
