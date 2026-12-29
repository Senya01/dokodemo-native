#include "gameplay/room_activity_event.h"

// The test reads the actor's released descriptor order separately from RoomMessages.
// It uses the public word owner as the reference for each individual 128C call.
namespace calendar_diary_checks {
using namespace dokodemo::gameplay;
using dokodemo::recovered::RngNativeOwner;

struct Entry {
    unsigned key;
    std::array<unsigned,2> filter;
    std::array<std::string,2> fallback;
    std::string text;
};

struct Catalog {
    std::array<unsigned,2> preferred;
    std::vector<Entry> rows;
    std::array<std::vector<unsigned>,5> friends;
};

Catalog ReadCatalog(const std::filesystem::path& media,unsigned actor) {
    constexpr const char* names[]{"neko","robo","usagi","inu","kaeru"};
    constexpr unsigned counts[]{135,136,136,138,135};
    constexpr unsigned dates[]{0x101,0x214,0x303,0x505,0x707,0x1225,0};
    constexpr unsigned months[]{4,6,8,0x10,0x11,2};
    std::ifstream in(media/(std::string(names[actor])+"-diary.bin"),std::ios::binary);
    const auto number=[&](unsigned size) {
        unsigned result=0;
        for(unsigned i=0;i<size;++i) {
            const int c=in.get();
            Require(c>=0,"Truncated calendar diary catalog");
            result|=unsigned(c)<<(8*i);
        }
        return result;
    };
    const auto string=[&] {
        std::string value(number(2),'\0');
        Require(bool(in.read(value.data(),value.size())),"Truncated calendar diary text");
        return value;
    };
    Require(number(4)==0x314d4452 && number(2)==actor && number(2)==counts[actor],
            "Unexpected calendar diary actor or count");
    Catalog catalog;
    catalog.preferred={number(2),number(2)};
    for(unsigned i=0;i<counts[actor];++i) {
        Entry row{number(4),{number(2),number(2)},{string(),string()},string()};
        if(i<7) Require(row.key==(0x400000|dates[i]),"Fixed diary date changed");
        if(i>=13 && i<47) {
            const unsigned peer=row.key&15;
            Require(peer<5 && row.key==(0x300000|(actor<<4)|peer),"Invalid friend diary key");
            catalog.friends[peer].push_back(i);
        }
        if(i>=47 && i<53) Require(row.key==(0x200000|months[i-47]),"Monthly diary key changed");
        if(i>=53 && i<counts[actor]-5) Require(row.key==0x100000,"Ordinary diary key changed");
        catalog.rows.push_back(std::move(row));
    }
    Require(in.peek()==std::char_traits<char>::eof(),"Unexpected diary catalog tail");
    return catalog;
}

bool Same(const KscSaveValue& a,const KscSaveValue& b) {
    if(a.word!=b.word || a.text!=b.text || a.children.size()!=b.children.size()) return false;
    for(std::size_t i=0;i<a.children.size();++i)
        if(!Same(a.children[i],b.children[i])) return false;
    return true;
}

std::uint64_t Seed(const RngNativeOwner& rng) { return rng.Snapshot().seed; }

void SetFriend(RoomMessages& messages,unsigned actor) {
    // Restore the exact G44C8[4..6] shape produced by A083. Tagged zero is Toro.
    auto table=messages.SaveTable();
    auto& cells=table.children.at(0).children;
    cells.at(4).word=0x20000000|actor;
    cells.at(5)={0x60000000,"MINA",{}};
    cells.at(6)={0x60000000,"KUMA",{}};
    messages.RestoreSaveTable(table);
}

struct Coverage {
    unsigned fixed=0, friends=0, monthly=0, ordinary=0;
    unsigned preferred=0, dropped=0, matches=0, fallback=0, silent=0;
};

std::string ExpectedText(const Catalog& source,unsigned id,RoomVocabulary& dictionary,
                         RngNativeOwner& rng,Coverage& counts) {
    const auto& row=source.rows.at(id);
    std::string text=row.text;
    const auto replace=[&](std::string_view key,std::string_view value) {
        for(auto p=text.find(key);p!=text.npos;p=text.find(key,p+value.size()))
            text.replace(p,key.size(),value);
    };
    for(unsigned slot=0;slot<2;++slot) {
        if(!row.filter[slot]) continue;
        const auto token=slot?"$_W2":"$_W1";
        if(text.find(token)==text.npos) ++counts.silent;
        const bool prefer=rng.NextC3234()%100>=25;
        if(prefer) ++counts.preferred; else ++counts.dropped;
        const unsigned n=dictionary.Candidates(row.filter[slot],prefer?source.preferred[slot]:0,true);
        const int word=dictionary.FinishLookup(n?rng.NextC3234()%n:0);
        if(n) {
            ++counts.matches;
            Require(word>=0,"Word selection failed despite an available candidate");
            const auto index=unsigned(word);
            replace(token,dictionary.FieldText(index,dictionary.HasField(index,13)?13:1));
        } else {
            ++counts.fallback;
            Require(word==-1,"Empty diary lookup selected a word");
            replace(token,row.fallback[slot]);
        }
    }
    replace("$_ME","POKO");
    replace("$_YOU","AKI");
    replace("$_FME","KUMA");
    replace("$_FYOU","MINA");
    return text;
}

void CheckRefusal(RoomMessages& messages,unsigned date,const RoomMessages::DiaryContext& context) {
    const auto saved=messages.SaveTable();
    const auto used=messages.UsedDescriptorsSaveTable();
    const auto seed=Seed(context.rng);
    std::array<bool,138> flags{};
    for(unsigned i=0;i<flags.size();++i) flags[i]=messages.DescriptorUsed(i);
    Require(!messages.SelectCalendarDiary(date,context) && Seed(context.rng)==seed &&
            Same(saved,messages.SaveTable()) && Same(used,messages.UsedDescriptorsSaveTable()),
            "Refused calendar selection changed staging, saved flags or RNG");
    for(unsigned i=0;i<flags.size();++i)
        Require(flags[i]==messages.DescriptorUsed(i),"Refused selection changed a live descriptor flag");
}

unsigned Minute(int month,int day) {
    return dokodemo::recovered::CalendarScalar7C660(
        dokodemo::recovered::CalendarRecord689B8({2026,month,day,14,30}));
}

void Sweep(const Catalog& source,RoomMessages messages,RoomVocabulary words,Coverage& counts) {
    RngNativeOwner rng;
    rng.ImportCurrentState64(0,1,"calendar diary order");
    auto expected=rng;
    auto reference=words;
    const RoomMessages::DiaryContext context{words,rng,"POKO","AKI",{}};
    std::set<unsigned> seen;
    const auto visit=[&](int month,int day,std::vector<unsigned> available,int peer=-1) {
        Require(!available.empty(),"Missing calendar diary family");
        const auto minute=Minute(month,day);
        const auto date=dokodemo::recovered::CalendarBcdDate68FE0(int(minute));
        words.SetCalendarMinute(minute);
        reference.SetCalendarMinute(minute);
        while(!available.empty()) {
            messages.Clear();
            if(peer>=0) SetFriend(messages,unsigned(peer));
            words.BeginConversation();
            reference.BeginConversation();
            auto table=messages.SaveTable();
            auto& cells=table.children.at(0).children;
            const auto pick=expected.NextC3234()%available.size();
            const auto id=available[pick];
            available.erase(available.begin()+pick);
            const auto priority=source.rows.at(id).key&0xf00000;
            const auto text=ExpectedText(source,id,reference,expected,counts);
            cells.at(1).word=0x20000000|id;
            cells.at(2)={0x60000000,text,{}};
            cells.at(3).word=0x20000000|priority;
            const auto selected=messages.SelectCalendarDiary(date,context);
            if(!selected || *selected!=id || Seed(rng)!=Seed(expected) || !Same(table,messages.SaveTable()) ||
               text.empty() || text.find("$_")!=text.npos || !seen.insert(id).second)
                throw std::runtime_error("Calendar diary selection, text or RNG mismatch at descriptor "+
                                         std::to_string(id));
            if(priority==0x400000) ++counts.fixed;
            if(priority==0x300000) ++counts.friends;
            if(priority==0x200000) ++counts.monthly;
            if(priority==0x100000) ++counts.ordinary;
            // Each calendar call has to reject an equal-priority replacement.
            CheckRefusal(messages,date,context);
        }
    };
    // Birthdays share the same exact-key selector as fixed holidays. Seed zero
    // picks holiday 0, leaving the birthday as a singleton that still draws.
    visit(1,1,{0,6});
    visit(2,14,{1});
    visit(3,3,{2});
    visit(5,5,{3});
    visit(7,7,{4});
    visit(12,25,{5});
    // April 9 also qualifies for the monthly branch. All five distinct
    // meeting keys must win while there are matching unused descriptors.
    for(unsigned peer=0;peer<5;++peer) visit(4,9,source.friends[peer],int(peer));
    constexpr int months[]{4,6,8,10,11,2};
    for(unsigned i=0;i<6;++i) visit(months[i],9,{47+i});
    std::vector<unsigned> ordinary;
    for(unsigned id=53;id<source.rows.size()-5;++id) ordinary.push_back(id);
    visit(1,2,std::move(ordinary));
    Require(seen.size()+11==source.rows.size(),"Calendar diary coverage omitted a descriptor");
    Require(Same(reference.DictionarySaveTable(),words.DictionarySaveTable()),
            "Diary word marks, times or usage counts diverged from the script lookups");

    messages.PrepareUsedDescriptorsForSave();
    const auto flags=messages.UsedDescriptorsSaveTable();
    std::array<unsigned,5> packed{};
    for(const auto id:seen) packed[id/28]|=0x20000000|(1u<<(id%28));
    for(unsigned k=0;k<packed.size();++k)
        Require(flags.children.at(0).children.at(k).word==packed[k],"Incorrect 28-bit diary history");
    messages.ResetActor();
    messages.RestoreUsedDescriptors(flags);
    for(unsigned i=0;i<138;++i)
        Require(messages.DescriptorUsed(i)==(seen.count(i)!=0),"Wrong restored diary history");
    SetFriend(messages,0);
    // All four passes miss, including the holiday, a present peer and February.
    CheckRefusal(messages,0x260214,context);
    Require(Same(reference.DictionarySaveTable(),words.DictionarySaveTable()),
            "Exhaustion changed the vocabulary");
}

void Competition(const Catalog& source,RoomMessages messages,RoomVocabulary words) {
    RngNativeOwner rng;
    rng.ImportCurrentState64(1,1,"calendar diary birthday tie");
    const RoomMessages::DiaryContext context{words,rng,"POKO","AKI",{}};
    const auto select=[&](unsigned date) {
        const auto id=messages.SelectCalendarDiary(date,context);
        Require(id && messages.DescriptorUsed(*id),"Missing priority replacement");
        return *id;
    };
    Require(select(0x260101)==6,"Odd tie draw did not pick the birthday");
    messages.ResetActor();
    auto blocked=messages.SaveTable();
    blocked.children.at(0).children.at(0).word=0x10000001;
    messages.RestoreSaveTable(blocked);
    Require(!messages.NeedsCalendarSelection(),"A496 ignored the first staging field");
    CheckRefusal(messages,0x260101,context);
    messages.Clear();

    const unsigned low=select(0x260102);
    Require(low>=53 && low<source.rows.size()-5,"Missing fallback competition entry");
    Require(select(0x260409)==47 && !messages.DescriptorUsed(low),"Monthly replacement did not release its predecessor");
    CheckRefusal(messages,0x260609,context);
    SetFriend(messages,0);
    const auto peer=select(0x260409);
    const auto& group=source.friends[0];
    Require(std::find(group.begin(),group.end(),peer)!=group.end() && !messages.DescriptorUsed(47),
            "Meeting with actor zero did not replace the month");
    CheckRefusal(messages,0x260409,context);
    Require(select(0x260214)==1 && !messages.DescriptorUsed(peer),"Fixed date did not replace the meeting");
    CheckRefusal(messages,0x261225,context);

    // G59CE keeps previously saved bits even if the script later releases the live row.
    messages.PrepareUsedDescriptorsForSave();
    Require(messages.RecordScheduledDiary(8,source.rows.at(8).text,0x700000,context) &&
            !messages.DescriptorUsed(1) && messages.DescriptorUsed(8),"Farewell did not replace a date");
    const auto before=messages.SaveTable();
    const auto seed=Seed(rng);
    Require(!messages.RecordScheduledDiary(9,source.rows.at(9).text,0xa00000,context) &&
            Same(before,messages.SaveTable()) && Seed(rng)==seed && !messages.DescriptorUsed(9),
            "A168 failed to lock a high-priority record");
    CheckRefusal(messages,0x261225,context);
    messages.PrepareUsedDescriptorsForSave();
    const auto saved=messages.UsedDescriptorsSaveTable();
    Require(saved.children.at(0).children.at(0).word==0x20000102,"Previously saved diary bit was lost");
    messages.ResetActor();
    messages.RestoreSaveTable(before);
    messages.RestoreUsedDescriptors(saved);
    Require(Same(before,messages.SaveTable()) && messages.DescriptorUsed(1) && messages.DescriptorUsed(8),
            "Restored staging and descriptor history do not agree");
    CheckRefusal(messages,0x261225,context);
}

void Counter(const std::filesystem::path& media,const AcceptedProfile& profile,
             const RoomMessages& clean,RoomVocabulary words) {
    RoomActivityEvent event;
    std::string error;
    Require(event.Load(media,profile.packed_birthday,error,RoomTopicTable::Actor(profile.actor)),
            "Cannot load the calendar diary contact owner");
    event.messages()=clean;
    const auto start=Minute(5,5);
    event.StartActorScript(start);
    event.FinishIntroduction(start);
    event.ResetMessageDay(start);
    const auto initial=event.total_contacts();
    RngNativeOwner rng;
    rng.ImportCurrentState64(7,1,"calendar diary contact timer");
    unsigned calls=0;
    event.BindDiarySelection([&](std::uint32_t now,RngNativeOwner& live) {
        Require(&live==&rng && !calls && now==start+9,"Unexpected diary timer, RNG owner or repeat");
        ++calls;
        words.SetCalendarMinute(now);
        const auto date=dokodemo::recovered::CalendarBcdDate68FE0(int(now));
        const auto id=event.messages().SelectCalendarDiary(date,{words,live,"POKO","AKI",{}});
        Require(id && *id==3,"May 5 contact did not reach its calendar diary");
    });
    const auto check_counter=[&](unsigned count,unsigned stamp) {
        const auto table=event.MessageCounterSaveTable();
        const auto& cells=table.children.at(0).children;
        Require(cells.at(0).word==(0x20000000|count) && cells.at(1).word==0x2000000a &&
                cells.at(2).word==0x2000000a && cells.at(3).word==(0x30000000|stamp),
                "Wrong diary counter or reset time");
    };
    Require(!event.FinishExternalContact(start+8,false,&rng),"Uncounted diary contact failed");
    for(unsigned i=0;i<10;++i)
        Require(!event.FinishExternalContact(start+9,true,&rng),"Unexpected early diary frontier");
    check_counter(10,start);
    Require(!calls && Seed(rng)==7 && event.total_contacts()==initial+10,"Early diary draw or spurious contact");
    // At the same deadline, absent owners must report the original actor's
    // selector. These copies cannot retire the live contact or consume its RNG.
    constexpr unsigned selectors[]{0xa366,0xae44,0xa2a2,0xaf9d,0xac6e};
    auto missing_owner=event;
    missing_owner.BindDiarySelection({});
    auto missing_rng=event;
    Require(missing_owner.FinishExternalContact(start+9,true,&rng)==selectors[profile.actor] &&
            missing_rng.FinishExternalContact(start+9,true)==selectors[profile.actor] &&
            !calls && Seed(rng)==7 && Same(clean.SaveTable(),missing_owner.messages().SaveTable()) &&
            Same(clean.SaveTable(),missing_rng.messages().SaveTable()),"Missing calendar input reported success");
    // Contact 11 shortens the required interval from ten minutes to eight.
    Require(!event.RecordVisitorContact(start+9,&rng) && calls==1,"Excess contacts did not trigger a diary");
    check_counter(0,start+9);
    const auto before=event.messages().SaveTable();
    const auto seed=Seed(rng);
    for(unsigned i=0;i<10;++i)
        Require(!event.FinishExternalContact(start+19,true,&rng),"Blocked calendar cleanup failed");
    check_counter(0,start+19);
    Require(calls==1 && Seed(rng)==seed && event.total_contacts()==initial+21 &&
            Same(before,event.messages().SaveTable()),"A refused selector skipped the reset or replaced today's entry");
    event.ResetMessageDay(start+1440);
    check_counter(0,start+1440);
    Require(event.messages().DescriptorUsed(3) && Same(clean.SaveTable(),event.messages().SaveTable()),
            "Day change lost history or retained the previous staging row");
}
// Start from a freshly accepted profile. Do not select a topic or change the
// clock between contacts. The birthday and New Year share the same date.
int NewYearContacts(const std::filesystem::path& game,unsigned actor) {
    Require(actor<5,"Unknown companion for the calendar");
    const RetailSaveProfile::Calendar calendar{0,0,30,14,1,1,2026};
    ProfileText nickname,player,phone;
    Require(nickname.Assign("POKO") && player.Assign("AKI") && phone.Assign("123"),
            "Cannot initialize the birthday profile");
    const auto profile=AdoptProfile(actor,nickname,player,2,1980,1,1,1,phone,calendar);
    constexpr unsigned confirm=0x2000,back=0x4000;
    constexpr unsigned birthday[]{0x7d9cf,0x5c2f6,0x52bd2,0x5733b,0x58561};
    constexpr unsigned holiday[]{0x7db60,0x5c3ce,0x533d5,0x57477,0x585e5};
    constexpr unsigned birthday_line[]{0x7da19,0x5c317,0x52bf3,0x57367,0x58582};
    constexpr unsigned holiday_line[]{0x7db81,0x5c3da,0x5343c,0x5747f,0x585ed};
    const auto font=RoomFont(game);
    std::vector<std::uint8_t> vram(2*1024*1024);
    PostProfile room;
    std::string error;
    if(!room.Load(game,profile,calendar,error)) throw std::runtime_error(error);
    RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(3,1,"New Year and birthday in the room");
    unsigned frame=0,previous=0;
    const auto step=[&](unsigned held=0) {
        if(!room.Draw(vram,(frame++%2)*surface,held,&font,&rng,&calendar))
            throw std::runtime_error("January actor "+std::to_string(actor)+" at "+
                std::to_string(frame)+" "+room.last_error());
        previous=held;
    };
    bool accepted=false,closed=false;
    for(unsigned ticks=0;ticks<6500 && !room.introduction_finished();++ticks) {
        const auto before=room.conversation_snapshot();
        unsigned held=0;
        if(!previous && !accepted && before.invitation_ready) { held=confirm; accepted=true; }
        else if(!previous && before.option_count) held=confirm;
        else if(!previous && !closed && room.inventory_snapshot().list_ready) { held=back; closed=true; }
        step(held);
    }
    std::cout<<"January intro "<<actor<<" invited "<<accepted<<" closed "<<closed<<" frame "<<frame<<std::endl;
    Require(accepted && closed && room.introduction_finished(),"No introduction before two calendar contacts");
    unsigned seen=0;
    for(unsigned i=0;i<2;++i) {
        for(unsigned tick=0;tick<3300 && !room.activity_snapshot().pause_ticks;++tick) step();
        const auto prior=room.activity_snapshot();
        Require(prior.started_command && prior.pause_ticks,"No autonomous turn before the calendar");
        const auto serial=room.conversation_snapshot().serial+1;
        step();
        step(confirm);
        unsigned selected=0,offers=0,anchor=0;
        bool answered=false;
        std::set<unsigned> sites;
        for(unsigned ticks=0;ticks<10000;++ticks) {
            const auto view=room.conversation_snapshot();
            // The input edge is consumed on a subsequent update. The previous
            // conversation remains visible in snapshots until then.
            if(view.serial<serial) { step(); continue; }
            Require(view.serial==serial,"January contact crossed a second invitation");
            if(view.boundary_pc) throw std::runtime_error("January boundary "+std::to_string(view.boundary_pc));
            if(view.topic_pc) {
                if(!selected) selected=view.topic_pc;
                Require(selected==view.topic_pc,"A different topic replaced the calendar selection");
                const auto line=selected==birthday[actor]?birthday_line[actor]:holiday_line[actor];
                if(view.message_revealed && !view.displayed_lines.empty() && view.message_pc) {
                    sites.insert(view.message_pc);
                    if(!anchor && view.message_pc==line) {
                        Require(Visible(vram,((frame-1)%2)*surface).visible>0,"Blank calendar frame");
                        anchor=line;
                    }
                }
            }
            if(view.completed) break;
            if(!view.option_count) answered=false;
            const bool press=!previous && view.option_count && !answered;
            if(press) {answered=true; ++offers;}
            step(press?confirm:0);
        }
        const auto done=room.conversation_snapshot();
        Require(done.completed && done.serial==serial && anchor && (!offers || done.chosen_option==1),
                "Missing calendar line, first reply or own return");
        const unsigned bit=selected==birthday[actor]?1:selected==holiday[actor]?2:0;
        Require(bit && !(seen&bit),"Calendar selected a repeated or unrelated topic");
        seen|=bit;
        for(unsigned tick=0;tick<2300;++tick) {
            const auto next=room.activity_snapshot();
            if(next.serial>prior.serial && next.started_command) break;
            step();
        }
        const auto next=room.activity_snapshot();
        Require(next.serial>prior.serial && next.started_command,"No return from the calendar to an activity");
        std::cout<<"January contact "<<actor<<" serial "<<serial<<" topic "<<selected<<" line "<<anchor<<" shown "<<sites.size()
                 <<" replies "<<offers<<" next "<<*next.started_command<<" frame "<<frame<<std::endl;
    }
    Require(seen==3,"Missing the birthday or the holiday");
    return 0;
}

} // namespace calendar_diary_checks

