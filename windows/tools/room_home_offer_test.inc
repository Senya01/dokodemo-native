// Check first refusal, cancelling the keyboard and accepting the full lesson
// for each of the two invitation pools.
void CheckHomeOffers(const gameplay::RoomTalkState& room, const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,unsigned species) {
    for(unsigned mode:{0u,1u}) for(unsigned branch=0;branch<3;++branch) {
        auto talk=room;
        auto body=actor;
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(0,2,"component first outing invitation");
        const auto id=talk.SelectHomeInvitation(mode,0,rng);
        unsigned returned=0,editors=0,answers=0,last=0;
        talk.BindHomeInvitationReturn([&]{++returned;});
        Check(id && talk.BeginHomeInvitation() && !talk.BeginHomeInvitation(),"Cannot start invitation");
        bool held=false,answered=false,arrived=false;
        for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(talk.random_requested()) talk.SupplyRandom(0);
            if(talk.message_revealed() && last!=talk.message_pc()) {
                last=talk.message_pc();
            }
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
            if(auto cmd=talk.actor_command()) Check(body.Request(*cmd),"Unsupported invitation actor motion");
            body.SetMood(talk.mood());
            if(auto scene=talk.outing_scene_request()) {
                Check(*scene && !arrived && talk.outing_descriptor() && talk.outing_descriptor()->destination==id &&
                      talk.FinishOutingScene(*scene),"Invalid invitation transfer");
                arrived=true;
            }
        }
        const auto row=talk.learned_word_row().value_or(0);
        Check(last && talk.finished() && returned==1 && talk.ordinary_source_return(),
              "Missing final invitation receipt");
        Check(editors==unsigned(branch!=0) && arrived==(branch==2) &&
              (arrived ? answers>1 && row==163 : answers==1 && !row),
              "Unexpected invitation response");
        std::cout<<"Offer actor "<<species<<" mode "<<mode<<" branch "<<branch<<" destination "<<id
                 <<" answers "<<answers<<" editors "<<editors<<" visited "<<arrived<<" word "<<row<<std::endl;
    }
}
