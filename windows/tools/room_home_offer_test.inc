// Observe the boundaries separately. GAME7 covers the old room before the
// actual scene request. GAME6 reopens the screen after adopting the new one.
struct OutboundChecks {
    unsigned species;
    unsigned stage=0,walk_tick=0,close_tick=0;
    void Observe(gameplay::RoomTalkState& talk,unsigned tick) {
        const auto cmd=talk.actor_command();
        if(stage==0 && cmd==174) stage=1;
        if(cmd==175) {
            Check(stage==1,"Missing walk start");
            walk_tick=tick;
            stage=2;
        }
        if(const auto open=talk.TakeOutingWipe()) {
            if(*open) {
                Check(stage==5,"Destination uncovered before scene adoption");
                stage=6;
            } else {
                constexpr unsigned walks[]{75,60,60,65,75};
                Check(stage==2 && tick-walk_tick==walks[species],"Wrong departure cover delay");
                close_tick=tick;
                stage=3;
            }
        }
        if(cmd==273 && stage>0 && stage<5) {
            Check(stage==3 && tick-close_tick==40,"Unexpected departure pose delay");
            stage=4;
        }
        if(talk.outing_scene_request()) {
            Check(stage==4,"Departure skipped the wipe or the final pose");
            stage=5;
        }
    }

    void Complete(bool travelled) const {
        Check(stage==(travelled?6u:0u),"Incomplete departure or unexpected travel after cancellation");
    }
};

struct CheckArrival {
    const ArrivalLines& sites;
    unsigned first=0,second=0;

    void Observe(const gameplay::RoomTalkState& talk,bool home) {
        if(!talk.message_revealed()) return;
        const auto pc=talk.message_pc();
        if(pc==first || pc==second || (pc!=sites.home && pc!=sites.title &&
            pc!=sites.description && pc!=sites.phrase)) return;
        Check(!talk.text().empty(),"Empty arrival line");
        if(home) {
            Check(!first && pc==sites.home,"Unexpected return speech");
            first=pc;
        } else {
            const auto& d=talk.outing_descriptor().value();
            if(!first) {
                Check(pc==sites.title && talk.text().find(d.title)!=std::string_view::npos,"Wrong location title");
                first=pc;
                return;
            }
            const bool phrase=UsesArrivalPhrase(d.destination);
            Check(!second && pc==(phrase?sites.phrase:sites.description) &&
                  talk.text().find(phrase?d.label:d.description)!=std::string_view::npos,
                  "Wrong destination description");
            second=pc;
        }
    }

    void Complete(bool home) const {
        Check(home ? first==sites.home && !second : first==sites.title && second,
              "Missing original arrival speech");
    }
};

// CT2DF7 and each companion's corresponding table have one entry per scene.
// The current title precedes this scene's variable strings in the shared slots.
unsigned CheckTravelLabels(const gameplay::RoomTalkState& talk,unsigned scene) {
    constexpr unsigned counts[]={0,6,8,3,5,4,8,6,5,6,6,3,4,5,3,4,4,6,5,3};
    const auto& d=talk.outing_descriptor();
    const auto labels=talk.outing_labels();
    Check(scene && scene<std::size(counts) && d && d->kind==scene &&
          labels[0] && *labels[0]==d->title,"Missing or stale destination title");
    unsigned used=0;
    for(unsigned i=0;i<labels.size();++i) {
        if(i>=counts[scene]) {
            Check(!labels[i],"Destination retained an old sign");
            continue;
        }
        Check(labels[i] && !labels[i]->empty() &&
              labels[i]->find("$_TITLE")==std::string::npos && labels[i]->find("$_WORD")==std::string::npos,
              "Incomplete destination sign");
        ++used;
    }
    return used;
}

struct InvitationChoice {
    unsigned answer,count;
    int type,detail;
    unsigned site=0;
    bool confirmed=false;
    // On a retry, choose Back first. Then confirm answer in the
    // reopened menu after entering a different word.
    bool retry=false;
    unsigned back_site=0;
    std::string menu;
    bool fixed=false;
    std::string suffix;
    bool edit_again=false,leave_blank=false;
    unsigned confirmations=0;

    bool uses_editor() const { return fixed && count==8 && answer==6; }
    unsigned typed_words() const { return retry?2u:1u; }
    unsigned expected_confirmations() const { return unsigned(edit_again)+!leave_blank; }
};

struct LearnVisit {
    unsigned answers,editors,row;
    bool arrived;
    unsigned last;
};

