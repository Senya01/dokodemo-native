// An invitation for an already open place can teach another word. The
// eight-character editor and the destination's shorter title limit are
// independent. 870F reads the first group and defaults to eight.
struct InvitationRules {
    unsigned limit,types;
    bool accepts_existing;
};

InvitationRules WordRules(const gameplay::RoomVocabulary& dictionary,unsigned filter) {
    const auto terms=dictionary.PredicateGroup(filter,0);
    Check(terms.size()%3==0,"Incomplete invitation predicate");
    unsigned limit=8, types=0, gender_mask=0;
    for(std::size_t n=0;n<terms.size();n+=3) {
        const auto field=terms[n],op=terms[n+1],argument=terms[n+2];
        if(field==3 && op==5) limit=unsigned(argument);
        // 824A and 83DC set editor conditions. Matching a learned spelling
        // does not repeat the random word lookup's full filtering.
        if(!types && field==7 && (op==0 || op==8)) types=unsigned(argument);
        if(field==9) {
            if(!types) types=15;
            if(op==6 && (argument==1 || argument==2)) gender_mask=unsigned(argument);
        }
    }
    const auto category=dictionary.FieldInt(163,7);
    const auto gender=dictionary.FieldInt(163,9);
    Check(limit>=3 && limit<=8,"Unknown invitation length limit");
    // This first word is a person's name for Toro and food for the other
    // four companions. Only the former needs the name check in 8895.
    Check(category==1 || category==128,"Unexpected category of the first word");
    const bool type_matches=!types || (category&types);
    const bool name_matches=category!=1 || !gender_mask || (gender&16) || (gender&gender_mask);
    return {limit,types,type_matches && name_matches};
}

// A single class bypasses the general word menu. Its next screen
// depends on the qualifier in field 8 of the first predicate group.
std::vector<std::pair<int,int>> FixedAnswers(const gameplay::RoomVocabulary& dictionary,
                                             unsigned filter,unsigned types) {
    const auto terms=dictionary.PredicateGroup(filter,0);
    int qualifier=0;
    for(std::size_t n=0;n<terms.size();n+=3)
        if(terms[n]==8 && terms[n+1]==6) qualifier=terms[n+2];
    switch(types) {
    // Six built-in forms of address and the custom suffix editor.
    case 1: return std::vector<std::pair<int,int>>(7,{1,18});
    case 8: return std::vector<std::pair<int,int>>(7,{8,4});
    case 32:
        if(qualifier==64) return {{32,80},{32,96},{32,112}};
        if(!qualifier) return {{32,18},{32,34},{32,50}};
        break;
    case 64:
        if(qualifier==2) return {{64,6},{64,10},{64,18}};
        if(qualifier==4) return {{64,6}};
        if(qualifier==8192 || qualifier==16384) return {{64,qualifier|4096}};
        if(!qualifier) return {{64,32},{64,20480},{64,6},{64,1024},{64,2048},{64,1}};
        break;
    case 128: return {{128,2},{128,4},{128,1}};
    case 256: return {{256,0}};
    case 512: return {{512,2}};
    case 4096: return {{4096,2}};
    case 8192:
        if(qualifier==8) return {{8192,8}};
        if(!qualifier) return {{8192,2},{8192,8},{8192,1}};
        break;
    case 65536: return {{65536,0}};
    }
    throw std::runtime_error("Unknown fixed invitation qualifier");
}

