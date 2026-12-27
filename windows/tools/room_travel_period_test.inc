template<typename Initialize>
void CheckTravelPeriods(gameplay::RoomTalkState& owner,gameplay::ColdRoomActor& actor_body,
                        const recovered::PackageView& font,unsigned actor,const Initialize& initialize) {
    recovered::RngNativeOwner rng;
    const auto [words,earned,flags]=VisitAllPlaces(owner,actor_body,font,actor,rng);
    TravelWindow menu;
    menu.places=earned;
    menu.places.emplace_back("",invitation_cases::initial[actor]);
    const auto dictionary=owner.vocabulary().DictionarySaveTable();
    const auto questions=owner.vocabulary().QuestionSaveTable();
    for(unsigned season=0;season<7;++season) {
        const int month=season?int(season):12;
        Check(gameplay::RoomSolarSeason(month,19)==season,"Wrong season in trip check");
        for(unsigned slot=0;slot<6;++slot) {
            const unsigned period=solar_test::periods[slot];
            const unsigned first=solar_test::starts[season][slot];
            const unsigned last=solar_test::starts[season][slot+1]-1;
            for(unsigned minute:{first,last}) {
                const int hour=int(minute/60),part=int(minute%60);
                const auto actual=gameplay::RoomPeriod(season,hour,part);
                Check(actual==period,"Wrong period at travel boundary");
                gameplay::RoomTalkState talk;
                gameplay::ColdRoomActor body;
                initialize(talk,body,actual,hour);
                auto& vocab=talk.vocabulary();
                vocab.RestoreSaveTables(dictionary,questions);
                vocab.RestoreRelationGroupCounter(owner.vocabulary().RelationGroupCounter());
                talk.RestoreContactHistory(owner.ContactHistoryTables(),owner.ProgressFlagWords());
                talk.SetCalendarMinute(recovered::CalendarScalar7C660(
                    recovered::CalendarRecord689B8({2026,month,19,hour,part})));
                talk.SetOutingEnvironment(false,false,actual,0);
                menu.eligible.clear();
                menu.offered=menu.labels=0;
                VisitList remaining;
                unsigned mask=0;
                for(const auto& place:menu.places) {
                    if(!(invitation_cases::open[place.second]&(1u<<period))) continue;
                    Check(menu.eligible.insert(place.second).second,"Duplicate eligible destination");
                    mask|=1u<<place.second;
                    remaining.push_back(place);
                }
                std::vector<unsigned> entries;
                unsigned menus=0,cancels=0,visited=0;
                while(!remaining.empty() && menus<256) {
                    ++menus;
                    const auto scene=DriveTravelMenu(talk,body,font,rng,actual,actor,remaining,&menu);
                    if(!scene) {
                        ++cancels;
                        continue;
                    }
                    const auto used=std::find_if(remaining.begin(),remaining.end(),
                                                 [&](const auto& pair){return pair.second==scene;});
                    const auto& d=talk.outing_descriptor();
                    Check(used!=remaining.end() && d && d->kind==scene &&
                          d->label==menu.selection && (d->destination==36)==(d->label==TravelWindow::pool) &&
                          d->written==vocab.DisplayName(d->word) && (vocab.FieldInt(d->word,11)&4),
                          "Destination changed after selection");
                    visited|=1u<<scene;
                    entries.push_back(d->destination);
                    remaining.erase(used);
                    DriveTravelMenu(talk,body,font,rng,actual,actor,{});
                }
                Check(visited==mask && remaining.empty() && menus==cancels+menu.eligible.size() &&
                      menu.offered==3*menus && talk.ProgressFlagWords()[1].word==flags,
                      "Incomplete trip or changed unlock flags");
                for(unsigned i=0;i<words.size();++i)
                    Check(vocab.FieldText(163+i,1)==words[i] && vocab.FieldText(163+i,2)==words[i] &&
                          !(vocab.FieldInt(163+i,11)&4),"Trip changed a word or left its away flag set");
                std::cout<<"Travel period actor "<<actor<<" season "<<season<<" phase "<<period
                         <<" minute "<<minute<<" visits "<<menu.eligible.size()<<" scenes "<<visited
                         <<" menus "<<menus<<" cancelled "<<cancels<<" offered "<<menu.offered
                         <<" labels "<<menu.labels<<" route";
                for(const auto id:entries) std::cout<<' '<<id;
                std::cout<<std::endl;
            }
        }
    }
}