LearnVisit PlayInvitation(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                          const recovered::PackageView& font,recovered::RngNativeOwner& rng,
                          unsigned id,unsigned species,const std::vector<std::string>& replies,
                          bool may_use_known=false,InvitationChoice* choice=nullptr) {
    CheckArrival speech{arrival_sites[species]};
    OutboundChecks outbound{species};
    unsigned returned=0,editors=0,answers=0,last=0;
    talk.BindHomeInvitationReturn([&]{++returned;});
    Check(id && talk.BeginHomeInvitation() && !talk.BeginHomeInvitation(),"Cannot start invitation");
    bool held=false,answered=false,arrived=false;
    for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
        if(!body.Advance()) throw std::runtime_error(body.error());
        if(talk.random_requested()) talk.SupplyRandom(0);
        if(talk.message_revealed()) last=talk.message_pc();
        if(arrived) speech.Observe(talk,false);
        if(talk.word_entry_requested()) {
            Check(editors<replies.size(),"Unexpected invitation editor");
            if(choice && choice->retry && editors==1)
                Check(choice->back_site && answers==2 && !talk.vocabulary().HasField(177,1) &&
                      talk.vocabulary().FindWritten(replies.front())<0 &&
                      talk.vocabulary().FindWritten(replies.at(1))<0,
                      "Back kept the abandoned word before re-entry");
            if(choice && choice->confirmed && choice->answer+1<choice->count)
                Check(choice->uses_editor() && editors==choice->typed_words()+choice->confirmations &&
                      answers==editors+1 && !talk.keyboard_initial_reading() && !talk.visitor_phone_requested(),
                      "Invitation reopened the wrong editor");
            const auto& kana=replies[editors++];
            talk.FinishWordEntry(kana,kana);
        }
        unsigned keys=0;
        if(!talk.answer_visible()) answered=false;
        if(talk.answer_interactive() && !answered && !held) {
            unsigned option=!answers && replies.empty()?2:1;
            const bool back=choice && choice->retry && answers==1;
            const bool selecting=choice && answers==(choice->retry?2u:1u);
            const bool confirming=choice && choice->confirmed && choice->uses_editor() &&
                choice->confirmations<choice->expected_confirmations();
            if(confirming) {
                const auto& labels=talk.answer_options();
                Check(editors==choice->typed_words()+1+choice->confirmations && answers==editors &&
                      labels.size()==2 && labels[0]=="\x82\xbb\x82\xa4" &&
                      labels[1]=="\x82\xdc\x82\xbf\x82\xaa\x82\xa2" &&
                      !replies.at(editors-1).empty(),"Incorrect custom address confirmation");
                Check(talk.text().find(replies.at(choice->typed_words()-1)+replies.at(editors-1))!=
                      std::string_view::npos,"Wrong custom name in the confirmation");
                if(choice->edit_again && !choice->confirmations) option=2;
            }
            if(selecting || back) {
                Check(editors==(back || !choice->retry?1u:2u) && talk.answer_options().size()==choice->count &&
                      choice->answer<choice->count && !choice->confirmed,"Wrong invitation menu");
                std::string menu;
                unsigned index=0;
                for(const auto& item:talk.answer_options()) {
                    Check(!item.empty() && item.find('\0')==std::string::npos,"Invalid invitation label");
                    if(choice->fixed && choice->count==8 && index>=1 && index<=5) {
                        // Normalize only the typed prefix for comparison with
                        // the original parameterized menu and the first draft.
                        const auto& word=replies.at(editors-1);
                        Check(item.size()>word.size() && item.compare(0,word.size(),word)==0,
                              "Form of address uses the wrong word");
                        menu+=item.substr(word.size());
                        if(selecting && choice->answer==index) choice->suffix=item.substr(word.size());
                    } else menu+=item;
                    menu+='\0';
                    ++index;
                }
                if(back || !choice->retry) choice->menu=menu;
                else Check(menu==choice->menu,"Back changed the category list");
                option=back?choice->count:choice->answer+1;
            }
            if(talk.answer_cursor()+1!=option) keys=0x40;
            else {
                if(confirming) ++choice->confirmations;
                if(back) choice->back_site=last;
                if(selecting) {
                    choice->site=last;
                    choice->confirmed=true;
                }
                ++answers;
                answered=true;
                keys=0x2000;
            }
        }
        talk.Step(keys,true,body.command_ready(),&font,false,{},&rng);
        held=keys!=0;
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Offer frontier "+std::to_string(*pc));
        outbound.Observe(talk,tick);
        if(auto cmd=talk.actor_command()) Check(body.Request(*cmd),"Unsupported invitation actor motion");
        body.SetMood(talk.mood());
        if(auto scene=talk.outing_scene_request()) {
            CheckTravelLabels(talk,*scene);
            Check(*scene && !arrived && talk.outing_descriptor() && talk.outing_descriptor()->destination==id &&
                  talk.FinishOutingScene(*scene),"Invalid invitation transfer");
            arrived=true;
        }
    }
    talk.BindHomeInvitationReturn({});
    outbound.Complete(arrived);
    if(arrived) speech.Complete(false);
    const auto row=talk.learned_word_row().value_or(0);
    const bool known=may_use_known && arrived && answers==1 && !editors && replies.size()==1;
    Check(last && (editors==replies.size() || known) && talk.finished() && returned==1 && talk.ordinary_source_return(),
          "Missing final invitation receipt");
    return {answers,editors,row,arrived,last};
}

LearnVisit DriveHomeOffer(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                          const recovered::PackageView& font,recovered::RngNativeOwner& rng,
                          unsigned id,unsigned branch,unsigned species,
                          const std::string& word="\x82\xc8",unsigned expected_row=163) {
    std::vector<std::string> replies;
    if(branch) replies.push_back(branch==1?"":word);
    const auto response=PlayInvitation(talk,body,font,rng,id,species,replies);
    const auto [answers,editors,row,arrived,last]=response;
    Check(editors==unsigned(branch!=0) && arrived==(branch==2) &&
          (arrived ? answers>1 && row==expected_row : answers==1 && !row),
          "Unexpected invitation response");
    return response;
}

