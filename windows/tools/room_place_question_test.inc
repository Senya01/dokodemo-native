// The last 100 draws are excluded. Look up an entry only in a copy of
// the current pool, then let the ordinary controller consume the rank.
unsigned PlaceRank(const gameplay::RoomTalkState& talk,unsigned topic) {
    const auto& pool=talk.fallback_list();
    for(unsigned rank=0;rank<pool.CandidateCount();++rank) {
        auto check=pool;
        if(check.Consume(rank)==topic) return rank;
    }
    throw std::runtime_error("Place topic still excluded");
}

// Teach two places, classify them in the city/country conversation,
// then carry the returned actor and dictionary to three fresh comparisons.
void CheckKaeruPlaces(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                      const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned question=0x1445c;
    struct Comparison {
        unsigned rank,topic,city,country,city_pc,country_pc;
    };
    constexpr Comparison comparisons[]{
        {535,0x151e9,0x3e5a,0x3e75,0x152df,0x1536c},
        {531,0x15c39,0x3f6e,0x3f83,0x15d4e,0x15e0d},
        {530,0x15ec6,0x3faa,0x3fc5,0x15fd1,0x1606a},
    };
    for(unsigned reverse:{0u,1u}) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        const auto intro=talk_sweep::Track(state->talk,true);
        unsigned taught=0;
        for(unsigned n=0;n<2;++n) {
            taught+=capacity_test::Lesson(state->talk,state->body,font,n,163+n,false,7);
            const auto& words=state->talk.vocabulary();
            Check(words.FieldInt(163+n,7)==64 && words.FieldInt(163+n,8)==32,
                  "The place already had an urban or rural classification");
        }
        Check(taught==10,"Missing place lesson answers");
        RepeatForTraits(state->talk,state->body,font,4,2,1);
        RecordProgram(seen,*intro);
        Counts totals;
        for(unsigned n=0;n<2;++n) {
            const unsigned choice=n^reverse;
            const auto trace=talk_sweep::Track(state->talk,true);
            Paths path{Draws::zero,false,false};
            TopicProbe visit;
            visit.draws[0x92a4]={2,n,0,talk_sweep::Kind::lookup};
            auto next=std::make_unique<ReturnedVisit>();
            RunPath(state->talk,state->body,font,4,state->talk.fallback_list().CandidateCount(),
                    PlaceRank(state->talk,question),question,path,{choice},totals,nullptr,next.get(),&visit);
            const auto& name=visit.operands.at(0x144bd);
            const auto& words=next->talk.vocabulary();
            Check(visit.draws.at(0x92a4).used==1 &&
                  name.size()==1 && name[0].field==1 && name[0].row==int(163+n) &&
                  visit.options.size()==1 && visit.options[0].size()==2 &&
                  visit.messages.count(choice?0x14685:0x145b7) &&
                  words.FieldInt(163+n,8)==(choice?160:96),"Wrong place or city/country answer");
            state=std::move(next);
            RecordProgram(seen,*trace);
            if(!n) {
                unsigned draws=0;
                Counts between;
                while(draws<100) {
                    auto pool=state->talk.fallback_list();
                    const auto previous=HistoryCursor(pool);
                    const auto count=pool.CandidateCount();
                    const auto selected=pool.Consume(0);
                    Check(selected!=question,"Place question repeated before its expiry");
                    Paths ordinary{Draws::zero,false,false};
                    auto returned=std::make_unique<ReturnedVisit>();
                    RunPath(state->talk,state->body,font,4,count,0,selected,ordinary,{},between,nullptr,returned.get());
                    state=std::move(returned);
                    const auto cursor=HistoryCursor(state->talk.fallback_list());
                    draws+=(cursor+100-previous)%100;
                }
                Check(draws==100 && between.runs==99 && between.retried==1 && between.direct==98,
                      "Incomplete interval between classifications");
                std::cout<<"Kaeru gap draws "<<draws<<" returns "<<between.runs<<" retries "<<between.retried<<'\n';
            }
        }
        const auto& words=state->talk.vocabulary();
        const int city=163+reverse,country=164-reverse;
        Check(totals.direct==2 && totals.accepted==2 && words.FieldText(city,1)!=words.FieldText(country,1),
              "Missing pair of separate places");
        unsigned returned=0;
        for(const auto& item:comparisons) {
            Check(words.MatchesPredicate(city,item.city) && !words.MatchesPredicate(city,item.country) &&
                  words.MatchesPredicate(country,item.country) && !words.MatchesPredicate(country,item.city),
                  "Missing or overlapping place predicates");
            TopicProbe visit;
            auto original=base.fallback_list();
            Check(original.Consume(item.rank)==item.topic,"Wrong initial comparison rank");
            CheckProfileTopic(state->talk,state->body,font,4,PlaceRank(state->talk,item.topic),
                              item.topic,{},visit,{},seen);
            const auto expect=[&](unsigned site,int row,unsigned local) {
                visit.Expect(site,std::string(words.FieldText(row,1)));
                const auto& fields=visit.operands.at(site);
                Check(std::count_if(fields.begin(),fields.end(),[&](const auto& operand) {
                    return operand.row==row && operand.local==local && operand.field==1;
                })==1,"Kaeru confused the two places");
            };
            expect(item.city_pc,city,1);
            expect(item.country_pc,country,4);
            ++returned;
        }
        std::cout<<"Kaeru places city "<<city<<" country "<<country<<" lesson answers "<<taught
                 <<" classifications "<<totals.direct<<" comparisons "<<returned<<'\n';
    }
}
