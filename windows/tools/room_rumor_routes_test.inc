// Consume a pair from the actual three-slot owner. The middle slot is
// incomplete so the second eligible index must resolve to physical slot 2.
void CheckRumors(const gameplay::RoomTalkState& base, const gameplay::ColdRoomActor& initial,
                 const recovered::PackageView& font, unsigned actor,std::vector<unsigned short>& seen) {
    using namespace gameplay;
    struct Site { unsigned entry, last[6]; };
    static constexpr Site sites[]{
        {0x89acc,{0x7d867,0x7d823,0x7d7e5,0x7d7be,0x7d795,0x7d763}},
        {0x679e3,{0x5c16f,0x5c13f,0x5c0f3,0x5c0b3,0x5c08a,0x5c055}},
        {0x6390c,{0x62475,0x62442,0x623ed,0x623ad,0x62382,0x62331}},
        {0x67b1c,{0x6580a,0x657c2,0x65786,0x6575f,0x65736,0x65708}},
        {0x67915,{0x66374,0x66318,0x662e5,0x662b6,0x66290,0x66268}},
    };
    const auto& site=sites[actor];
    const RoomRumors::Pair first{"SORA","HIKU"}, partial{"NORI",{}}, second{"MUGI","TOBU"};
    auto empty=base;
    Check(empty.rumors().Remember(partial),"Cannot install partial pair");
    const auto bytes=[](const KscSaveValue& owner) {
        return EncodeKscSaveGraph({0x90000001u,{},{owner}});
    };
    const auto before=bytes(empty.rumors().SaveTable());
    Check(empty.BeginOrdinaryTopic(site.entry),"Missing room rumor script");
    for(unsigned i=0;i<30 && !empty.finished();++i) {
        empty.Step(0,true,true,&font);
        Check(!empty.random_requested() && !empty.message_pc(),"Incomplete pair prompted speech or a draw");
    }
    Check(empty.ordinary_rejected() && empty.finished() &&
          before==bytes(empty.rumors().SaveTable()),"Empty rumor list did not return intact");

    unsigned paths=0;
    for(unsigned choice=0;choice<2;++choice) for(unsigned intro=0;intro<3;++intro)
    // INU calls 983D before the statement and also in two of the introductions.
    for(unsigned barks=0;barks<(actor==3 ? (intro ? 4u : 2u) : 1u);++barks)
    for(unsigned variant=0;variant<2;++variant) for(unsigned reply=0;reply<6;++reply)
    for(unsigned answers=0;answers<4;++answers) {
        auto talk=base;
        const auto trace=talk_sweep::Track(talk,true);
        auto body=initial;
        Check(talk.rumors().Remember(first) && talk.rumors().Remember(partial) &&
              talk.rumors().Remember(second) && talk.rumors().candidates()==2,"Wrong initial rumor table");
        Check(talk.BeginOrdinaryTopic(site.entry),"Missing saved rumor entry");
        std::vector<std::pair<unsigned,unsigned>> script{{2,choice},{3,intro}};
        if(actor==3) {
            if(intro) script.emplace_back(2,barks>>1);
            script.emplace_back(2,barks&1);
        }
        script.emplace_back(2,variant);
        script.emplace_back(6,reply);
        unsigned draws=0, reaction=0, asks=0, previous=0;
        bool subject=false,statement=false;
        const auto& expected=choice ? second : first;
        const auto& other=choice ? first : second;
        for(unsigned tick=0;tick<6000 && !talk.finished();++tick) {
            if (const auto bound=talk.random_requested()) {
                if(draws<script.size() && *bound!=script[draws].first)
                    throw std::runtime_error("Rumor draw "+std::to_string(draws)+" has bound "+std::to_string(*bound));
                talk.SupplyRandom(draws<script.size()?script[draws].second:0);
                ++draws;
            }
            if(const auto cmd=talk.actor_command())
                if(!body.Request(*cmd)) throw std::runtime_error("Missing rumor action "+std::to_string(*cmd));
            if(!body.Advance()) throw std::runtime_error(body.error());
            unsigned buttons=0;
            if(talk.answer_interactive() && !previous) {
                const auto& labels=talk.answer_options();
                Check(asks<2 && labels.size()==2 && labels[0]!=labels[1],"Unexpected rumor question");
                if(talk.answer_cursor()==((answers>>asks)&1)) {
                    buttons=0x2000;
                    ++asks;
                } else buttons=0x40;
            }
            talk.Step(buttons,true,body.command_ready(),&font);
            previous=buttons;
            if(buttons==0x2000)
                Check(talk.last_answer()==int(1+((answers>>(asks-1))&1)),"Missed rumor response");
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(const auto pc=talk.ordinary_frontier()) throw std::runtime_error("Rumor boundary "+std::to_string(*pc));
            Check(!talk.word_entry_requested(),"Unexpected rumor editor");
            if(talk.message_revealed() && !talk.text().empty()) {
                for(const auto pc:site.last) if(talk.message_pc()==pc) {
                    Check(asks==2 && (!reaction || reaction==pc),"Rumor reactions overlapped");
                    reaction=pc;
                }
                const auto includes=[&](const std::string& value) {return talk.text().find(value)!=std::string_view::npos;};
                subject|=includes(*expected.first);
                statement|=includes(*expected.second);
                Check(!includes(*other.first) && !includes(*other.second),"Two rumor slots were mixed");
            }
        }
        Check(asks==2 && talk.finished() && talk.ordinary_source_return() &&
              !talk.ordinary_rejected(),"Incomplete rumor");
        if(!subject || !statement || draws<script.size() || reaction!=site.last[reply]) {
            std::cerr<<"Rumor "<<choice<<" intro "<<intro<<" variant "<<variant<<" reply "<<reply<<" heard "
                     <<subject<<" "<<statement<<" draws "<<draws<<" reaction "<<std::hex<<reaction<<std::dec<<'\n';
            throw std::runtime_error("Missing rumor pair or final reaction");
        }
        RoomRumors::Slots left{first,partial,second};
        left[choice*2]={};
        const auto exported=talk.rumors().SaveTable();
        Check(bytes(exported)==bytes(RoomRumors(left).SaveTable()),
              "Selected rumor was not consumed exactly once");
        RoomRumors restored;
        restored.RestoreSaveTable(exported);
        Check(restored.candidates()==1 && restored.Take(0)==other && !restored.candidates(),
              "Lost the remaining complete pair during export");
        RecordProgram(seen,*trace);
        ++paths;
    }
    std::cout<<"Actor "<<actor<<" rumors "<<std::hex<<site.entry<<std::dec<<" paths "<<paths
             <<" reactions 6 consumed "<<paths<<" partial refused 1\n";
}