// Check first refusal, cancelling the keyboard and accepting the full lesson
// for each of the two invitation pools.
void CheckHomeOffers(const gameplay::RoomTalkState& room, const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,unsigned species,ObservedProgram& seen) {
    for(unsigned mode:{0u,1u}) for(unsigned branch=0;branch<3;++branch) {
        auto talk=room;
        recovered::RngNativeOwner rng;
        const auto visits=talk_sweep::Track(talk,true);
        rng.ApplyInitializerTimeT32(0,2,"component first outing invitation");
        const auto id=talk.SelectHomeInvitation(mode,0,rng);
        auto body=actor;
        const auto [answers,editors,row,arrived,last]=DriveHomeOffer(talk,body,font,rng,id,branch,species);
        RecordProgram(seen,*visits);
        std::cout<<"Trip dispatch actor "<<species<<" mode "<<mode<<" branch "<<branch
                 <<" services "<<talk_sweep::DispatchIds(visits->services,' ')<<'\n';
        std::cout<<"Offer actor "<<species<<" mode "<<mode<<" branch "<<branch<<" destination "<<id
                 <<" answers "<<answers<<" editors "<<editors<<" visited "<<arrived<<" word "<<row<<std::endl;
    }
}

// The menu calls one of two helpers. Keep both paths independent of any
// slot on disk. A zero destination mask exercises the same refusal even
// for companions whose first place stays open throughout the day.
void CheckTripPrompts(const std::filesystem::path& dir,
                      const gameplay::RoomTalkState& room, const gameplay::ColdRoomActor& actor,
                      const recovered::PackageView& font,unsigned species,ObservedProgram& seen) {
    constexpr unsigned lines[][6]={
        {0x130fb,0x13106,0x13135,0x1315a,0x1317e,0x1319d},
        {0x13b45,0x13b50,0x13b80,0x13ba8,0x13bd1,0x13bf2},
        {0x1371b,0x13726,0x13755,0x1377a,0x1379c,0x137b5},
        {0x1418d,0x14198,0x141c7,0x141ec,0x1420c,0x14227},
        {0,0x13c9d,0x13ccb,0x13cf0,0x13d12,0x13d2e},
    };
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"outing prompt");
    gameplay::RoomActivitySelector selector;
    std::string error;
    if(species && !selector.Load(dir,error,species)) throw std::runtime_error(error);
    std::set<unsigned> openings;
    const auto run=[&](bool empty) {
        auto talk=room;
        auto body=actor;
        std::optional<std::array<float,2>> stopped;
        recovered::RngNativeOwner draws;
        if(species) {
            // The named outing skips the regular contact's turn or approach.
            // Start the same real home walk for the cancel and refusal cases.
            draws.ApplyInitializerTimeT32(1798474282u,1,"Outing during a home walk");
            const auto walk=selector.Select({false,0,int(body.source_field58()),
                                             int(body.source_field50()),2,talk.mood(),false},draws);
            Check(walk.command==423u && body.RequestActivity(*walk.command),"Missing home walk before outing");
            const auto from=body.position();
            for(unsigned tick=0;tick<20;++tick) Check(body.Advance(),"Home walk did not advance");
            Check(body.position()!=from && !body.command_ready() && !body.source_field50(),
                  "Outing requires a moving companion");
        }
        const auto visits=talk_sweep::Track(talk,true);
        auto flags=talk.ProgressFlagWords();
        flags[1].word=empty ? 0x20000000u : 0x200ffffeu;
        talk.RestoreContactHistory(talk.ContactHistoryTables(),flags);
        talk.SetOutingEnvironment(false,false,2,0);
        Check(species ? talk.BeginNamedOuting(2,false,rng) : talk.BeginOuting(2),
              "Could not start the outing prompt");
        std::vector<unsigned> messages,motions;
        unsigned held=0,answer=0;
        for(unsigned tick=0;tick<3000 && !talk.finished();++tick) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(const auto n=talk.random_requested()) {
                Check(*n>0,"Empty outing draw");
                talk.SupplyRandom(rng.NextC3234()%*n);
            }
            talk.SetActorField50(int(body.source_field50()));
            talk.SetOutingActorFlags(body.source_field5c(),body.source_flag25a());
            unsigned keys=0;
            if(talk.answer_interactive() && !held && !answer) {
                const auto count=unsigned(talk.answer_options().size());
                Check(!empty && count>=2 && count<=4 && messages.size()==1 && motions.size()==1,
                      "Choice appeared before the question or during a refusal");
                if(talk.answer_cursor()+1==count) {
                    keys=0x2000;
                    answer=count;
                } else keys=0x40;
            }
            talk.Step(keys,true,body.command_ready(),&font,false,{},&rng);
            held=keys;
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Prompt frontier "+std::to_string(*pc));
            Check(!talk.outing_scene_request() && !talk.outing_descriptor() && !talk.TakeOutingWipe() &&
                  (!empty || !talk.answer_visible()),"Cancelled or empty outing tried to leave");
            if(talk.TakeOutingInterrupt()) Check(body.InterruptCommand(),"Cannot end the outing prompt");
            if(const auto command=talk.actor_command()) {
                if(species && motions.empty()) {
                    Check(!body.ConversationApproachDone() && !body.source_field50(),
                          "The outing gesture missed the active walk");
                    stopped=body.position();
                }
                Check(body.Request(*command),"Cannot play outing motion");
                motions.push_back(*command);
            }
            body.SetMood(talk.mood());
            if(talk.message_revealed() && !talk.text().empty() &&
               (messages.empty() || messages.back()!=talk.message_pc()))
                messages.push_back(talk.message_pc());
        }
        Check(talk.finished() && talk.ordinary_source_return() && !talk.contact_location().scene &&
              talk.ProgressFlagWords()[1].word==flags[1].word,"Outing prompt did not release its room");
        if(species) {
            Check(stopped && body.position()==*stopped && body.command_ready() &&
                  body.ConversationApproachDone() && body.source_field50()==1,
                  "Stopped walk left the room in a moving posture");
            const auto next=selector.Select({true,0,int(body.source_field58()),
                                             int(body.source_field50()),2,talk.mood(),false},draws);
            Check(next.command && body.RequestActivity(*next.command) && body.Advance() &&
                  body.started_activity()==next.command,"No home activity after the outing prompt");
        }
        const auto& expected=lines[species];
        if(empty) {
            Check(!answer && messages.size()==5 && std::equal(messages.begin()+1,messages.end(),expected+1) &&
                  motions==std::vector<unsigned>{48,52,36},"Incomplete outing refusal");
            const auto first=messages.front();
            Check(species==4 ? first==0x94a2 || first==0x94bc || first==0x94d4 : first==expected[0],
                  "Wrong refusal greeting");
            openings.insert(first);
        } else {
            Check(answer && talk.last_answer()==int(answer) && messages==std::vector<unsigned>{expected[5]} &&
                  motions==std::vector<unsigned>{41},"Missing destination prompt or cancel");
        }
        RecordProgram(seen,*visits);
    };
    // KAERU picks a greeting in procedure 9492. Keep the stream rolling
    // between attempts, without supplying a particular choice.
    const unsigned variants=species==4?3:1;
    unsigned refusals=0;
    while(openings.size()<variants && refusals<32) {
        run(true);
        ++refusals;
    }
    Check(openings.size()==variants,"Missed an outing refusal greeting");
    run(false);
    std::cout<<"Trip prompts actor "<<species<<" refusals "<<refusals<<" greetings "<<openings.size()
             <<" messages "<<5*refusals+1<<" motions "<<3*refusals+1<<" cancel 1"<<std::endl;
}

