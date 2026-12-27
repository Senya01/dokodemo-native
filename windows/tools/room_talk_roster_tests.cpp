#include "room_arrival_checks.h"
#include "gameplay/room_solar_time.h"
#include "room_solar_limits.h"
#include "gameplay/room_talk_state.h"
#include "gameplay/cold_room_actor.h"
#include "recovered/calendar_native.h"
#include "recovered/clock_native.h"
#include "recovered/package_storage_native.h"
#include "recovered/rng_native.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace dokodemo;

void CheckInuAddress(const gameplay::RoomTalkState&,std::string_view);
void CheckCompanionExchange(const std::filesystem::path&, const recovered::PackageView&,
                            unsigned, gameplay::RoomTalkState&, gameplay::ColdRoomActor&);
void CheckReadingRoutes(gameplay::RoomTalkState&, const gameplay::ColdRoomActor&,
                        const recovered::PackageView&, unsigned, const std::filesystem::path&);

namespace {
void Check(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }

#include "room_rumor_routes_test.inc"

using Answers=std::vector<unsigned>;
enum class Draws { first, zero, seeded };

struct Counts {
    unsigned direct{}, refused{}, retried{}, runs{}, accepted{}, alternate{}, quizzes{};
    std::set<unsigned> toro_reactions, robo_prompts;
    std::set<unsigned> suffix_outputs;
    unsigned suffix_cancels{}, suffix_retries{}, split_words{};
    unsigned joined_lines{},renamed{},kept_name{};
};

// Replay a prefix from a fresh source dispatcher. Queue each alternative only on
// the run that first discovers that question. An ordinary refusal can lead to
// another question in a different topic, so keep its prefix in the same run.
struct Paths {
    Draws draws;
    bool quiz;
    bool catalog;
    std::vector<Answers> pending{Answers{}};
    Answers quiz_choices;

