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

struct LearnVisit {
    unsigned answers,editors,row;
    bool arrived;
};

LearnVisit DriveHomeOffer(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                          const recovered::PackageView& font,recovered::RngNativeOwner& rng,
                          unsigned id,unsigned branch,unsigned species) {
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
            Check(++editors==1,"Multiple invitation editors");
            const std::string kana=branch==1?"":"\x82\xc8";
            talk.FinishWordEntry(kana,kana);
        }
        unsigned keys=0;
        if(!talk.answer_visible()) answered=false;
        if(talk.answer_interactive() && !answered && !held) {
            unsigned option=!answers && !branch?2:1;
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
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Offer frontier "+std::to_string(*pc));
        outbound.Observe(talk,tick);
        if(auto cmd=talk.actor_command()) Check(body.Request(*cmd),"Unsupported invitation actor motion");
        body.SetMood(talk.mood());
        if(auto scene=talk.outing_scene_request()) {
            Check(*scene && !arrived && talk.outing_descriptor() && talk.outing_descriptor()->destination==id &&
                  talk.FinishOutingScene(*scene),"Invalid invitation transfer");
            arrived=true;
        }
    }
    talk.BindHomeInvitationReturn({});
    outbound.Complete(arrived);
    if(arrived) speech.Complete(false);
    const auto row=talk.learned_word_row().value_or(0);
    Check(last && talk.finished() && returned==1 && talk.ordinary_source_return(),
          "Missing final invitation receipt");
    Check(editors==unsigned(branch!=0) && arrived==(branch==2) &&
          (arrived ? answers>1 && row==163 : answers==1 && !row),
          "Unexpected invitation response");
    return {answers,editors,row,arrived};
}

// Check first refusal, cancelling the keyboard and accepting the full lesson
// for each of the two invitation pools.
void CheckHomeOffers(const gameplay::RoomTalkState& room, const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,unsigned species) {
    for(unsigned mode:{0u,1u}) for(unsigned branch=0;branch<3;++branch) {
        auto talk=room;
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(0,2,"component first outing invitation");
        const auto id=talk.SelectHomeInvitation(mode,0,rng);
        auto body=actor;
        const auto [answers,editors,row,arrived]=DriveHomeOffer(talk,body,font,rng,id,branch,species);
        std::cout<<"Offer actor "<<species<<" mode "<<mode<<" branch "<<branch<<" destination "<<id
                 <<" answers "<<answers<<" editors "<<editors<<" visited "<<arrived<<" word "<<row<<std::endl;
    }
}

// The return must clear the same word's travelling flag. Re-enter through
// the shuffled outing menu using the label, then come home a second time.
void CheckInvitationRevisit(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                            const recovered::PackageView& font,recovered::RngNativeOwner& rng,
                            unsigned period,unsigned kind,std::string label,unsigned species) {
    for(bool home:{true,false,true}) {
        CheckArrival speech{arrival_sites[species]};
        OutboundChecks outbound{species};
        const auto place=talk.contact_location();
        const auto row=home ? talk.outing_descriptor().value().word : 0u;
        Check(place.scene==(home?kind:0),"Unexpected scene before outing");
        Check(talk.has_named_outings() ? talk.BeginNamedOuting(period,home,rng)
                                        : home ? talk.BeginOutingReturn() : talk.BeginOuting(period),
              "Could not start the return or the manual visit");
        bool arrived=false,confirmed=false,held=false;
        for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(arrived) speech.Observe(talk,home);
            if(talk.random_requested()) talk.SupplyRandom(0);
            unsigned keys=0;
            if(talk.answer_interactive() && !confirmed && !held) {
                const auto& options=talk.answer_options();
                const auto position=std::find(options.begin(),options.end(),label);
                Check(!home && position!=options.end() && position+1!=options.end() &&
                      std::count(options.begin(),options.end(),label)==1,"Newly earned destination unavailable");
                confirmed=talk.answer_cursor()==unsigned(position-options.begin());
                keys=confirmed?0x2000:0x40;
            }
            talk.Step(keys,true,body.command_ready(),&font,false,{},&rng);
            held=keys!=0;
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Revisit frontier "+std::to_string(*pc));
            if(!home) outbound.Observe(talk,tick);
            else (void)talk.TakeOutingWipe();
            if(auto cmd=talk.actor_command()) Check(body.Request(*cmd),"Unsupported return visit motion");
            body.SetMood(talk.mood());
            if(auto scene=talk.outing_scene_request()) {
                Check(!arrived && *scene==(home?0:kind) && talk.FinishOutingScene(*scene),
                      "Wrong scene on return or revisit");
                arrived=true;
            }
            if(talk.outing_inventory_restore_requested())
                Check(home && arrived && talk.FinishOutingInventoryRestore(),"Invalid inventory restore");
        }
        Check(confirmed!=home && arrived && talk.finished() && talk.ordinary_source_return() &&
              talk.contact_location().scene==(home?0:kind),"Visit did not finish in the expected place");
        speech.Complete(home);
        if(!home) outbound.Complete(true);
        if(home) Check(!(talk.vocabulary().FieldInt(row,11)&4),"Travel flag stayed set on return");
    }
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