// A single leg ends in the destination, back at home, or at home with a
// cancelled menu. A zero selection is the last menu row, never a scene.
using VisitList = std::vector<std::pair<std::string,unsigned>>;

struct TravelWindow {
    // The fourteen learned labels come from the earlier invitation visits.
    // Only the starting place has no such visit. Bind its first label here
    // and check the actual scene number when that option is selected.
    VisitList places;
    std::set<unsigned> eligible;
    std::vector<unsigned> kinds;
    std::string selection;
    // Descriptor 36 (pool) shares the bathhouse scene, but the menu
    // prints a different name from invitation descriptors 32 and 33.
    static constexpr auto pool="\x83\x76\x81\x5b\x83\x8b";
    unsigned offered=0,labels=0;
    void CheckMenu(const std::vector<std::string>& options) {
        Check(options.size()==1+std::min<std::size_t>(3,eligible.size()),"Wrong destination menu size");
        selection.clear();
        kinds.clear();
        for(auto it=options.begin();it!=options.end()-1;++it) {
            auto where=std::find_if(places.begin(),places.end(),[&](const auto& pair){
                return pair.first==*it || (pair.second==6 && *it==pool);
            });
            if(where==places.end()) {
                Check(!it->empty() && places.back().first.empty(),"Unknown destination label");
                places.back().first=*it;
                where=places.end()-1;
            }
            Check(eligible.count(where->second)==1,"Closed destination offered");
            Check(std::find(kinds.begin(),kinds.end(),where->second)==kinds.end(),"Duplicate scene in menu");
            kinds.push_back(where->second);
            ++offered;
        }
    }
};

