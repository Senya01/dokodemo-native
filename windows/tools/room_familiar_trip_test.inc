// An invitation for an already open place can teach another word. The
// eight-character editor and the destination's shorter title limit are
// independent. 870F reads the first group and defaults to eight.
struct InvitationRules {
    unsigned limit;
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
    return {limit,type_matches && name_matches};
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
            unsigned filter=0;
            // Each alternative gets the same pre-selection state and draw.
            const auto attempt=[&](std::vector<std::string> input,OfferResult expected) {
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
                const auto result=PlayInvitation(room,body,font,rng,id,actor,input);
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
                    if(!filter) filter=d->primary_filter;
                    Check(filter==d->primary_filter,"Invitation predicate changed");
                    DriveTravelMenu(room,body,font,rng,period,actor,{});
                } else {
                    constexpr unsigned farewell[]{0x7d5fa,0x5beec,0x9695,0xa60c,0x95a4};
                    Check(result.last==farewell[actor] && !room.contact_location().scene && !room.outing_descriptor(),
                          "An invitation that ended at home changed the scene");
                    if(!cancel) Check(!(words.FieldInt(row,11)&4),"Travel flag without a trip");
                }
                ++passed;
            };
            std::cout<<"Starting familiar actor "<<actor<<" descriptor "<<id<<std::endl;
            attempt({short_word},OfferResult::learn);
            const auto rules=WordRules(owner.vocabulary(),filter);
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