// Each category list ends with an option to re-enter the word.
std::vector<std::pair<int,int>> OfferedClasses(const gameplay::RoomVocabulary& dictionary,
                                               unsigned types,unsigned secondary) {
    switch(types) {
    // An unrestricted invitation shares the ordinary lesson menu. Its
    // fourth row writes a different detail from a prompted description.
    case 0: return {{1,18},{4,6},{8,4},{8,26},{2,2},{32,18},{64,32},{128,2},{512,2},
                    {1024,4},{2048,2},{4096,10},{8192,2},{8192,8},{16384,0},{32768,24},
                    {65536,0},{131072,0}};
    case 0x0000f: return {{4,6},{1,18},{2,2},{8,4},{8,4}};
    case 0x00030:
        // The second condition can preselect part of the answer. Keep
        // opinion tests on fields 14 and 15 separate from field 8.
        if(secondary) {
            const auto terms=dictionary.PredicateGroup(secondary,0);
            if(terms.size()==3 && terms[0]==8 && terms[1]==6) {
                if(terms[2]==8) return {{32,26},{16,40}};
                if(terms[2]==16) return {{32,18},{16,17}};
                throw std::runtime_error("Unknown action qualifier");
            }
        }
        return {{32,18},{16,33}};
    case 0x00180: return {{128,2},{256,0}};
    case 0x00005: return {{1,18},{4,6}};
    case 0x07382: return {{128,2},{8192,2},{8192,8},{4096,10},{16384,0},{2,2},{512,2}};
    case 0x04002: return {{16384,0},{2,2}};
    case 0x40040: return {{64,32},{64,1024}};
    case 0x06000: return {{8192,2},{8192,8},{16384,0}};
    default:
        Check(!(types & (types-1)),"Unknown invitation category filter");
        return {};
    }
}

struct InvitationSave {
    gameplay::KscSaveValue dictionary,questions,counter;
    std::array<gameplay::KscSaveValue,3> history;
    std::array<gameplay::KscSaveValue,2> flags;

    explicit InvitationSave(const gameplay::RoomTalkState& owner):
        dictionary(owner.vocabulary().DictionarySaveTable()), questions(owner.vocabulary().QuestionSaveTable()),
        counter(owner.vocabulary().RelationGroupCounter()), history(owner.ContactHistoryTables()),
        flags(owner.ProgressFlagWords()) {}

    void Load(gameplay::RoomTalkState& room) const {
        room.vocabulary().RestoreSaveTables(dictionary,questions);
        room.vocabulary().RestoreRelationGroupCounter(counter);
        room.RestoreContactHistory(history,flags);
    }
};

enum class OfferResult { learn, retained_at_home, reuse, cancel };