unsigned DriveTravelMenu(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                         const recovered::PackageView& font,recovered::RngNativeOwner& rng,
                         unsigned period,unsigned species,const VisitList& wanted,TravelWindow* window=nullptr,
                         unsigned refrigerator=0) {
    const bool home=wanted.empty() && !refrigerator;
    const auto previous=talk.contact_location().scene;
    Check(bool(previous)==home,"Unexpected scene before outing");
    const auto row=home ? talk.outing_descriptor().value().word : 0u;
    gameplay::RoomObjectMotions objects;
    bool interrupted=false,closed=false,gesture=false;
    if(refrigerator) {
        Check(species && body.RequestRoomControl(refrigerator),"Missing refrigerator action after return");
        for(unsigned i=0;i<2000;++i) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(body.scene_pair_requested()==4) break;
        }
        Check(body.scene_pair_requested()==4 && body.command()==refrigerator+1,"Missing open door");
        objects.Select(4);
        // Post the next outing in the opening motion or in the unlocked loop.
        const bool early=refrigerator==168;
        for(unsigned i=0;i<(early?12u:68u);++i)
            Check(body.Advance() && body.scene_pair_requested()<0,"Door closed before outing");
        Check(body.source_flag25a()==early && body.source_field5c()==1 && !body.command_ready(),
              "Wrong refrigerator interruption window");
    }
    Check(talk.has_named_outings() ? talk.BeginNamedOuting(period,home,rng)
                                    : home ? talk.BeginOutingReturn() : talk.BeginOuting(period),
          "Could not start the return or the manual visit");
    bool arrived=false,confirmed=false,held=false,checked=false;
    unsigned scene=0;
    CheckArrival speech{arrival_sites[species]};
    OutboundChecks outbound{species};
    for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
        if(!body.Advance()) throw std::runtime_error(body.error());
        if(refrigerator) {
            talk.SetOutingActorFlags(body.source_field5c(),body.source_flag25a());
            if(const auto pair=body.scene_pair_requested();pair>=0) {
                Check(interrupted && !closed && pair==5 && body.command()==refrigerator+1,
                      "Outing bypassed the refrigerator cleanup tail");
                objects.Select(unsigned(pair));
                closed=true;
            }
        }
        if(arrived) speech.Observe(talk,home);
        if(const auto n=talk.random_requested()) {
            Check(*n>0,"Empty shuffle range");
            talk.SupplyRandom(rng.NextC3234()%*n);
        }
        unsigned keys=0;
        if(talk.answer_interactive() && !confirmed && !held) {
            const auto& options=talk.answer_options();
            Check(!home && options.size()>=2 && options.size()<=4,"Invalid destination menu");
            if(window && !checked) {
                window->CheckMenu(options);
                checked=true;
            }
            const auto last=options.end()-1;
            Check(std::set<std::string>(options.begin(),last).size()==options.size()-1,
                  "Duplicate destination label");
            auto position=last;
            for(const auto& [label,kind]:wanted) {
                if(window) {
                    auto match=std::find(window->kinds.begin(),window->kinds.end(),kind);
                    position=options.begin()+(match-window->kinds.begin());
                } else position=std::find(options.begin(),last,label);
                if(position!=last) {
                    if(window) window->selection=*position;
                    scene=kind;
                    break;
                }
            }
            confirmed=talk.answer_cursor()==unsigned(position-options.begin());
            keys=confirmed?0x2000:0x40;
        }
        talk.Step(keys,true,body.command_ready(),&font,false,{},&rng);
        held=keys!=0;
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Revisit frontier "+std::to_string(*pc));
        if(!home) outbound.Observe(talk,tick);
        else (void)talk.TakeOutingWipe();
        if(refrigerator && talk.TakeOutingInterrupt()) {
            Check(!interrupted && !body.source_flag25a() && body.InterruptCommand(),
                  "Early or duplicate outing interruption");
            interrupted=true;
        }
        if(auto cmd=talk.actor_command()) {
            if(refrigerator) {
                std::vector<std::pair<unsigned,std::uint32_t>> clips;
                objects.Append(clips);
                Check(!gesture && *cmd==41 && closed && body.command_ready() &&
                      std::any_of(clips.begin(),clips.end(),[](auto clip){return clip.first==15;}),
                      "Outing gesture replaced the actor before the refrigerator closed");
                gesture=true;
            }
            Check(body.Request(*cmd),"Unsupported return visit motion");
        }
        body.SetMood(talk.mood());
        if(auto request=talk.outing_scene_request()) {
            if(*request) {
                const auto used=CheckTravelLabels(talk,*request);
                if(window) window->labels+=used;
            }
            Check(!arrived && (home || (confirmed && scene)) && *request==scene &&
                  talk.FinishOutingScene(*request),"Wrong scene on return or revisit");
            arrived=true;
        }
        if(talk.outing_inventory_restore_requested())
            Check(home && arrived && talk.FinishOutingInventoryRestore(),"Invalid inventory restore");
    }
    Check(confirmed!=home && arrived==(home || scene!=0) && talk.finished() && talk.ordinary_source_return() &&
          talk.contact_location().scene==scene,"Visit did not finish in the expected place");
    if(refrigerator) Check(gesture,"Missing outing gesture after refrigerator cleanup");
    if(arrived) speech.Complete(home);
    if(!home) outbound.Complete(arrived);
    if(home) Check(!(talk.vocabulary().FieldInt(row,11)&4),"Travel flag stayed set on return");
    return scene;
}

void CheckInvitationRevisit(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                            const recovered::PackageView& font,recovered::RngNativeOwner& rng,
                            unsigned period,unsigned kind,std::string label,unsigned species) {
    DriveTravelMenu(talk,body,font,rng,period,species,{});
    Check(DriveTravelMenu(talk,body,font,rng,period,species,{{label,kind}})==kind,
          "Newly earned destination unavailable");
    DriveTravelMenu(talk,body,font,rng,period,species,{});
}

void CheckFamiliarSelection(gameplay::RoomTalkState& talk,unsigned actor) {
    recovered::RngNativeOwner stream;
    stream.ApplyInitializerTimeT32(168,1,"known places in all six periods");
    for(unsigned period=0;period<6;++period) {
        const auto available=invitation_cases::Familiar(actor,period);
        std::set<unsigned> seen;
        for(unsigned draw=0;draw<2048 && seen.size()<available.size();++draw) {
            auto probe=stream;
            const auto candidate=available.at(stream.NextC3234()%available.size());
            Check(talk.SelectHomeInvitation(1,period,probe)==candidate &&
                  probe.Snapshot().seed==stream.Snapshot().seed,"Known place offer used a different draw");
            seen.insert(candidate);
        }
        Check(seen.size()==available.size() && !available.empty(),"Incomplete known place selection");
        auto none=stream;
        Check(!talk.SelectHomeInvitation(0,period,none) && !talk.BeginHomeInvitation() &&
              none.Snapshot().seed==stream.Snapshot().seed,"Exhausted places offered again");
        std::cout<<"Known actor "<<actor<<" period "<<period<<" options "<<seen.size()<<std::endl;
    }
}

struct LearnedPlaces {
    std::vector<std::string> words;
    VisitList places;
    unsigned mask;
};

// The editor matrix supplies the exclusion bit only for the already
// learned rows. It never writes a destination bit, a word or a result.
// The independent live tour below keeps every field as the game left it.
void ReserveTourWords(gameplay::RoomVocabulary& dictionary,unsigned size) {
    for(unsigned i=163;i<163+size;++i) {
        Check(dictionary.HasField(i,1),"Missing word before invitation");
        dictionary.WriteNumber(i,11,dictionary.FieldInt(i,11)|2);
    }
}

