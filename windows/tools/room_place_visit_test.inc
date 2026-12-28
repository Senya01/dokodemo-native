// Start the two catalog entries with the normal first-day dictionary.
// A school or employer can trigger an immediate outing, even when it was
// not available from the menu at the start of the day.
template<typename Initialize>
void CheckPlaceVisits(const recovered::PackageView& font,unsigned species,const Initialize& initialize) {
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