    unsigned Target(const Answers& previous,const Answers& prefix,unsigned choices,bool repeated_suffix=false) {
        const auto depth=previous.size();
        Check(choices>0,"Empty interactive answer list");
        if (!quiz_choices.empty())
            Check(depth<prefix.size() && choices==quiz_choices.at(depth),"Unexpected quiz answer list");
        if (depth<prefix.size()) {
            Check(prefix[depth]<choices,"Replayed choices changed");
            return prefix[depth];
        }
        // Two Usagi quizzes have 13 and 17 questions. For a quick run cover
        // all single changes, pairs and triples against the first-answer path.
        if (draws!=Draws::first &&
            (!quiz || std::count_if(previous.begin(),previous.end(),[](unsigned n){return n!=0;})<3)) {
            for (unsigned alt=1;alt<choices;++alt) {
                // NEKO 74935 goes back to the same five options. Traverse
                // that edge once per path, then exercise both ways out.
                if (repeated_suffix && alt==1) continue;
                Check(pending.size()<4096,"Unexpected branch count for one fallback entry");
                auto path=previous;
                path.push_back(alt);
                pending.push_back(std::move(path));
            }
        }
        return 0;
    }
};

void RunPath(gameplay::RoomTalkState talk,gameplay::ColdRoomActor actor,
             const recovered::PackageView& font,unsigned species,unsigned count,
             unsigned rank,unsigned selected,Paths& paths,Answers prefix,Counts& counts,
             const gameplay::RoomEventSelection* visit=nullptr) {
    ++counts.runs;
    unsigned message=0,lines=0,editors=0,action=0,previous_buttons=0;
    bool first_draw=!paths.catalog,answered=false;
    Answers played;
    unsigned suffix_questions=0,suffix_choice=0;
    std::string expected_suffix;
    const bool split_word=paths.catalog && species==0 && selected==0x86cd6 && paths.draws==Draws::seeded;
    const std::string first_half="A\x82\xc8",second_half="B\x82\xabZ";
    bool first_seen=false;
    recovered::RngNativeOwner sample;
    sample.ApplyInitializerTimeT32(20261221+rank+5000*species,1,"Room fallback secondary draws");
    std::string outcome;
    try {
        if (split_word) {
            auto& words=talk.vocabulary();
            const int row=words.ReserveWord();
            Check(row==163,"Expected the first free row for the split-word fixture");
            words.InitializeReserved(row,first_half+second_half,"\x82\xc8\x82\xab");
            words.WriteNumber(row,12,2);
            Check(words.AcceptReserved(row) && words.CountMatches(0xe027)==1,
                  "Missing eligible compound for 86CD6");
        }
        if (visit)
            Check(talk.BeginOrdinaryTopic(*visit),"Missing penultimate-day selection");
        else if (paths.catalog)
            Check(talk.BeginOrdinaryTopic(selected),"Missing catalog root");
        else
            Check(species>=2 ? talk.BeginNamedContact() : talk.BeginOrdinaryTopic(talk.named_contact_entry()),
                  "Cannot enter actual fallback dispatcher");
        for (unsigned tick=0;tick<12000 && !talk.finished();++tick) {
            if (const auto request=talk.random_requested()) {
                Check(!first_draw || *request==count,"Fallback selected from unexpected roster");
                const auto pick=first_draw ? rank :
                    (paths.draws==Draws::seeded && *request ? sample.NextC3234()%*request : 0u);
                first_draw=false;
                talk.SupplyRandom(pick);
            }
            if (const auto boundary=talk.ordinary_frontier()) {
                outcome="source boundary at "+std::to_string(*boundary);
                break;
            }
            if (talk.word_entry_requested()) {
                ++editors;
                if (paths.catalog && species==1) counts.robo_prompts.insert(selected);
                if (paths.catalog && species==0 && selected==0x74a19 && paths.draws==Draws::seeded) {
                    expected_suffix="\x82\xc9";
                    talk.FinishWordEntry(expected_suffix,expected_suffix);
                } else talk.FinishWordEntry("","");
            }
            unsigned buttons=0;
            if (talk.answer_interactive() && !answered && !previous_buttons) {
                const bool suffix=paths.catalog && species==0 && selected==0x74a19 && message==0x74903;
                const auto target=paths.Target(played,prefix,unsigned(talk.answer_options().size()),
                                               suffix && suffix_questions>0);
                if (talk.answer_cursor()!=target) buttons=0x40;
                else {
                    buttons=0x2000;
                    answered=true;
                    if (suffix) ++suffix_questions;
                    if (paths.catalog && species==0 && selected==0x74a19 && message==0x747a4) {
                        Check(talk.answer_options().size()==5,"Suffix menu lost an option");
                        if (suffix_questions) ++counts.suffix_retries;
                        suffix_choice=target+1;
                        expected_suffix=target<3 ? talk.answer_options()[target] : std::string{};
                    }
                    played.push_back(target);
                }
            }
            if (!talk.answer_visible()) answered=false;
            if (const auto requested=talk.actor_command()) {
                action=*requested;
                if (!actor.Request(action))
                    throw std::runtime_error("Missing actor command "+std::to_string(action));
            }
            if (!actor.Advance()) throw std::runtime_error("Actor update "+std::to_string(action)+": "+actor.error());
            talk.Step(buttons,true,actor.command_ready(),&font);
            previous_buttons=buttons;
            if (!talk.error().empty()) throw std::runtime_error(talk.error());
            if (buttons==0x2000) {
                Check(talk.last_answer()==int(played.back()+1),"Answer was not consumed");
                ++counts.accepted;
                counts.alternate+=played.back()!=0;
            }
            if (talk.message_pc()!=message) {
                message=talk.message_pc();
                ++lines;
                if (paths.catalog && species==0 && selected==0x74a19) {
                    if (message==0x74895) {
                        Check(suffix_choice==5 && editors && expected_suffix.empty(),"Bad custom suffix cancellation");
                        ++counts.suffix_cancels;
                    } else if (message==0x74986) {
                        Check(!expected_suffix.empty() && talk.text().find(expected_suffix)!=std::string::npos,
                              "Accepted suffix missing from Toro's reply");
                        counts.suffix_outputs.insert(suffix_choice);
                    }
                }
                if (paths.catalog && species==3 && selected==0x5705c && message==0x5726d)
                    Check(talk.text().find("Na\x82\xe8\x82\xf1")!=std::string::npos,"Wrong INU address shown");
                if (split_word && message==0x86dd6) {
                    Check(talk.text().find(first_half)!=std::string::npos,"Wrong initial substring");
                    first_seen=true;
                }
                if (split_word && message==0x86e06) {
                    Check(first_seen && talk.text().find(second_half)!=std::string::npos,
                          "The two-argument substring dropped the rest of the word");
                    ++counts.split_words;
                }
                if (paths.draws==Draws::seeded &&
                    ((species==1 && selected==0x3e73c && message==0x3e7a8) ||
                     (species==3 && selected==0x1b1fb && message==0x1b2ac))) {
                    // Field 1 follows a ten-byte prefix in Robo's local 0.
                    // Inu appends a six-byte suffix in local 1.
                    const auto word=species==1 ? gameplay::RoomMessageWord{21,1,18,6,0x3e7b1,0}
                                               : gameplay::RoomMessageWord{40,1,1,16,0x1b2ae,1};
                    const auto& operands=talk.message_word_operands();
                    Check(operands.size()==1 && operands.front()==word && talk.text().size()==(species==1?60:45) &&
                          talk.text().substr(word.offset,word.length)==talk.vocabulary().FieldText(word.row,word.field),
                          "The joined reply lost its word, message position or owning local");
                    ++counts.joined_lines;
                }
                if (!paths.catalog && species==0 && (message==0x955a || message==0x9578 || message==0x9594)) {
                    Check(action==70 && !played.empty() && played.back()==1,
                          "Unexpected actor command or answer for the shared Toro reply");
                    counts.toro_reactions.insert(selected);
                }
            }
        }
        if (outcome.empty()) {
            Check(played.size()>=prefix.size() && std::equal(prefix.begin(),prefix.end(),played.begin()),
                  "Answer prefix was not reached");
            if (paths.catalog && species==3 && selected==0x5705c) {
                Check(played.size()==2,"Missing INU name question");
                const bool changed=!played.back();
                CheckInuAddress(talk,changed?"Na\x82\xe8\x82\xf1":"Nana");
                ++(changed?counts.renamed:counts.kept_name);
            }
            if (!paths.quiz_choices.empty()) Check(played==prefix,"Different quiz sequence");
            if (talk.ordinary_source_return()) outcome="returned";
            else if (talk.ordinary_rejected()) outcome="original refusal";
            else outcome="unfinished";
        }
    } catch (const std::exception& failure) {
        outcome=failure.what();
    }
    if (visit) {
        const unsigned mask=visit->progress_on_success;
        Check((outcome=="returned" || outcome=="original refusal") &&
              (talk.ProgressFlagWords()[0].word&mask)==(outcome=="returned" ? mask : 0u),
              "Incorrect saved flags after the penultimate-day topic");
    }
    unsigned attempts=1;
    if (!paths.catalog) {
        const auto history=talk.fallback_list().SaveTable();
        const auto& entries=history.children.at(0).children;
        attempts=unsigned(std::count_if(entries.begin(),entries.end(),[](const auto& cell){return cell.word!=0;}));
        Check(attempts && (entries.front().word&0x0fffffffu)==selected,
              "The actual fallback selector did not draw the expected source entry");
    } else if (outcome=="original refusal") {
        ++counts.refused;
        return;
    }
    if (outcome=="returned" && attempts==1) ++counts.direct;
    else if (outcome=="returned") ++counts.retried;
    if (paths.draws==Draws::first) {
        std::cout << rank << '\t' << std::hex << selected << '\t' << message << std::dec
                  << '\t' << lines << '\t' << played.size() << '\t' << editors << '\t' << attempts
                  << '\t' << outcome << '\n';
    } else if (outcome!="returned") {
        std::cerr << "Rank " << rank << ", topic " << std::hex << selected << ", message " << message
                  << std::dec << ", choices ";
        for (auto answer:played) std::cerr << answer+1 << ' ';
        std::cerr << outcome << '\n';
    }
}
void CheckStayDays(const std::filesystem::path& dir, const recovered::PackageView& font,
                   const gameplay::RoomTalkState& base, const gameplay::ColdRoomActor& actor,
                   const gameplay::RoomTopicTable& topics, unsigned species) {
    using namespace gameplay;
    RoomActivityEvent event;
    std::string error;
    if (!event.Load(dir,0,error,RoomTopicTable::Actor(species))) throw std::runtime_error(error);
    recovered::RngNativeOwner init;
    init.ApplyInitializerTimeT32(168,1,"Stay day contact tests");
    unsigned draws=0, contacts=0;
    for (unsigned end:{14u,24u}) {
        const unsigned required=end==14 ? 2 : 16;
        const unsigned seen=end==14 ? 512 : 1024;
        // Verify all four admission cases including a mismatched visit, a
        // repeated attempt and calendar groups without a matching callback.
        for (unsigned day=1;day<=end;++day) for (unsigned flags:{0u,required,required|seen,required^18u}) {
            for (unsigned i=0;i<32;++i) {
                auto actual=event;
                actual.SetStayDay(day,end,flags);
                init.NextC3234();
                auto rng=init, reference=init;
                auto table=topics;
                RoomEventSelection expected;
                if (day==end-1 && (flags&required) && reference.NextC3234()%100 < ((flags&seen) ? 50u : 100u))
                    expected=table.Select(end==14?200:201,false,reference);
                const auto early=actual.SelectPenultimateTopic(rng);
                Check(early.topic_pc==expected.topic_pc && early.selected_row==expected.selected_row &&
                      early.eligible_rows==expected.eligible_rows && early.progress_on_success==(early.topic_pc ? seen : 0),
                      "Wrong scheduled visit category or seen threshold");
                expected={};
                if (reference.NextC3234()%100 < (day==1 ? 50u : 10u) && day!=end-1)
                    expected=table.Select(1+day/3,false,reference);
                const auto group=actual.SelectDayGroup(rng);
                Check(group.topic_pc==expected.topic_pc && group.selected_row==expected.selected_row &&
                      group.eligible_rows==expected.eligible_rows && rng.NextC3234()==reference.NextC3234(),
                      "Wrong day group or random draw order");
                ++draws;
            }
        }
        auto current=event;
        current.SetStayDay(end-1,end,required);
        auto talk=base;
        auto progress=talk.ProgressFlagWords();
        progress[0].word|=required;
        talk.RestoreContactHistory(talk.ContactHistoryTables(),progress);
        talk.SetRoomDay(end-1);
        constexpr unsigned counts[][2]={{11,10},{10,10},{10,14},{14,19},{13,12}};
        const auto count=counts[species][end==24];
        for (unsigned i=0;i<count;++i) {
            const auto selection=current.SelectPenultimateTopic(init);
            Check(selection.topic_pc && selection.selected_row && selection.progress_on_success==seen,
                  "No pending topic on the first attempt");
            Paths paths{Draws::zero,false,true};
            Counts totals;
            RunPath(talk,actor,font,species,count,i,*selection.topic_pc,paths,{},totals,&selection);
            ++contacts;
        }
        Check(!current.SelectPenultimateTopic(init).topic_pc,"Consumed direct topic was selected twice");
    }
    std::cerr << "Stay calendar checks " << draws << ", penultimate callback returns " << contacts << '\n';
}
#include "room_sleep_response_test.inc"
#include "room_lesson_choices_test.inc"
#include "room_vocabulary_capacity_test.inc"
#include "room_home_offer_test.inc"
#include "room_familiar_trip_test.inc"
#include "room_guest_topic_test.inc"
#include "room_travel_period_test.inc"

void CheckInvitations(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& base_actor,
                      const recovered::PackageView& font,unsigned actor) {
    const auto now=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,12,0}));
    unsigned answers=0,cases=0,editors=0,errors=0;
    std::set<unsigned> messages;
    // Visit each of the dog's seven procedure pairs. Other actors have
    // their own lists and word filters. A policy fixes the draw, never the answer.
    for(unsigned policy=0;policy<8;++policy) {
        Paths paths{Draws::zero,false,false};
        while(!paths.pending.empty()) {
            const auto prefix=paths.pending.back();
            paths.pending.pop_back();
            // KAERU can alternate two three-way commands for four rounds
            // before a starting score of 100 reaches zero (30–80 per hit).
            // These fixed draws always score on one side of each round.
            Check(++cases<=131072,"Unbounded invitation answer sequence");
            auto talk=base;
            auto body=base_actor;
            auto played=Answers{};
            unsigned action=0,message=0,previous=0;
            bool offered=false,hidden=false,confirm=false,confirmed=false,answered=false,returned=false,timer=false;
            try {
                Check(talk.BeginScheduledRoomEvent(0,now-720,{1,1,now,{}}),"No invitation row");
                for(unsigned frame=0;frame<10000 && !returned;++frame) {
                    if(auto bound=talk.random_requested()) {
                        Check(*bound>0,"Invalid invitation random range");
                        talk.SupplyRandom(policy%*bound);
                    }
                    if(auto wait=talk.TakeScheduledActivityDeadline()) {
                        Check(!timer && *wait==now+15+policy,"Wrong ambient timer draw");
                        timer=true;
                    }
                    if(auto visible=talk.TakeScheduledNavigation()) {
                        Check(timer && !hidden && *visible!=offered,"Invitation visibility out of order");
                        if(*visible) offered=confirm=true;
                        else hidden=true;
                    }
                    if(auto command=talk.TakeScheduledActorCommand(0)) {
                        action=*command;
                        Check(body.Request(action),"Missing invitation command");
                    }
                    Check(!talk.TakeScheduledActorCommand(1),"Unexpected second character in invitation");
                    if(talk.word_entry_requested()) {
                        ++editors;
                        talk.FinishWordEntry("","");
                    }
                    unsigned buttons=confirm?0x2000:0;
                    if(talk.answer_interactive() && !answered && !previous) {
                        const auto count=static_cast<unsigned>(talk.answer_options().size());
                        const auto selected=paths.Target(played,prefix,count);
                        if(talk.answer_cursor()==selected) {
                            answered=true;
                            played.push_back(selected);
                            buttons=0x2000;
                            ++answers;
                        } else buttons=0x40;
                    }
                    if(!talk.answer_visible()) answered=false;
                    if(!body.Advance()) throw std::runtime_error(body.error());
                    talk.Step(buttons,true,body.command_ready(),&font,false,confirm);
                    if(!talk.error().empty()) throw std::runtime_error(talk.error());
                    if(auto site=talk.ordinary_frontier()) throw std::runtime_error("Missing call "+std::to_string(*site));
                    if(buttons==0x2000 && !confirm)
                        Check(talk.last_answer()==int(played.back()+1),"Invitation answer was not consumed");
                    previous=buttons;
                    confirmed|=confirm;
                    confirm=false;
                    if(talk.message_revealed() && !talk.text().empty()) {
                        message=talk.message_pc();
                        messages.insert(message);
                    }
                    if(auto counted=talk.TakeScheduledReturn()) {
                        Check(*counted && !talk.scheduled_room_event_active(),"Invitation cleanup lost its owner");
                        returned=true;
                    }
                }
                Check(timer && offered && confirmed && hidden && message && returned && played.size()>=prefix.size(),
                      "Invitation did not complete");
            } catch(const std::exception& e) {
                if(++errors<=12) {
                    std::cerr<<"Actor "<<actor<<" draw "<<policy<<" command "<<action
                             <<" message "<<std::hex<<message<<std::dec<<" answers ";
                    for(auto n:played) std::cerr<<n+1;
                    std::cerr<<" "<<e.what()<<'\n';
                }
            }
        }
    }
    std::cout<<"Actor "<<actor<<" invitation paths "<<cases<<" errors "<<errors
             <<" accepted answers "<<answers<<" messages "<<messages.size()<<" editors "<<editors<<std::endl;
    Check(!errors && answers && cases>8,"Invitation answer coverage incomplete");
}
#include "room_talk_branches_test.inc"
#include "room_talk_situations_test.inc"
} // namespace