LearnedPlaces VisitAllPlaces(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                            const recovered::PackageView& font,unsigned actor,recovered::RngNativeOwner& rng,
                            bool live=false) {
    using namespace invitation_cases;
    rng.ApplyInitializerTimeT32(168,1,"successive trips with one dictionary");
    unsigned flags=0x20000000u | (1u<<initial[actor]);
    std::vector<std::string> learned;
    VisitList places_to_visit;
    const unsigned char kana[]={0xa0,0xa2,0xa4,0xa6,0xa8,0xa9,0xab,0xad,0xaf,0xb1,0xb3,0xb5,0xb7,0xb9};
    for(unsigned period:{2u,4u}) {
        talk.SetOutingEnvironment(false,false,period,0);
        talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
            {2026,11,19,period==2?12:20,0})));
        for(;;) {
            std::vector<std::pair<unsigned,unsigned>> available;
            for(const auto& item:Pool(actor,period))
                if(!(flags&(1u<<item.second))) available.push_back(item);
            auto probe=rng;
            const auto id=talk.SelectHomeInvitation(0,period,rng);
            if(available.empty()) {
                Check(!id && probe.Snapshot().seed==rng.Snapshot().seed,"Empty offer consumed a draw");
                break;
            }
            const auto [wanted,kind]=available.at(probe.NextC3234()%available.size());
            Check(id==wanted && probe.Snapshot().seed==rng.Snapshot().seed && learned.size()<14,
                  "Next offer did not respect earlier trips");
            const auto text=std::string("\x82\xc8\x82")+char(kana[learned.size()]);
            auto& words=talk.vocabulary();
            if(!live) ReserveTourWords(words,unsigned(learned.size()));
            const auto next=163u+unsigned(learned.size());
            const auto response=PlayInvitation(talk,body,font,rng,id,actor,{text},live);
            const auto& d=talk.outing_descriptor();
            flags|=1u<<kind;
            Check(response.arrived && d && d->kind==kind && d->destination==id &&
                  talk.ProgressFlagWords()[1].word==flags,"Wrong invitation destination or progress flags");
            const auto row=d->word;
            if(response.editors) {
                Check(response.editors==1 && response.answers>1 && response.row==next &&
                      row==next && d->written==text,"New invitation lost the lesson");
                learned.push_back(text);
            } else {
                // 92F9 -> 9113 can use an eligible word without calling 8F84.
                // learned_word_row() is the last lesson, not the current selection.
                Check(live && response.answers==1 && row>=163 && row<next &&
                      !words.HasField(next,1) && d->written==learned.at(row-163),
                      "Reused an unlearned word or created an unexpected lesson");
            }
            Check(words.FindWritten(d->written)==int(row) && (words.FieldInt(row,11)&4),
                  "Invitation did not mark its word away");
            places_to_visit.emplace_back(d->label,kind);
            DriveTravelMenu(talk,body,font,rng,period,actor,{});
            for(unsigned i=0;i<learned.size();++i)
                Check(words.FieldText(163+i,1)==learned[i] && words.FieldText(163+i,2)==learned[i] &&
                      !(words.FieldInt(163+i,11)&4),"Invitation return lost a word or left its away flag set");
            if(live) std::cout<<"Live tour "<<actor<<" trip "<<places_to_visit.size()<<" editor "<<response.editors;
            else std::cout<<"Tour "<<actor<<" lesson "<<learned.size();
            std::cout<<" scene "<<kind<<" descriptor "<<id<<" word "<<row<<" open "<<(flags&0xfffff)<<std::endl;
        }
    }
    Check(places_to_visit.size()==14 && (live ? !learned.empty() && learned.size()<14 : learned.size()==14),
          "Some destinations or invitation branches were skipped");
    return {std::move(learned),std::move(places_to_visit),flags};
}

template<typename Initialize>
void CheckCumulativeTrips(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                          const recovered::PackageView& font,unsigned actor,const Initialize& initialize) {
    recovered::RngNativeOwner rng;
    gameplay::RoomTalkState live;
    gameplay::ColdRoomActor companion;
    initialize(live,companion,2,12);
    const auto journal=VisitAllPlaces(live,companion,font,actor,rng,true);
    // Use the live homecoming, with its earned destinations and learned words.
    // The empty preference list chooses the final row to stay home.
    if(actor) for(const auto command:{168u,171u})
        Check(!DriveTravelMenu(live,companion,font,rng,4,actor,{},nullptr,command),
              "Cancelling the next outing left home");
    const auto [learned,places_to_visit,flags]=VisitAllPlaces(talk,body,font,actor,rng);
    Check(journal.mask==flags,"Live and editor tours did not earn the same places");
    gameplay::RoomTalkState restored;
    gameplay::ColdRoomActor fresh;
    initialize(restored,fresh,2,12);
    auto& vocabulary=restored.vocabulary();
    vocabulary.RestoreSaveTables(talk.vocabulary().DictionarySaveTable(),talk.vocabulary().QuestionSaveTable());
    vocabulary.RestoreRelationGroupCounter(talk.vocabulary().RelationGroupCounter());
    restored.RestoreContactHistory(talk.ContactHistoryTables(),talk.ProgressFlagWords());
    Check(restored.ProgressFlagWords()[1].word==flags,"Restored places differ from lessons");
    CheckFamiliarSelection(restored,actor);
    unsigned cancelled=0;
    for(unsigned period:{2u,4u}) {
        restored.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
            {2026,11,19,period==2?12:20,0})));
        restored.SetOutingEnvironment(false,false,period,0);
        VisitList open_now;
        for(const auto& item:places_to_visit)
            if((invitation_cases::open[item.second]&(1u<<period)) && (period==2 || item.second==7))
                open_now.push_back(item);
        Check(open_now.size()==(period==2?13u:1u),"Incorrect itinerary");
        unsigned draws=0;
        while(!open_now.empty() && ++draws<256) {
            const auto scene=DriveTravelMenu(restored,fresh,font,rng,period,actor,open_now);
            if(!scene) {
                ++cancelled;
                continue;
            }
            const auto& d=restored.outing_descriptor();
            Check(d && d->kind==scene && d->written==vocabulary.DisplayName(d->word) &&
                  (vocabulary.FieldInt(d->word,11)&4),"Unrelated word on return trip");
            const auto descriptor=d->destination;
            DriveTravelMenu(restored,fresh,font,rng,period,actor,{});
            std::cout<<"Tour "<<actor<<" restored scene "<<scene<<" descriptor "<<descriptor<<std::endl;
            const auto used=std::find_if(open_now.begin(),open_now.end(),
                                         [&](const auto& pair){return pair.second==scene;});
            Check(used!=open_now.end(),"Unrequested repeat visit");
            open_now.erase(used);
        }
        Check(open_now.empty(),"Learned destinations disappeared from the menu");
    }
    for(unsigned i=0;i<learned.size();++i)
        Check(vocabulary.FieldText(163+i,1)==learned[i] && vocabulary.FieldText(163+i,2)==learned[i] &&
              !(vocabulary.FieldInt(163+i,11)&4),"Incorrect word after revisiting the places");
    Check(restored.ProgressFlagWords()[1].word==flags,"Lost a destination on return");
    std::cout<<"Tour "<<actor<<" retained 14 words after 28 returns, cancellations "<<cancelled<<std::endl;
}