template<typename Initialize>
void CheckKnownTrips(gameplay::RoomTalkState& owner,gameplay::ColdRoomActor& actor_body,
                     const recovered::PackageView& font,unsigned actor,const Initialize& initialize) {
    using namespace invitation_cases;
    recovered::RngNativeOwner stream;
    const auto tour=VisitAllPlaces(owner,actor_body,font,actor,stream);
    const InvitationSave saved(owner);
    const std::string first_word=tour.words.front();
    const std::string sample="\x82\xdd\x82\xbf\x82\xcc\x82\xb3\x82\xab\x82\xcc\x82\xbf\x82\xcb";
    const auto short_word=sample.substr(0,4);
    std::set<unsigned> seen;
    unsigned passed=0;
    for(unsigned period:{2u,4u}) {
        const auto pool=Familiar(actor,period);
        for(unsigned draw=0;draw<2048;++draw) {
            const auto before=stream;
            const auto id=pool.at(stream.NextC3234()%pool.size());
            if(!seen.insert(id).second) continue;
            unsigned kind=1;
            while(kind<19 && first[kind+1]<=id) ++kind;
            unsigned filter=0,secondary=0;
            std::string labels;
            // Each alternative gets the same pre-selection state and draw.
            const auto attempt=[&](std::vector<std::string> input,OfferResult expected,
                                   InvitationChoice* choice=nullptr) {
                gameplay::RoomTalkState room;
                gameplay::ColdRoomActor body;
                initialize(room,body,period,period==2?12:20);
                saved.Load(room);
                room.SetOutingEnvironment(false,false,period,0);
                auto rng=before;
                Check(room.SelectHomeInvitation(1,period,rng)==id &&
                      rng.Snapshot().seed==stream.Snapshot().seed,"Wrong known destination");
                auto& words=room.vocabulary();
                ReserveTourWords(room.vocabulary(),unsigned(tour.words.size()));
                const bool names=choice && choice->fixed && choice->count==8;
                const bool custom=choice && choice->uses_editor();
                auto typed=input;
                if(custom) {
                    if(choice->edit_again) typed.emplace_back("\x82\xbd\x82\xf1");
                    typed.emplace_back(choice->leave_blank?"":choice->edit_again?"\x82\xdb\x82\xf1":"\x82\xbd\x82\xf1");
                }
                const auto result=PlayInvitation(room,body,font,rng,id,actor,typed,false,choice);
                const bool reuse=expected==OfferResult::reuse;
                const bool cancel=expected==OfferResult::cancel;
                const bool away=expected==OfferResult::learn || reuse;
                const auto row=reuse?163u:177u;
                Check(result.arrived==away && result.row==(reuse || cancel?0u:177u) &&
                      result.answers && room.ProgressFlagWords()[1].word==tour.mask,
                      "Invalid invitation outcome");
                Check(words.FindWritten(first_word)==163 && words.FieldText(163,2)==first_word,
                      "First word lost during the repeat invitation");
                if(!cancel) {
                    Check(words.FindWritten(input.back())==int(row) && words.FieldText(row,2)==input.back(),
                          "Lost a word at the title limit");
                }
                if(reuse || cancel) Check(!words.HasField(177,1),"Existing word created a duplicate");
                if(away) {
                    const auto& d=room.outing_descriptor();
                    Check(d && d->kind==kind && d->word==row && d->destination==id &&
                          d->written==input.back() && (words.FieldInt(row,11)&4),
                          "Wrong invitation word");
                    if(!filter) { filter=d->primary_filter; secondary=d->secondary_filter; }
                    Check(filter==d->primary_filter && secondary==d->secondary_filter,"Invitation predicate changed");
                    DriveTravelMenu(room,body,font,rng,period,actor,{});
                } else {
                    constexpr unsigned farewell[]{0x7d5fa,0x5beec,0x9695,0xa60c,0x95a4};
                    Check(result.last==farewell[actor] && !room.contact_location().scene && !room.outing_descriptor(),
                          "An invitation that ended at home changed the scene");
                    if(!cancel) Check(!(words.FieldInt(row,11)&4),"Travel flag without a trip");
                }
                if(!choice) { ++passed; return; }
                Check(choice->confirmed && choice->site && (cancel || result.arrived),
                      "The chosen invitation category never reached its outcome");
                auto copy=words.WithSaveTables(words.DictionarySaveTable(),words.QuestionSaveTable());
                const auto type=copy.FieldInt(177,7),detail=copy.FieldInt(177,8);
                Check(copy.FindWritten(first_word)==163 && copy.FieldText(163,2)==first_word &&
                      !copy.HasField(178,1),"Restoring an outing lesson changed another word");
                if(cancel) {
                    Check(result.editors==2 && !copy.HasField(177,1) && copy.ReserveWord()==177,
                          "Back and cancel kept a word or lost its slot");
                } else {
                    Check(result.editors==choice->typed_words()+custom+choice->edit_again &&
                          copy.FindWritten(input.back())==177 &&
                          copy.FieldText(177,2)==input.back() && !(copy.FieldInt(177,11)&4),
                          "The word is missing or still marked away after restoring the home state");
                }
                if(names && !cancel) {
                    if(custom)
                        Check(choice->confirmations==choice->expected_confirmations(),
                              "Wrong number of custom address confirmations");
                    // All five scripts append the default honorific if the
                    // custom editor returns an empty ending.
                    const std::string suffix=!custom?choice->suffix:
                        choice->leave_blank?"\x82\xb3\x82\xf1":typed.back();
                    Check(copy.FieldText(177,13)==input.back()+suffix,
                          "Stored form of address differs from the invitation menu");
                } else if(choice->fixed) Check(copy.FieldText(177,13).empty(),"Unexpected name from the previous draft");
                Check(type==choice->type && detail==choice->detail,
                      "An invitation restored the wrong category or qualifier");
                Check(!choice->menu.empty(),"Missing category labels");
                if(labels.empty()) labels=choice->menu;
                Check(labels==choice->menu,"Category labels depend on the menu choice");
                if(choice->retry) {
                    Check(!cancel && choice->back_site==choice->site && copy.FindWritten(input.front())<0 &&
                          copy.ReserveWord()==178,"Replacing a word after Back changed its menu or used another slot");
                }
                if(custom && (choice->edit_again || choice->leave_blank)) {
                    std::cout<<"Address actor "<<actor<<" descriptor "<<id<<" retry "<<choice->retry
                             <<" change "<<choice->edit_again<<" clear "<<choice->leave_blank
                             <<" editors "<<result.editors<<" confirm "<<choice->confirmations
                             <<" answers "<<result.answers<<" away "<<result.arrived
                             <<" row "<<result.row<<" restored 1"<<std::endl;
                    return;
                }
                std::cout<<(choice->fixed?"Follow ":"Lesson ")<<(choice->retry?"retry actor ":"route actor ")<<actor
                         <<" descriptor "<<id<<" filter "<<filter
                         <<" extra "<<secondary<<" scene "<<kind<<" mask "<<WordRules(owner.vocabulary(),filter).types
                         <<" intro "<<choice->site<<" count "<<choice->count<<" pick "<<choice->answer
                         <<" editors "<<result.editors<<" answers "<<result.answers<<" away "<<result.arrived
                         <<" row "<<result.row<<" type "<<type<<" subtype "<<detail<<" restored 1"<<std::endl;
            };
            std::cout<<"Starting familiar actor "<<actor<<" descriptor "<<id<<std::endl;
            attempt({short_word},OfferResult::learn);
            const auto rules=WordRules(owner.vocabulary(),filter);
            const bool fixed=rules.types && !(rules.types & (rules.types-1));
            const auto classes=fixed?FixedAnswers(owner.vocabulary(),filter,rules.types):
                                     OfferedClasses(owner.vocabulary(),rules.types,secondary);
            if(!classes.empty()) {
                for(unsigned answer=0;answer<=classes.size();++answer) {
                    const auto [type,detail]=answer<classes.size()?classes[answer]:std::pair{0,0};
                    InvitationChoice choice{answer,unsigned(classes.size()+1),type,detail};
                    choice.fixed=fixed;
                    if(answer==classes.size()) {
                        attempt({short_word,""},OfferResult::cancel,&choice);
                        continue;
                    }
                    attempt({short_word},OfferResult::learn,&choice);
                    // Reopen the same list with a second word. The first
                    // draft must never become a separate dictionary entry.
                    InvitationChoice retry{answer,unsigned(classes.size()+1),type,detail};
                    retry.retry=true;
                    retry.fixed=fixed;
                    attempt({short_word,sample.substr(6,4)},OfferResult::learn,&retry);
                    if(choice.uses_editor()) {
                        for(bool after_back:{false,true}) for(bool change:{false,true}) for(bool blank:{false,true}) {
                            if(!change && !blank) continue;  // Already covered by the two paths above.
                            InvitationChoice form{answer,choice.count,type,detail};
                            form.fixed=true;
                            form.retry=after_back;
                            form.edit_again=change;
                            form.leave_blank=blank;
                            std::vector<std::string> input{short_word};
                            if(after_back) input.push_back(sample.substr(6,4));
                            attempt(input,OfferResult::learn,&form);
                        }
                    }
                }
                const auto* bytes=reinterpret_cast<const std::uint8_t*>(labels.data());
                std::cout<<(fixed?"Follow labels actor ":"Lesson labels actor ")<<actor<<" descriptor "<<id<<" count "<<classes.size()+1
                         <<" sha256 "<<dokodemo::core::sha256_hex(bytes,labels.size())<<std::endl;
            }
            attempt({sample.substr(0,2*rules.limit)},OfferResult::learn);
            if(rules.limit<8) attempt({sample.substr(0,2*rules.limit+2)},OfferResult::retained_at_home);
            if(rules.limit<7) attempt({sample},OfferResult::retained_at_home);
            if(rules.accepts_existing) {
                attempt({first_word},OfferResult::reuse);
            } else {
                attempt({first_word,""},OfferResult::cancel);
                attempt({first_word,short_word},OfferResult::learn);
            }
            std::cout<<"Familiar actor "<<actor<<" scene "<<kind<<" descriptor "<<id
                     <<" limit "<<rules.limit<<" reuse "<<rules.accepts_existing<<std::endl;
        }
    }
    Check(seen.size()==(actor==1 || actor==3?76u:77u),"Incomplete known invitation table");
    std::cout<<"Familiar actor "<<actor<<" covered "<<seen.size()<<" offers in "<<passed<<" paths"<<std::endl;
}