void CalendarDiaryTests(const std::filesystem::path& game) {
    using namespace dokodemo::gameplay;
    using namespace calendar_diary_checks;
    const auto media=game/"assets/game/post-profile";
    const RetailSaveProfile::Calendar calendar{0,0,30,14,1,1,2026};
    ProfileText nickname,player,phone;
    Require(nickname.Assign("POKO") && player.Assign("AKI") && phone.Assign("123"),
            "Cannot initialize the calendar diary profile");
    Coverage counts;
    for(unsigned actor=0;actor<5;++actor) {
        const auto source=ReadCatalog(media,actor);
        const auto profile=AdoptProfile(actor,nickname,player,2,1980,1,1,1,phone,calendar);
        RoomVocabulary words;
        RoomMessages messages;
        std::string error;
        Require(words.Load(media,profile,error),"Cannot load actor vocabulary for calendar diary");
        words.SetCalendarMinute(Minute(1,1));
        RngNativeOwner rng;
        rng.ImportCurrentState64(1,actor+1,"calendar diary actor initialization");
        words.StartActorScript(0,&rng);
        Require(!messages.LoadDiary(media,actor,profile.packed_birthday,RoomVocabulary{},error),
                "Diary accepted a missing dictionary");
        Require(messages.LoadDiary(media,actor,profile.packed_birthday,words,error),
                "Cannot load calendar diary descriptors");
        const auto previous=counts.fixed+counts.friends+counts.monthly+counts.ordinary;
        Sweep(source,messages,words,counts);
        const auto covered=counts.fixed+counts.friends+counts.monthly+counts.ordinary-previous;
        Require(covered+11==source.rows.size(),"Wrong calendar diary actor coverage");
        Competition(source,messages,words);
        Counter(media,profile,messages,words);

        const auto leap=AdoptProfile(actor,nickname,player,2,1988,2,29,1,phone,calendar);
        Require(messages.LoadDiary(media,actor,leap.packed_birthday,words,error),
                "Cannot reload the birthday descriptor");
        words.SetCalendarMinute(dokodemo::recovered::CalendarScalar7C660(
            dokodemo::recovered::CalendarRecord689B8({2028,2,29,14,30})));
        const auto id=messages.SelectCalendarDiary(0x280229,{words,rng,nickname.text(),player.text(),{}});
        Require(id && *id==6,"Leap-day birthday did not outrank the February entry");
        std::cout<<"Calendar diary actor "<<actor<<", descriptors "<<covered
                 <<", priority, timer and leap day verified\n";
    }
    Require(counts.fixed==35 && counts.friends==170 && counts.monthly==30 && counts.ordinary==390 &&
            counts.silent==6 && counts.preferred && counts.dropped && counts.matches &&
            counts.matches+counts.fallback==counts.preferred+counts.dropped,
            "Calendar diary descriptor or word lookup coverage incomplete");
    std::cout<<"Calendar diary 5 actors, 625 descriptors, dates "<<counts.fixed
             <<", meetings "<<counts.friends<<", months "<<counts.monthly<<", ordinary "<<counts.ordinary
             <<", preferred "<<counts.preferred<<", dropped "<<counts.dropped<<", words "<<counts.matches
             <<", fallback "<<counts.fallback<<", unprinted lookups "<<counts.silent<<'\n';
}