// The first two souvenir candidates at scene 9 (rows 97 and 96)
// share a filter for a person of the opposite gender to the player. The
// second lookup should find the word just entered for the first.
template<typename Initialize>
void CheckRoboSouvenirName(const std::filesystem::path& dir,const recovered::PackageView& font,
                           unsigned gender,const Initialize& initialize,ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>();
    auto& talk=state->talk;
    initialize(talk,state->body,2,12);
    talk.SetOutingEnvironment(false,false,2,0);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"Robo invitation before souvenir lesson");
    const auto pool=invitation_cases::Pool(1,2);
    unsigned id=0;
    for(unsigned draw=0;draw<2048 && id!=51;++draw) {
        auto probe=rng;
        id=pool.at(probe.NextC3234()%pool.size()).first;
        if(id!=51) rng.NextC3234();
    }
    Check(id==51 && talk.SelectHomeInvitation(0,2,rng)==id,"Missing Robo destination invitation");
    DriveHomeOffer(talk,state->body,font,rng,id,2,1);
    auto& words=talk.vocabulary();
    Check(talk.contact_location().scene==9 && words.FieldInt(600,9)==(gender?1:2) &&
          words.FirstOutingMatch(0x156c)<0 && words.FirstOutingMatch(0x1553)<0,
          "Expected a new person lesson at Robo's destination");

    auto bag=std::make_unique<gameplay::RoomInventory>();
    gameplay::RoomWordEntry keyboard;
    std::string error;
    if(!bag->Load(dir.parent_path(),error) || !keyboard.Load(dir.parent_path()/"title",error))
        throw std::runtime_error(error);
    Check(bag->AwardGift(0,0,"Robo",2026,1,1)==0,"Missing opening gift");
    const auto before=*bag->slot_item(0);
    const auto serial=talk.learned_word_serial();
    const auto trace=talk_sweep::Track(talk,true);
    unsigned returned=0,editors=0,prompts=0;
    bool answered=false,named=false;
    talk.BindOutingGiftReturn([&](bool handled) {
        Check(handled,"Robo abandoned the lesson");
        ++returned;
    });
    Check(talk.BeginOutingGift(*bag),"Robo souvenir lesson unavailable");
    const std::string written="\x83\x69\x83\x4a",reading="\x82\xc8\x82\xa9";
    for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
        if(talk.random_requested()) talk.SupplyRandom(0);
        if(talk.word_entry_requested()) {
            Check(!editors && prompts==1 && !talk.keyboard_initial_reading(),"Unexpected souvenir editor");
            ++editors;
            keyboard.Open(0);
            const auto tap=[&](unsigned key) {
                keyboard.Step(key,&font);
                for(unsigned n=0;n<10;++n) keyboard.Step(0,&font);
                Check(!keyboard.boundary_pc(),"Souvenir conversion boundary");
            };
            for(unsigned key:{0u,0x2000u,0x2000u,0x10u,0x2000u,0x2000u,0x1000u}) tap(key);
            const auto& choices=keyboard.candidate_texts();
            const auto choice=std::find(choices.begin(),choices.end(),written);
            Check(keyboard.choosing_candidate() && choice!=choices.end(),"Missing souvenir name spelling");
            const auto index=unsigned(choice-choices.begin());
            for(unsigned i=0;i<index;++i) tap(0x20);
            tap(0x2000);
            tap(0x8000);
            tap(0x8000);
            Check(keyboard.phase()==gameplay::RoomWordEntry::Phase::closed_word &&
                  keyboard.written()==written && keyboard.reading()==reading,"Incorrect souvenir name");
            talk.FinishWordEntry(keyboard.written(),keyboard.reading());
        }
        if(!talk.answer_visible()) answered=false;
        unsigned keys=0;
        if(talk.answer_interactive() && !answered) {
            if(talk.message_pc()==0x93d4) {
                Check(talk.answer_options().size()==3,"Missing lesson offer");
                ++prompts;
            }
            if(talk.message_pc()==0x442c) {
                Check(talk.answer_options().size()==5 && talk.text().find(written)!=std::string_view::npos,
                      "Robo did not use the entered name in the follow-up");
                named=true;
            }
            keys=0x2000;
            answered=true;
        }
        talk.Step(keys,true,true,&font,false,{},nullptr,true);
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        Check(!talk.ordinary_frontier() && !talk.outing_scene_request() && !talk.inventory_requested(),
              "Souvenir lesson escaped into delivery");
    }
    talk.BindOutingGiftReturn({});
    const auto* original=bag->slot_item(0);
    Check(talk.finished() && talk.ordinary_source_return() && returned==1 && prompts==1 && editors==1 && named &&
          talk.learned_word_serial()==serial+1 && words.FieldText(164,1)==written && words.FieldText(164,2)==reading &&
          (words.FieldInt(164,9)&15)==(gender?10:9) && words.FirstOutingMatch(0x156c)==164 &&
          words.FirstOutingMatch(0x1553)==164 && bag->count()==1 && original && original->id==before.id &&
          original->fields==before.fields && !bag->slot_item(1),"Wrong Robo lesson, recipient or inventory");

    using Outcome=gameplay::RoomScriptVisits::Outcome;
    auto cursor=trace->program.begin();
    const auto step=[&](unsigned site,unsigned op) {
        while(cursor!=trace->program.end() && cursor->site!=site) ++cursor;
        Check(cursor!=trace->program.end() && cursor->opcode==op,"Missing Robo souvenir instruction");
        return (cursor++)->outcome;
    };
    step(0x13395,0x20);
    step(0x8427,0x30);
    Check(step(0x8510,0x11)==(gender?Outcome::jump:Outcome::fallthrough),"Wrong opposite gender branch");
    step(gender?0x851b:0x8517,0x31);
    Check(step(0x8163,0x11)==Outcome::fallthrough && step(0x816d,0x20)==Outcome::target_frame,
          "Robo ignored the suggested gender");
    step(0x7282,0x30);
    // The second call finds the new row through 0F30 and returns
    // before 13395 could request another name.
    step(0x13414,0x20);
    Check(step(0x13329,0x11)==Outcome::fallthrough,"Second souvenir missed the new person");
    step(0x13330,0x31);
    RecordProgram(seen,*trace);
}