void CheckFallbackRoster(const std::filesystem::path& dir,const recovered::PackageView& font,
                         unsigned species,std::string_view mode) {
    const bool answers=mode!="first";
    const bool full_quiz=mode=="zero" || mode=="seeded";
    constexpr unsigned counts[]{1057,512,490,512,547};
    Check(species<std::size(counts),"Invalid actor number");
    const auto game=dir.parent_path().parent_path().parent_path();
    gameplay::AcceptedProfile profile{};
    profile.actor=species;
    profile.adopted_at={0,0,0,12,19,11,2026};
    profile.nickname.Assign("Pokepi");
    profile.player.Assign("Nana");
    std::string error;
    const auto initialize=[&](gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,unsigned period,int hour) {
        if (!talk.Load(dir,profile,error) || !body.Load(game,species,period,error))
            throw std::runtime_error(error);
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(168,1,"Room fallback roster fixture");
        talk.vocabulary().StartActorScript(rng.NextC3234(),&rng);
        talk.EnterWithoutIntroduction();
        talk.SetRoomDay(1);
        talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,hour,0})));
        body.EnterWithoutInvitation();
        for (unsigned i=0;i<512 && !body.entrance_finished();++i)
            if (!body.Advance()) throw std::runtime_error(body.error());
        Check(body.entrance_finished(),"No actor entrance before fallback suite");
    };
    gameplay::RoomTalkState base;
    gameplay::ColdRoomActor base_actor;
    initialize(base,base_actor,2,12);
    if(mode=="invitation") return CheckInvitations(base,base_actor,font,species);
    if(mode=="sleep") return CheckSleepResponses(base,base_actor,font,species);
    if(mode=="categories") return CheckLessonChoices(base,base_actor,font,species);
    if(mode=="capacity") return CheckVocabularyCapacity(base,base_actor,font,species);
    if(mode=="readings") return CheckReadingRoutes(base,base_actor,font,species,game);
    if(mode=="rumors") return CheckRumors(base,base_actor,font,species);
    if(mode=="home-offers") return CheckHomeOffers(base,base_actor,font,species);
    if(mode=="earned-trips") return CheckEarnedTrips(base,font,species,initialize);
    if(mode=="trip-series") return CheckCumulativeTrips(base,base_actor,font,species,initialize);
    if(mode=="familiar-trips") return CheckKnownTrips(base,base_actor,font,species,initialize);
    if(mode=="travel-periods") return CheckTravelPeriods(base,base_actor,font,species,initialize);
    if(mode=="guest-topics") return CheckGuestTopics(base,font,species);
    if(mode=="meetings") return CheckCompanionExchange(dir,font,species,base,base_actor);
    gameplay::RoomFallbackList roster;
    if (!roster.Load(dir,error,species)) throw std::runtime_error(error);
    Check(roster.CandidateCount()==counts[species],"Missing full source fallback roster");
    if(mode=="branches") return vm_branches::Verify(dir,font,species,base,base_actor,roster);
    if(mode=="situations") return vm_situations::Verify(dir,font,species,base,base_actor,roster,initialize);
    const bool catalog=mode=="catalog";
    std::vector<unsigned> entries;
    if (catalog) {
        gameplay::RoomTopicTable topics;
        if (!topics.Load(dir,gameplay::RoomTopicTable::Actor(species),profile.packed_birthday,error))
            throw std::runtime_error(error);
        if (!species) {
            gameplay::RoomActivityEvent live;
            if (!live.Load(dir,profile.packed_birthday,error)) throw std::runtime_error(error);
            live.StartActorScript(720);
            live.FinishIntroduction(720);
            auto unregistered=live;
            Check(unregistered.SelectTeaching(2160).boundary_pc==0x1b34,
                  "A new date was admitted before the calendar callback");
            live.ResetMessageDay(2160);
            Check(live.SelectTeaching(2160).greeting,"Registered day still blocked the next contact");
        }
        CheckStayDays(dir,font,base,base_actor,topics,species);
        entries=topics.Callbacks();
        constexpr unsigned totals[]{141,113,124,135,113},distinct[]{137,113,116,133,113};
        Check(entries.size()==totals[species] &&
              std::set<unsigned>(entries.begin(),entries.end()).size()==distinct[species],
              "Incomplete actor catalog");
    }
    const auto count=catalog ? unsigned(entries.size()) : roster.CandidateCount();
    bool complete=true;
    for (auto draws : {Draws::first,Draws::zero,Draws::seeded}) {
        if (answers ? draws==Draws::first : draws!=Draws::first) continue;
        if (full_quiz && (draws==Draws::zero)!=(mode=="zero")) continue;
        Counts totals;
        for (unsigned rank=0;rank<count;++rank) {
            auto reference=roster;
            const unsigned selected=catalog ? entries[rank] : reference.Consume(rank);
            Paths paths{draws,!catalog && species==2 && (selected==0x1ccab || selected==0x1c62b),catalog};
            if (paths.quiz) ++totals.quizzes;
            if (full_quiz) {
                if (!paths.quiz) continue;
                // BI 21 choice counts, including the initial invitation.
                // Recheck the arity at every prompt and play each sequence
                // from the original selector. No VM snapshots are shared.
                paths.quiz_choices=selected==0x1ccab ?
                    Answers{2,2,2,2,2,2,4,3,2,2,2,2,2,3,2,2,2} :
                    Answers{2,3,2,2,2,2,2,2,2,2,2,2,2};
                const auto before=totals.direct;
                const auto run=[&](const Answers& sequence) {
                    RunPath(base,base_actor,font,species,count,rank,selected,paths,sequence,totals);
                    Check(totals.runs==totals.direct,"Quiz did not return directly");
                };
                run({1}); // Decline the invitation.
                Answers sequence(paths.quiz_choices.size(),0);
                for (;;) {
                    run(sequence);
                    auto n=sequence.size()-1;
                    while (n && ++sequence[n]==paths.quiz_choices[n]) {
                        sequence[n]=0;
                        --n;
                    }
                    if (!n) break;
                }
                Check(totals.direct-before==(selected==0x1ccab?294913u:6145u),"Incomplete quiz product");
                std::cerr << "Quiz " << std::hex << selected << std::dec
                          << ", complete paths " << totals.direct-before << '\n';
                continue;
            }
            for (size_t trial=0;trial<paths.pending.size();++trial)
                RunPath(base,base_actor,font,species,count,rank,selected,paths,paths.pending[trial],totals);
        }
        std::cerr << "Actor " << species << " "
                  << (answers ? (draws==Draws::zero ? "zero" : "seeded") : "first")
                  << ", entries " << (full_quiz?totals.quizzes:count) << ", trials " << totals.runs
                  << ", direct " << totals.direct
                  << ", after retry " << totals.retried << ", refusals " << totals.refused << ", answers " << totals.accepted
                  << ", non-first " << totals.alternate << '\n';
        if (!catalog && species==0 && answers) {
            for (auto topic : {0x4565du,0x3a597u,0x2f4abu,0x2dd6au,0x2cd90u,0x2cabdu})
                Check(totals.toro_reactions.count(topic)!=0,"Toro's second answer did not reach ASC 70 and a reply");
            if (draws==Draws::seeded)
                Check(totals.toro_reactions.count(0x45a48)!=0,"Missing seeded reply in topic 45A48");
        }
        if (catalog && species==3)
            Check(totals.renamed==6 && totals.kept_name==6,"Missing INU player name choices");
        if (catalog && species==1)
            Check(totals.robo_prompts.count(0x6260d) && totals.robo_prompts.count(0x62741),
                  "Missing word prompt in the first-day catalog");
        if (catalog && species==0) {
            std::cerr << "Suffix outputs " << totals.suffix_outputs.size() << ", cancelled " << totals.suffix_cancels
                      << ", retry menus " << totals.suffix_retries << ", split words " << totals.split_words << '\n';
            const bool custom=draws==Draws::seeded;
            Check((totals.split_words!=0)==custom,"Split-word and empty-lookup cases did not differ");
            Check(totals.suffix_outputs.count(1) && totals.suffix_outputs.count(2) && totals.suffix_outputs.count(3) &&
                  totals.suffix_outputs.count(5)==unsigned(custom) && (totals.suffix_cancels>0)==!custom &&
                  totals.suffix_retries,"Missing preset, custom answer, cancellation or retry");
        }
        if (!catalog && draws==Draws::seeded && (species==1 || species==3))
            Check(totals.joined_lines==(species==1?3u:1u),"A joined message path was skipped");
        complete=complete && totals.direct+totals.retried+totals.refused==totals.runs &&
            (!answers || (totals.alternate && totals.runs>count)) && totals.quizzes==(!catalog && species==2?2u:0u);
    }
    Check(complete,"Incomplete conversation suite");
}