// Descriptor pairs and opening periods are independent test expectations.
// Use the normal selector and advance the component stream one draw at a time.
// A fresh accepted lesson, never a pre-set progress bit, must unlock each place.
template<typename Initialize>
void CheckEarnedTrips(gameplay::RoomTalkState& selection,const recovered::PackageView& font,
                      unsigned species,const Initialize& initialize) {
    using invitation_cases::initial;
    constexpr int hour[]={4,8,12,17,20,1};
    const auto flags=selection.ProgressFlagWords()[1].word;
    Check(flags==(0x20000000u|(1u<<initial[species])),"Unexpected initial place");
    recovered::RngNativeOwner stream;
    stream.ApplyInitializerTimeT32(168,1,"earned outing selection component");
    std::set<unsigned> accepted;
    for(unsigned period:{2u,4u,0u,1u,3u,5u}) {
        const auto pool=invitation_cases::Pool(species,period);
        std::set<unsigned> seen;
        for(unsigned draw=0;draw<2048 && seen.size()!=pool.size();++draw) {
            auto rng=stream,probe=stream;
            const auto [id,kind]=pool.at(stream.NextC3234()%pool.size());
            Check(selection.SelectHomeInvitation(0,period,probe)==id &&
                  probe.Snapshot().seed==stream.Snapshot().seed,"Outing offer pool or draw changed");
            seen.insert(id);
            if(!accepted.insert(id).second) continue;
            // Copies can share mutable KSC arrays. Load an independent room
            // before consuming any word, menu state or travel flags.
            gameplay::RoomTalkState talk;
            gameplay::ColdRoomActor body;
            initialize(talk,body,period,hour[period]);
            talk.SetOutingEnvironment(false,false,period,0);
            Check(talk.ProgressFlagWords()[1].word==flags && talk.SelectHomeInvitation(0,period,rng)==id &&
                  rng.Snapshot().seed==stream.Snapshot().seed,"Fresh selection changed");
            std::cout<<"Starting offer "<<species<<" period "<<period<<" descriptor "<<id<<" scene "<<kind<<std::endl;
            const auto response=DriveHomeOffer(talk,body,font,rng,id,2,species);
            const auto& d=talk.outing_descriptor();
            Check(d && d->kind==kind && d->destination==id && d->word==response.row &&
                  !d->label.empty() && !d->title.empty() && (talk.vocabulary().FieldInt(response.row,11)&4) &&
                  talk.ProgressFlagWords()[1].word==(flags|(1u<<kind)),"Lesson did not open requested place");
            CheckInvitationRevisit(talk,body,font,rng,period,kind,d->label,species);
            std::cout<<"Earned actor "<<species<<" descriptor "<<id<<" scene "<<kind<<" period "<<period
                     <<" word "<<response.row<<" answers "<<response.answers<<" visits 2 home 2"
                     <<" phrase "<<UsesArrivalPhrase(id)<<" lines 6"<<std::endl;
        }
        Check(seen.size()==pool.size(),"Not all open descriptors were selected");
        std::cout<<"Availability actor "<<species<<" period "<<period<<" entries "<<seen.size()<<std::endl;
    }
    Check(accepted.size()==28 && selection.ProgressFlagWords()[1].word==flags,"Incomplete outing invitation matrix");
}
