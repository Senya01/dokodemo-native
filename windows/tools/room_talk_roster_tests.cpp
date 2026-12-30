#include "core_hash.h"
#include "room_arrival_checks.h"
#include "room_talk_sweep.h"
#include "gameplay/room_pending_topics.h"
#include "gameplay/room_inventory.h"
#include "gameplay/room_notebook.h"
#include "gameplay/room_notebook_renderer.h"
#include "gameplay/nickname_owner.h"
#include "gameplay/room_word_entry.h"
#include "gameplay/room_talk_renderer.h"
#include "gameplay/room_answer_renderer.h"
#include "gameplay/room_notebook_extra.h"
#include "gameplay/room_friends.h"
#include "gameplay/room_conversation_flow.h"
#include "gameplay/room_solar_time.h"
#include "room_solar_limits.h"
#include "gameplay/room_talk_state.h"
#include "gameplay/cold_room_actor.h"
#include "gameplay/room_activity_selector.h"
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
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace dokodemo;

void PrepareDisclosedCard(const std::filesystem::path&,const recovered::PackageView&,unsigned,
                          gameplay::RoomTalkState&,gameplay::ColdRoomActor&,gameplay::RoomInventory&,bool close_friend=false);
void CheckInuAddress(const gameplay::RoomTalkState&,std::string_view);
std::shared_ptr<const gameplay::RoomScriptVisits> TraceSenderLessons(
        const std::filesystem::path& dir,const recovered::PackageView& font,unsigned actor,int sender);
void CheckCompanionExchange(const std::filesystem::path&, const recovered::PackageView&,
                            unsigned, gameplay::RoomTalkState&, gameplay::ColdRoomActor&);
void CheckTravelReading(gameplay::RoomTalkState&,gameplay::ColdRoomActor&,
                        const recovered::PackageView&,unsigned,int);
void CheckReadingRoutes(gameplay::RoomTalkState&, const gameplay::ColdRoomActor&,
                        const recovered::PackageView&, unsigned, const std::filesystem::path&);

namespace {
void Check(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }

using Answers=std::vector<unsigned>;
enum class Draws { first, zero, seeded };

#include "room_talk_program_test.inc"
#include "room_rumor_routes_test.inc"

struct Counts {
    ObservedProgram commands_seen;
    std::vector<unsigned char> catalog_outcomes;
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
                // NEKO 74935 and ROBO 56C62 repeat the preceding offer.
                // Traverse that edge once, then exercise both ways out.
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

// Both roots compare the current G17 with pool[0] before offering a suffix.
// Check the prompt and the actual inserted word, including the branch that
// repeats the offer after the player asks to try again.
struct SuffixProbe {
    using Talk=gameplay::RoomTalkState;
    enum Stage { idle, opening, offer, editor, confirm, done } stage=idle;
    bool robo{},changed{},preview{},committed{},spoken{},cancelled{},cancel_reply{},declined{},decline_reply{};
    unsigned offers{},choice{};
    std::string original,proposal,candidate,expected,first,second;

    SuffixProbe(const Talk& talk,unsigned species,unsigned root) {
        robo=species==1 && root==0x56c87;
        if (!robo && !(species==0 && root==0x74a19)) return;
        const auto speech=talk_sweep::ReadSpeech(talk);
        original=expected=speech.suffix;
        changed=speech.nil || original!=speech.pool.at(0);
        stage=opening;
    }

    void Draw(const Talk& talk,unsigned pick) {
        if (!robo) return;
        const auto pc=talk_sweep::Observe(talk).resume;
        const auto speech=talk_sweep::ReadSpeech(talk);
        if (pc==0x56aec) {
            constexpr unsigned presets[]{0xdd43,0xdd4a,0xdd53,0xdd5c,0xdd65,0xdd6e};
            Check(stage==offer && pick<std::size(presets),"Unexpected Robo suffix draw");
            proposal=speech.pool.at(presets[pick]);
        } else if (pc==0x56a3b || pc==0x56a44) {
            const auto list=pc==0x56a3b ? 0x24c8u : 0x24e6u;
            (pc==0x56a3b ? first : second)=speech.pool.at(speech.phrases.at(list).at(pick));
        }
    }

    void Answer(const Talk& talk,unsigned value) {
        if (stage==idle) return;
        const auto pc=talk_sweep::Observe(talk).resume;
        const auto speech=talk_sweep::ReadSpeech(talk);
        const auto& labels=talk.answer_options();
        Check(speech.suffix==original,"A suffix changed before confirmation");
        if (stage==opening) {
            const auto entry=robo ? (changed?0x56d6cu:0x56d13u) : (changed?0x74b20u:0x74a84u);
            Check(pc==entry && labels.size()==(changed && !robo ? 3u : 2u),
                  "The opening suffix question did not match the starting G17");
            if (changed && (robo ? value!=1 : value==3)) expected=speech.pool.at(0);
            stage=(changed ? (!robo && value==2) : value!=1) ? offer : done;
        } else if (stage==offer) {
            ++offers;
            preview=false;
            choice=value;
            if (robo) {
                Check(pc==0x56b8a && labels.size()==2 && !proposal.empty() &&
                      labels[0]==proposal && labels[1]==speech.pool.at(0xdd73),
                      "Robo did not offer the selected preset and custom entry");
                proposal.clear();
            } else {
                constexpr unsigned presets[]{0xfd2a,0xfd2f,0xfd38,0,0xfd3f};
                Check(pc==0x747d9 && labels.size()==std::size(presets),"Wrong Toro suffix menu");
                for (unsigned i=0;i<std::size(presets);++i)
                    Check(labels[i]==speech.pool.at(presets[i]),"Unexpected Toro suffix option");
            }
            if (!robo && value==4) { expected=speech.pool.at(0); stage=done; }
            else if (value==(robo ? 2u : 5u)) stage=editor;
            else {
                // A zero result skips the assignment in the source switch.
                if (value) candidate=labels.at(value-1);
                stage=confirm;
            }
        } else {
            Check(stage==confirm && pc==(robo ? 0x56c59u : 0x7492cu) && labels.size()==3 && preview,
                  "Missing suffix preview or confirmation");
            stage=value==2 ? offer : done;
            declined=value==3;
            if (!value || value==1) { committed=true; expected=candidate; }
        }
    }

    void Entry(std::string_view word) {
        if (stage==idle) return;
        Check(stage==editor,"Unexpected suffix editor");
        candidate=word;
        cancelled=word.empty();
        stage=cancelled ? done : confirm;
    }

    void Message(const Talk& talk,unsigned site) {
        if (stage==idle) return;
        const auto text=talk.text();
        if (!robo && site==0x74895) {
            Check(cancelled && choice==5 && text.substr(19,original.size())==original,
                  "Invalid Toro custom suffix cancellation");
            cancel_reply=true;
        }
        if (site==(robo ? 0x569e7u : 0x74946u)) {
            Check(declined,"Unexpected suffix rejection");
            decline_reply=true;
        }
        if (site==(robo ? 0x56c39u : 0x74903u)) {
            const unsigned start=robo ? 10 : 19;
            Check(stage==confirm && (candidate.empty() ||
                  (text.size()==start+candidate.size()+2 && text.substr(start,candidate.size())==candidate)),
                  "Wrong suffix in the proposed reply");
            preview=true;
        }
        if (site!=(robo ? 0x56a9au : 0x74986u)) return;
        Check(committed,"An unconfirmed suffix reached the final reply");
        if (robo)
            Check(!first.empty() && !second.empty() && text.substr(1,second.size())==second &&
                  text.substr(4+second.size(),first.size())==first,"Robo lost the two selected reply phrases");
        const auto start=robo ? 12+first.size()+second.size() : 30;
        if (!expected.empty())
            Check(text.size()==start+expected.size()+3 && text.substr(start,expected.size())==expected,
                  "Wrong suffix in the accepted reply");
        spoken=true;
    }

    void Finish(const Talk& talk) const {
        if (stage==idle) return;
        // ROBO 56BB6 returns immediately on editor cancellation.
        Check(stage==done && committed==spoken && declined==decline_reply && (robo || cancelled==cancel_reply),
              "The suffix dialog skipped a required step");
        const auto speech=talk_sweep::ReadSpeech(talk);
        Check(speech.suffix==expected && (!committed || !candidate.empty() || speech.nil),
              "Wrong G17 value or missing NIL after the suffix dialog");
    }
};

// Select only explicitly named random requests. Word lookups, actor
// requests, follow-up questions and the return still go through RunPath.
struct TopicProbe {
    unsigned expected_reservation{},next_reservation{},observed_reservations{};
    struct Draw {
        unsigned bound,value,used{};
        talk_sweep::Kind kind=talk_sweep::Kind::draw;
        std::optional<unsigned> second;
        bool check_bound{};
    };
    std::map<unsigned,Draw> draws;
    std::vector<std::string> entries;
    std::map<unsigned,std::string> messages;
    std::map<unsigned,std::vector<gameplay::RoomMessageWord>> operands;
    std::vector<std::vector<std::string>> options;
    std::map<unsigned,std::vector<std::string>> balloons;

    void Pick(gameplay::RoomTalkState& talk,unsigned bound,unsigned& value) {
        const auto pause=talk_sweep::Observe(talk);
        const auto target=draws.find(pause.resume);
        if(target==draws.end()) return;
        auto& draw=target->second;
        Check(pause.kind==draw.kind && draw.bound==bound &&
              (!draw.used || (draw.used==1 && draw.second)),"Unexpected profile question draw");
        if(draw.check_bound) {
            talk.SupplyRandom(bound);
            const auto still=talk_sweep::Observe(talk);
            Check(talk.random_requested()==bound && still.resume==pause.resume && still.kind==pause.kind,
                  "Out-of-range draw consumed a pending choice");
        }
        value=draw.used?*draw.second:draw.value;
        Check(value<bound,"Profile question draw exceeds the range");
        ++draw.used;
    }

    void Expect(unsigned pc,const std::string& phrase) const {
        const auto line=messages.find(pc);
        Check(line!=messages.end() && !phrase.empty() &&
              line->second.find(phrase)!=std::string::npos,"Wrong profile question substitution");
    }
};

struct ReturnedVisit {
    gameplay::RoomTalkState talk;
    gameplay::ColdRoomActor body;
};
unsigned HistoryCursor(const gameplay::RoomFallbackList& list) {
    return (list.SaveTable().children.at(0).word>>14)&0x3fffu;
}

void RunPath(gameplay::RoomTalkState talk,gameplay::ColdRoomActor actor,
             const recovered::PackageView& font,unsigned species,unsigned count,
             unsigned rank,unsigned selected,Paths& paths,Answers prefix,Counts& counts,
             const gameplay::RoomEventSelection* visit=nullptr,ReturnedVisit* next=nullptr,
             TopicProbe* probe=nullptr,ObservedProgram* replies=nullptr) {
    ++counts.runs;
    const auto visit_log=counts.catalog_outcomes.empty() && !replies ? nullptr : talk_sweep::Track(talk,true);
    unsigned message=0,lines=0,editors=0,action=0,previous_buttons=0;
    // With a full ring the number of nonempty cells no longer measures
    // attempts in this conversation. Count writes from the previous cursor.
    const auto prior=paths.catalog ? 0u : HistoryCursor(talk.fallback_list());
    bool first_draw=!paths.catalog,answered=false;
    Answers played;
    SuffixProbe suffix(talk,species,selected);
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
                auto pick=first_draw ? rank :
                    (paths.draws==Draws::seeded && *request ? sample.NextC3234()%*request : 0u);
                first_draw=false;
                if(probe) probe->Pick(talk,*request,pick);
                suffix.Draw(talk,pick);
                talk.SupplyRandom(pick);
            }
            if (const auto boundary=talk.ordinary_frontier()) {
                outcome="source boundary at "+std::to_string(*boundary);
                break;
            }
            if (talk.word_entry_requested()) {
                ++editors;
                if(probe && probe->expected_reservation) {
                    const auto row=editors>1 && probe->next_reservation ?
                                   probe->next_reservation : probe->expected_reservation;
                    Check(talk.vocabulary().FieldInt(row,0)==1 && !talk.vocabulary().HasField(row,1),
                          "Missing fresh reservation at the question editor");
                    ++probe->observed_reservations;
                }
                if (paths.catalog && species==1) counts.robo_prompts.insert(selected);
                std::string_view word=suffix.stage==SuffixProbe::editor && paths.draws==Draws::seeded ?
                    "\x82\xc9" : "";
                if(probe && !probe->entries.empty()) {
                    Check(editors<=probe->entries.size(),"Unexpected additional editor");
                    word=probe->entries.at(editors-1);
                }
                suffix.Entry(word);
                talk.FinishWordEntry(word,word);
            }
            unsigned buttons=0;
            if (talk.answer_interactive() && !answered && !previous_buttons) {
                const auto target=paths.Target(played,prefix,unsigned(talk.answer_options().size()),
                                               suffix.stage==SuffixProbe::confirm && suffix.offers>1);
                if (talk.answer_cursor()!=target) buttons=0x40;
                else {
                    buttons=0x2000;
                    answered=true;
                    if(probe) probe->options.push_back(talk.answer_options());
                    suffix.Answer(talk,target+1);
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
            if(probe && !probe->balloons.empty() && talk.visible() && talk.message_revealed()) {
                auto frame=probe->balloons.find(talk.message_pc());
                if(frame!=probe->balloons.end() && frame->second.empty()) {
                    Check(talk.cols()==9 && talk.rows()==4,"Unexpected room balloon dimensions");
                    frame->second=talk.lines();
                }
            }
            if (talk.message_pc()!=message) {
                message=talk.message_pc();
                ++lines;
                if(probe && message) {
                    probe->messages[message]=talk.text();
                    probe->operands[message]=talk.message_word_operands();
                }
                suffix.Message(talk,message);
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
            suffix.Finish(talk);
            if (suffix.committed) counts.suffix_outputs.insert(suffix.choice);
            if (suffix.cancelled) ++counts.suffix_cancels;
            if (suffix.offers>1) ++counts.suffix_retries;
            if (paths.catalog && species==3 && selected==0x5705c) {
                Check(played.size()==2,"Missing INU name question");
                const bool changed=!played.back();
                CheckInuAddress(talk,changed?"Na\x82\xe8\x82\xf1":"Nana");
                ++(changed?counts.renamed:counts.kept_name);
            }
            if(probe && !probe->entries.empty()) Check(editors==probe->entries.size(),"Missing word editor");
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
        const auto& ring=history.children.at(0);
        const auto cursor=(ring.word>>14)&0x3fffu;
        Check(ring.children.size()==100 && cursor<100 && prior<100,"Invalid conversation history");
        attempts=(cursor+100-prior)%100;
        Check(attempts && attempts<=3 && ring.children.at(prior).word==(0x70000000u|selected),
              "The actual fallback selector did not draw the expected source entry");
    } else if (outcome=="original refusal") {
        Check(!next,"Catalog entry declined before the next contact");
        if(visit_log) counts.catalog_outcomes.at(rank)|=2u;
        ++counts.refused;
        return;
    }
    if(next) {
        if((visit && (!visit->queued || visit->topic_pc!=selected || visit->progress_on_success)) ||
           outcome!="returned")
            throw std::runtime_error("Entry "+std::to_string(selected)+
                                     " stopped before the next contact: "+outcome);
        next->talk=std::move(talk);
        next->body=std::move(actor);
    }
    if (outcome=="returned" && attempts==1) {
        if(visit_log) {
            Check(!visit && !next && (paths.catalog==(replies==nullptr)),"Unexpected conversation trace owner");
            Check(std::any_of(visit_log->program.begin(),visit_log->program.end(),[&](const auto& entry) {
                return entry.site==selected && entry.opcode==0x30;
            }),"The selected conversation procedure was not entered");
            if(paths.catalog) counts.catalog_outcomes.at(rank)|=1u;
            RecordProgram(replies?*replies:counts.commands_seen,*visit_log);
        }
        ++counts.direct;
    }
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
// Start from the first speech question. A changed G17 takes a different
// three-answer question on the next visit. Resume the returned talk and actor
// in each branch, without substituting a value for the speech global.
void CheckToroEndings(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                      const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x74a19;
    const auto& pool=talk_sweep::ReadSpeech(base).pool;
    const std::string endings[]{pool.at(0xfd2a),pool.at(0xfd2f),pool.at(0xfd38),pool.at(0),"\x82\xc9"};
    Check(std::set<std::string>(std::begin(endings),std::end(endings)).size()==5,
          "The suffix test needs five distinct endings");
    Counts counts;
    auto visit=[&](gameplay::RoomTalkState talk,const gameplay::ColdRoomActor& body,
                   const Answers& choices,unsigned expected,Draws draw=Draws::seeded) {
        Paths path{draw,false,true};
        ReturnedVisit next;
        const auto before=counts.accepted;
        const auto trace=talk_sweep::Track(talk,true);
        RunPath(std::move(talk),body,font,0,0,0,topic,path,choices,counts,nullptr,&next);
        const auto speech=talk_sweep::ReadSpeech(next.talk);
        Check(counts.accepted-before==choices.size() && next.talk.ordinary_source_return() &&
              !speech.nil && speech.suffix==endings[expected],
              "Toro lost the returned suffix or asked the wrong follow-up question");
        RecordProgram(seen,*trace);
        return next;
    };
    for (unsigned first:{0u,1u,2u,4u}) {
        // Indices here are zero based. Editor output is supplied at the same
        // boundary as the existing catalog cases, including empty cancellation.
        const auto changed=visit(base,actor,{1,first,0},first);
        const auto& t=changed.talk;
        const auto& b=changed.body;
        visit(t,b,{0},first);                  // keep it
        auto reset=visit(t,b,{2},3);          // return to the original
        visit(reset.talk,reset.body,{0},3);   // back to the initial prompt
        visit(t,b,{1,3},3);                   // default from the menu
        for (unsigned second:{0u,1u,2u,4u}) visit(t,b,{1,second,0},second);
        visit(t,b,{1,4},first,Draws::zero);   // cancel the editor
        visit(t,b,{1,0,2},first);             // decline the preview
        visit(t,b,{1,0,1,1,0},1);             // repeat the offer
    }
    Check(counts.runs==48 && counts.direct==48 && counts.suffix_cancels==4 &&
          counts.suffix_retries==4 && counts.suffix_outputs==std::set<unsigned>{1,2,3,5},
          "Missing returned Toro speech options");
    std::cout<<"Toro endings changed 4 revisits 40 initial 4 answers "<<counts.accepted
             <<" cancel "<<counts.suffix_cancels<<" retry "<<counts.suffix_retries
             <<" returned "<<counts.direct<<'\n';
}

// These two entries compare the day counter before reading elapsed time
// from the adoption clock. Use independent copies of the untouched room.
void CheckElapsedQuestions(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                           const gameplay::RoomFallbackList& history,const recovered::PackageView& font) {
    const auto midnight=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,0,0}));
    unsigned visits=0,skips=0,shown=0;
    for(unsigned rank:{846u,847u}) for(unsigned minute:{2879u,2880u,4319u,5760u,15840u}) {
        auto talk=original;
        auto body=actor;
        auto list=history;
        const auto day=minute/1440+1;
        const auto text_pc=rank==846 ? 0x2c26bu : 0x2c069u;
        Check(list.Consume(rank)==(rank==846 ? 0x2c1f8u : 0x2c00bu),"Elapsed question rank changed");
        talk.SetRoomDay(day);
        talk.SetCalendarMinute(midnight+minute);
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(20261221+rank,1,"Elapsed question");
        Check(talk.BeginOrdinaryTopic(talk.named_contact_entry()),"Missing ordinary elapsed dispatcher");
        unsigned previous=0,draws=0,labels=0;
        bool found=false;
        for(unsigned tick=0;!talk.finished() && tick<20000;++tick) {
            if(auto bound=talk.random_requested()) {
                const bool roster=talk_sweep::Observe(talk).kind==talk_sweep::Kind::roster;
                const auto pick=roster && draws++==0 ? rank : 0u;
                Check(pick<*bound,"Elapsed question draw out of range");
                talk.SupplyRandom(pick);
            }
            if(talk.word_entry_requested()) talk.FinishWordEntry({},{});
            if(talk.message_pc()==text_pc && !found) {
                Check(talk.text().find(std::to_string(day)+"\x93\xfa")!=std::string_view::npos,
                      "Wrong elapsed day in the message");
                found=true;
            }
            unsigned buttons=0;
            if(talk.answer_interactive() && !previous) {
                buttons=talk.answer_cursor() ? 0x40u : 0x2000u;
                if(buttons==0x2000u) ++labels;
            }
            if(auto command=talk.actor_command()) Check(body.Request(*command),"Elapsed question actor request");
            Check(body.Advance(),"Elapsed question actor failed");
            talk.SetActorField50(int(body.source_field50()));
            talk.Step(buttons,true,body.command_ready(),&font,false,{},&rng);
            previous=buttons;
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            Check(!talk.ordinary_frontier(),"Unsupported elapsed conversation");
        }
        Check(talk.finished() && talk.ordinary_source_return() && !talk.ordinary_rejected() &&
              !talk.TakeContactRecovery(),"Elapsed conversation did not return");
        if(day<3) {
            Check(!found && draws==2 && labels==1,"The day-two offer did not retry");
            ++skips;
        } else {
            Check(found && draws==1 && labels==2,"The elapsed question did not show both choices");
            ++shown;
        }
        std::cout<<"Elapsed rank "<<rank<<" day "<<day<<" minute "<<minute%1440
                 <<" draws "<<draws<<" shown "<<found<<" labels "<<labels<<std::endl;
        ++visits;
    }
    Check(visits==10 && skips==2 && shown==8,"Incomplete elapsed question checks");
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
#include "room_profile_question_test.inc"
#include "room_home_offer_test.inc"
#include "room_place_visit_test.inc"
#include "room_familiar_trip_test.inc"
#include "room_guest_topic_test.inc"
#include "room_travel_period_test.inc"

#include "room_word_chain_test.inc"
#include "room_battle_test.inc"
#include "room_ranking_test.inc"
#include "room_news_test.inc"
#include "room_calendar_contact_test.inc"

void CheckInvitations(const std::filesystem::path& dir,const gameplay::RoomTalkState& base,
                      const gameplay::ColdRoomActor& base_actor,
                      const recovered::PackageView& font,unsigned actor,ObservedProgram& seen) {
    const auto now=recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,19,12,0}));
    if(!actor) {
        CheckLocalWordChain(dir,base,base_actor,font,now,seen);
        CheckToroEndings(base,base_actor,font,seen);
    }
    if(actor==4) CheckBattleMoves(base,base_actor,font,now,seen);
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
            // The longest invitation branches many thousands of times.
            // Merge each replay into a bounded map before starting the next one.
            const auto trace=talk_sweep::Track(talk,true);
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
                RecordProgram(seen,*trace);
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
#include "room_talk_sweep_test.inc"
#include "room_talk_history_test.inc"

enum class TraitPolicy { general, roles, mixed, later, negative };

// Re-teach each spelling through the editor. The game's selector
// excludes three questions according to the word's relationship flags.
void RepeatForTraits(gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                     const recovered::PackageView& font,unsigned actor,unsigned per_group,unsigned groups,
                     TraitPolicy policy=TraitPolicy::general,const char* label="Trait lessons") {
    constexpr unsigned question[]{0xabe9,0xb6cb,0xab1c,0xb815,0xb4f1};
    const auto& words=talk.vocabulary();
    const auto serial=talk.learned_word_serial();
    unsigned accepted=0,declined=0;
    for(unsigned i=0;i<groups*per_group;++i) {
        const unsigned row=163+i;
        const auto written=std::string(words.FieldText(row,1));
        const auto reading=std::string(words.FieldText(row,2));
        const auto category=words.FieldInt(row,7),detail=words.FieldInt(row,8),relation=words.FieldInt(row,12);
        // Keep both polarities among liked and disliked words.
        const unsigned group=i/per_group;
        const bool general=group==0 || group==3 || (group==2 && (i%per_group)%2==0);
        const auto eligible=gameplay::RoomWordTraits::Unasked(row,relation,0);
        Check(eligible.size()==19 && !written.empty() && !reading.empty(),"Invalid trait lesson input");
        for(unsigned trait:eligible) {
            // The question script exchanges the labels and their recorded
            // meanings for traits 6 through 12 on disliked words.
            const bool positive=policy==TraitPolicy::general ? general :
                policy!=TraitPolicy::negative && (group==0 || group==2) && (policy==TraitPolicy::roles || trait!=9) &&
                (policy!=TraitPolicy::later || trait!=4);
            const bool reversed=(relation & 0x18)!=0 && trait>=6 && trait<=12;
            const unsigned pick=(positive!=reversed)?1:2;
            const int bit=1<<trait;
            const int known=words.FieldInt(row,15),properties=words.FieldInt(row,14);
            if(known&bit) continue;
            const auto open=gameplay::RoomWordTraits::Unasked(row,relation,known);
            Check(!open.empty() && open.front()==trait && talk.BeginTeaching(),"Unable to repeat lesson");
            bool answered=false;
            unsigned previous=0,editors=0,last=0;
            for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
                if(!body.Advance()) throw std::runtime_error(body.error());
                if(auto bound=talk.random_requested()) {
                    Check(*bound>0,"Invalid repeat lesson draw");
                    talk.SupplyRandom(0);
                }
                if(talk.word_entry_requested()) {
                    Check(++editors==1,"Word was not recognized");
                    talk.FinishWordEntry(written,reading);
                }
                unsigned buttons=0;
                if(talk.answer_interactive() && !previous && !answered) {
                    Check(last==question[actor] && talk.answer_options().size()==3,"Missing trait prompt");
                    buttons=talk.answer_cursor()+1==pick ? 0x2000u : 0x40u;
                    answered=buttons==0x2000u;
                }
                talk.Step(buttons,true,body.command_ready(),&font);
                previous=buttons;
                if(!talk.error().empty()) throw std::runtime_error(talk.error());
                if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Unhandled trait PC "+std::to_string(*pc));
                if(buttons==0x2000u) Check(unsigned(talk.last_answer())==pick,"Wrong trait answer");
                if(auto cmd=talk.actor_command()) Check(body.Request(*cmd),"Unsupported trait motion");
                body.SetMood(talk.mood());
                last=talk.message_pc();
            }
            if(!(talk.finished() && !talk.ordinary_active() && talk.ordinary_source_return() &&
                 !talk.counted_contact() && editors==1 && answered && talk.learned_word_serial()==serial &&
                 words.FieldInt(row,15)==(known|bit) &&
                 words.FieldInt(row,14)==(positive ? properties|bit : properties&~bit))) {
                std::cerr<<"Trait mismatch actor "<<actor<<" row "<<row<<" index "<<trait
                         <<" known "<<known<<" after "<<words.FieldInt(row,15)
                         <<" before "<<properties<<" after "<<words.FieldInt(row,14)<<std::endl;
                throw std::runtime_error("Wrong trait record or missing source return");
            }
            ++(positive?accepted:declined);
        }
        Check(words.FieldText(row,1)==written && words.FieldText(row,2)==reading &&
              words.FindWritten(written)==int(row) && words.FieldInt(row,7)==category &&
              words.FieldInt(row,8)==detail && words.FieldInt(row,12)==relation &&
              gameplay::RoomWordTraits::Unasked(row,relation,words.FieldInt(row,15)).empty(),
              "A trait answer changed the word or left a property unanswered");
    }
    Check(accepted+declined==19*groups*per_group,"Not all repeat lessons were counted");
    std::cout<<label<<" actor "<<actor<<" subtypes "<<per_group<<" groups "<<groups<<" positive "<<accepted
             <<" negative "<<declined<<" serial "<<serial<<std::endl;
}

#include "room_place_question_test.inc"
#include "room_trait_repeat_test.inc"
#include "room_show_question_test.inc"
#include "room_prompt_test.inc"
#include "room_player_forms_test.inc"
#include "room_timed_question_test.inc"
#include "room_editor_question_test.inc"
#include "room_talk_revisit_test.inc"
#include "room_first_day_test.inc"
#include "room_known_word_test.inc"

// Record the dialogue only once it has returned through the selected room
// event. RunPath checks the actor and the progress bit on that return.
unsigned CalendarWordReply(const ReturnedVisit& state,const recovered::PackageView& font,
                       const gameplay::RoomEventSelection& choice,unsigned gate,bool eligible,
                       unsigned answer,TopicProbe& probe,ObservedProgram& seen) {
    auto run=std::make_unique<gameplay::RoomTalkState>(state.talk);
    const auto trace=talk_sweep::Track(*run,true);
    Counts checks;
    Paths path{Draws::zero,false,true};
    RunPath(std::move(*run),state.body,font,0,0,0,choice.topic_pc.value(),path,{answer},
            checks,&choice,nullptr,&probe);
    const auto status=PromptReturns(*trace,0,unsigned(eligible),!eligible);
    Check(status==Answers{gate} && checks.direct==1 && checks.accepted==1 && checks.alternate==answer &&
          probe.options.size()==1 && probe.options.front().size()==(eligible?2:3),
          "Wrong word status or answer on the calendar route");
    RecordProgram(seen,*trace);
    return checks.direct;
}

void CalendarWordAt(const TopicProbe& probe,const gameplay::RoomVocabulary& v,
                    unsigned site,unsigned local,unsigned row) {
    const auto& words=probe.operands.at(site);
    Check(words.size()==1 && words[0].local==local && words[0].row==int(row) && words[0].field==1,
          "The calendar reply used a different word");
    const auto spelling=v.FieldText(row,1);
    const auto& line=probe.messages.at(site);
    Check(!spelling.empty() && line.substr(words[0].offset,words[0].length)==spelling,
          "The calendar reply did not display the selected spelling");
}

// Usagi's day-group row 10 needs a positively rated TV show. The second
// word comes from a different lookup among the starting activities.
void CheckUsagiShow(const std::filesystem::path& dir,const gameplay::RoomTalkState& original,
                    const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                    ObservedProgram& seen) {
    constexpr unsigned topic=0x4fe14;
    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error,gameplay::RoomTopicTable::Actor::usagi)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(173,1,"Usagi first day show");
    // Only advance the selector for rows 1 and 2. Row 10 then fits in its eight slots.
    for(unsigned row:{1u,2u})
        Check(calendar.SelectDayGroup(draws).selected_row==row,"Wrong first-day selection before Usagi's show");
    const auto choice=calendar.SelectDayGroup(draws);
    Check(choice.topic_pc==topic && choice.selected_row==10 && !choice.queued && !choice.progress_on_success,
          "Usagi did not select the show topic");

    std::set<unsigned> commands;
    for(unsigned rating:{0u,1u,3u}) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
        // Accept the proposed spelling before answering how much we like it.
        const Answers lesson{10,1,1,0,rating};
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,11,&lesson);
        const auto& words=state->talk.vocabulary();
        const bool liked=rating<2;
        Check(words.FieldInt(163,7)==2048 && words.FieldInt(163,8)==68 &&
              (words.FieldInt(163,12)&0x1e)==(rating==0?4:liked?2:8),
              "Wrong show or preference from Usagi's lesson");

        auto talk=std::make_unique<gameplay::RoomTalkState>(state->talk);
        const auto trace=talk_sweep::Track(*talk,true);
        Counts totals;
        Paths path{Draws::zero,false,true};
        TopicProbe probe;
        if(liked) {
            probe.draws[0x9379]={1,0,0,talk_sweep::Kind::lookup};
            probe.draws[0x124e]={51,rating?50u:0u,0,talk_sweep::Kind::lookup};
        } else path.quiz_choices={3};
        RunPath(std::move(*talk),state->body,font,2,0,10,topic,path,liked?Answers{}:Answers{1},
                totals,&choice,nullptr,&probe);
        Check(totals.direct==1 && totals.accepted==unsigned(!liked) && totals.alternate==unsigned(!liked) &&
              PromptReturns(*trace,2,unsigned(liked),!liked)==Answers{0x4fe61} &&
              std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                  return step.site==(liked?0x4ff37u:0x4fe67u) && step.opcode==0x31;
              }),"Usagi stopped at the wrong show question or return");
        for(unsigned site:{0x4fe87u,0x4fe94u,0x4feccu,0x4fef6u,0x4ff11u})
            Check(probe.messages.count(site)==unsigned(liked),"Unexpected show reply after the lesson");
        if(liked) {
            Check(probe.draws.at(0x9379).used==1 && probe.draws.at(0x124e).used==1,
                  "Usagi skipped a show or activity lookup");
            CalendarWordAt(probe,words,0x4fe94,1,163);
            CalendarWordAt(probe,words,0x4fecc,2,rating?128:78);
        }
        for(const auto& step:trace->program)
            if(step.site>=topic && step.site<=0x4ff37) commands.insert(step.site);
        RecordProgram(seen,*trace);
    }
    Check(commands.size()==56,"Incomplete Usagi show dialogue");
}

// Row 28 can return either a weekday or a seasonal conversation at 07:00.
// The first reuses the school and work replies and a liked action. The
// second treats June separately even though the usual season is summer.
template<class Initialize>
void CheckRoboMornings(const std::filesystem::path& dir,gameplay::AcceptedProfile& profile,
                       const Initialize& initialize,const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr int hour=7;
    gameplay::RoomTopicTable table;
    std::string error;
    if(!table.Load(dir,gameplay::RoomTopicTable::Actor::robo,0,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,1,"Robo morning conversations");
    const auto select=[&](unsigned topic) {
        gameplay::RoomEventSelection choice;
        for(unsigned n=0;n<512 && choice.topic_pc!=topic;++n)
            choice=table.Select(100+hour/3,false,draws);
        Check(choice.selected_row==28 && choice.topic_pc==topic,"Wrong morning topic");
        return choice;
    };
    const auto weekday=select(0x5d9a3),season=select(0x5dcc5);
    const auto room=[&](unsigned month) {
        auto state=std::make_unique<ReturnedVisit>();
        const auto prior=profile.adopted_at;
        profile.adopted_at={0,0,0,12,19,month,2026};
        initialize(state->talk,state->body,2,12);
        profile.adopted_at=prior;
        return state;
    };
    unsigned returned=0;
    const auto visit=[&](const ReturnedVisit& state,const gameplay::RoomEventSelection& choice,
                          int month,int day,unsigned answer,const auto& check) {
        auto talk=std::make_unique<gameplay::RoomTalkState>(state.talk);
        talk->SetRoomDay(day-18);
        talk->SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
            {2026,month,day,hour,0})));
        const auto trace=talk_sweep::Track(*talk,true);
        Counts totals;
        Paths path{Draws::zero,false,true};
        TopicProbe probe;
        RunPath(std::move(*talk),state.body,font,1,0,0,*choice.topic_pc,path,{0,answer},totals,
                &choice,nullptr,&probe);
        const auto& pool=talk_sweep::ReadSpeech(state.talk).pool;
        Check(totals.direct==1 && totals.accepted==2 && totals.alternate==answer &&
              probe.options.size()==2 && probe.options.front().size()==2 &&
              probe.options[0][0]==pool.at(0x9813) && probe.options.back().size()==2 &&
              std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                  return step.site==(choice.topic_pc==0x5d9a3?0x5dcc4u:0x5dedeu) && step.opcode==0x31;
              }),
              "Incomplete morning questions");
        check(probe,pool);
        RecordProgram(seen,*trace);
        ++returned;
    };
    for(unsigned mode=0;mode<3;++mode) {
        auto state=room(11);
        if(mode) state=FirstDayRobo(dir,font,state->talk,state->body,mode==2,false);
        auto& words=state->talk.vocabulary();
        constexpr unsigned occupations[]{0,0x100000,0x200};
        Check((words.FieldInt(600,9)&0x100200)==int(occupations[mode]),"Wrong morning interview");
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,6);
        words.BeginConversation();
        Check(!words.CountMatches(0xbea2),"Action qualified without its trait");
        if(mode) RepeatForTraits(state->talk,state->body,font,1,1,1,TraitPolicy::roles,"Robo morning traits");
        words.BeginConversation();
        Check(words.CountMatches(0xbea2)==unsigned(mode!=0) && words.MatchesPredicate(163,0xbea2)==(mode!=0),
              "Wrong morning activity after the lesson");
        // November 20-22, 2026 are Friday, Saturday and Sunday.
        for(int day=20;day<=(mode?22:20);++day) for(unsigned answer:{0u,1u})
            visit(*state,weekday,11,day,answer,[&](const TopicProbe& probe,const auto& pool) {
                constexpr unsigned line[]{0x5da76,0x5da46,0x5da03},label[]{0xe1ff,0x7c3c,0xb2e5};
                Check(probe.messages.count(line[mode]) && probe.options[1][0]==pool.at(label[mode]) &&
                      probe.options[1][1]==pool.at(mode?0xe1f6:0xe208),"Wrong work or school question");
                const unsigned ending[]{0x5dc8c,answer?0x5db48u:0x5db0fu,answer?0x5dc1du:0x5dbdau};
                Check(probe.messages.count(ending[day-20]),"Wrong morning reply for the weekday");
                if(day==20) {
                    if(mode) CalendarWordAt(probe,words,0x5dc8c,2,163);
                    else probe.Expect(0x5dc8c,pool.at(0xe1ed));
                }
            });
    }
    for(int month=1;month<=12;++month) {
        auto state=room(month);
        for(unsigned answer:{0u,1u})
            visit(*state,season,month,20,answer,[&](const TopicProbe& probe,const auto& pool) {
                constexpr unsigned line[]{0x5dd7a,0x5dde1,0x5de43,0x5de85};
                const unsigned index=(month%12)/3;
                const auto& name=pool.at(month==6?0xe211:0x9336+3*index);
                Check(probe.messages.count(month==6?0x5dd24:line[index]) &&
                      probe.options[1][0]==pool.at(0xbeaf) && probe.options[1][1].find(name)!=std::string::npos,
                      "Wrong season in Robo's morning question");
                probe.Expect(0x5debf,name);
            });
    }
    Check(returned==38,"Missing morning reply");
    std::cout<<"Robo mornings weekday 14 seasonal 24 returned "<<returned<<'\n';
}

// Both opening replies can lead to the same lunch editor. Taking the
// second opening changes the follow-up after the food is recognized.
void CheckToroLunch(const std::filesystem::path& dir,const recovered::PackageView& font,
                    const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                    ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    const auto food=capacity_test::Word(0);
    capacity_test::Lesson(state->talk,state->body,font,0,163,false,8,nullptr,food);
    constexpr int hour=12;
    state->talk.SetRoomDay(2);
    state->talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
        {2026,11,20,hour,0})));
    auto& words=state->talk.vocabulary();
    words.BeginConversation();
    Check(words.MatchesPredicate(163,0xdce7) && words.FieldInt(163,7)==128 &&
          words.FindWritten(food)==163,"Missing prior food lesson for Toro's lunch");

    gameplay::RoomTopicTable table;
    std::string error;
    if(!table.Load(dir,gameplay::RoomTopicTable::Actor::toro,0,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,1,"Toro lunch");
    gameplay::RoomEventSelection choice;
    for(unsigned i=0;i<128 && choice.topic_pc!=0x83569;++i)
        choice=table.Select(100+hour/3,false,draws);
    Check(choice.topic_pc==0x83569 && choice.selected_row==72 && !choice.progress_on_success &&
          !choice.queued,"No ordinary lunch topic at noon");

    for(unsigned reply:{0u,1u}) {
        auto visit=std::make_unique<gameplay::RoomTalkState>(state->talk);
        const auto trace=talk_sweep::Track(*visit,true);
        auto after=std::make_unique<ReturnedVisit>();
        TopicProbe probe;
        probe.entries={food};
        probe.expected_reservation=164;
        Paths path{Draws::zero,false,true};
        path.quiz_choices={2,2,2};
        Counts counts;
        RunPath(std::move(*visit),state->body,font,0,0,0,*choice.topic_pc,path,{1,0,reply},
                counts,nullptr,after.get(),&probe);
        const auto& result=after->talk.vocabulary();
        Check(counts.direct==1 && probe.observed_reservations==1 && probe.messages.count(0x3fcf) &&
              after->talk.learned_word_serial()==state->talk.learned_word_serial() &&
              result.FindWritten(food)==163 && !result.HasField(164,0),
              "Lunch failed to recognize the food or registered a duplicate");
        CalendarWordAt(probe,result,0x83758,1,163);
        CalendarWordAt(probe,result,0x8382e,1,163);
        CalendarWordAt(probe,result,reply?0x83929:0x838d4,1,163);
        Check(!probe.messages.count(0x83777) && !probe.messages.count(reply?0x838d4:0x83929) &&
              std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                  return step.site==(reply?0x83946u:0x838f3u) && step.opcode==0x31;
              }),"Wrong lunch follow-up or return after the second opening");
        RecordProgram(seen,*trace);
    }

    // Choosing the second option twice skips the editor. The ten initial
    // matches have five uses each. A new category 17 word takes priority.
    for(bool learned:{false,true}) {
        if(learned) capacity_test::Lesson(state->talk,state->body,font,1,164,false,17);
        words.BeginConversation();
        const unsigned row=learned?164u:60u;
        Check(words.MatchesPredicate(row,0xdcdb) && !words.MatchesPredicate(163,0xdcdb),
              "Wrong vocabulary for Toro's other lunch reply");
        auto visit=std::make_unique<gameplay::RoomTalkState>(state->talk);
        const auto trace=talk_sweep::Track(*visit,true);
        auto after=std::make_unique<ReturnedVisit>();
        TopicProbe probe;
        // The shared goodbye also uses 0x124e. Check the word consumed
        // by the lunch message itself and its usage count below.
        Paths path{Draws::zero,false,true};
        path.quiz_choices={2,2};
        Counts counts;
        RunPath(std::move(*visit),state->body,font,0,0,0,*choice.topic_pc,path,{1,1},
                counts,nullptr,after.get(),&probe);
        const auto& result=after->talk.vocabulary();
        CalendarWordAt(probe,result,0x836c6,1,row);
        Check(counts.direct==1 && probe.observed_reservations==0 &&
              result.FieldInt(row,4)==words.FieldInt(row,4)+1 &&
              probe.messages.count(0x836f5) && after->talk.mood()==2 &&
              std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
                  return step.site==0x83722 && step.opcode==0x31;
              }),"Toro lost the lunch reaction or returned through the editor");
        RecordProgram(seen,*trace);
    }
}

// Calendar rows can lead straight into a request for a missing word. An
// answered editor alone does not show whether the later dialogue runs.
void CheckDecemberLayers(const std::filesystem::path& dir,const recovered::PackageView& font,
                         const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                         ObservedProgram& seen) {
    constexpr unsigned topic=0x812e3;
    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,1,"December conversation");
    gameplay::RoomEventSelection choice;
    for(unsigned i=0;i<8 && choice.topic_pc!=topic;++i)
        choice=calendar.SelectCatalogTopic(1u<<27,true,draws);
    Check(choice.topic_pc==topic && choice.selected_row==53 && !choice.progress_on_success,
          "The December selector missed the clothing topic");
    for(unsigned n=0;n<3;++n) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
        auto& current=state->talk;
        current.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,12,10,14,0})));
        if(n) capacity_test::Lesson(current,state->body,font,0,163,false,14);
        if(n==2) capacity_test::Lesson(current,state->body,font,1,164,false,17);
        auto& v=current.vocabulary();
        v.BeginConversation();
        Check(v.CountMatches(0xda11)==unsigned(n>0) &&
              (!n || (v.MatchesPredicate(163,0xda11) && v.FieldInt(163,7)==8192 && v.FieldInt(163,8)==8)) &&
              (n!=2 || (v.MatchesPredicate(164,0xda26) && v.FieldInt(164,7)==65536)),
              "Wrong vocabulary for December layers");
        for(unsigned answer=0;answer<(n?2u:1u);++answer) {
            TopicProbe probe;
            const auto returned=CalendarWordReply(*state,font,choice,0x81343,n!=0,answer,probe,seen);
            const auto body=n==2 ? 164u : 60u;
            if(n) {
                Check(probe.messages.count(0x81369) && probe.messages.count(0x813b1),
                      "Missing cold weather dialogue");
                CalendarWordAt(probe,v,0x813d3,3,body);
                CalendarWordAt(probe,v,0x813fa,2,163);
            } else {
                Check(!probe.messages.count(0x81369) && !probe.messages.count(0x813fa),
                      "The cold dialogue ran before the clothing lesson");
            }
            std::cout<<"December layers "<<n<<" table "<<*choice.selected_row<<" options "<<probe.options.front().size()
                     <<" reply "<<answer+1<<" body "<<(n?body:0)<<" clothes "<<(n?163:0)
                     <<" returns "<<returned<<std::endl;
        }
    }
}

// The other July row names the month in the second answer. Its last line
// prefers a newly taught activity over the 45 starting words.
void CheckKaeruJulyChoice(const std::filesystem::path& dir,const ReturnedVisit& july,
                          const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x5a0bd,filter=0x87c1;
    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error,gameplay::RoomTopicTable::Actor::kaeru)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,5,"Kaeru first July row");
    const auto choice=calendar.SelectCatalogTopic(1u<<(15+7),true,draws);
    Check(choice.topic_pc==topic && choice.selected_row==56 && !choice.queued && !choice.progress_on_success,
          "Missing first July conversation");

    auto state=std::make_unique<ReturnedVisit>(july);
    auto& words=state->talk.vocabulary();
    const auto& pool=talk_sweep::ReadSpeech(state->talk).pool;
    std::set<unsigned> commands;
    for(bool taught:{false,true}) {
        if(taught) capacity_test::Lesson(state->talk,state->body,font,0,163,false,6);
        words.BeginConversation();
        const unsigned row=taught?163:77;
        Check(words.CountMatches(filter)==45+unsigned(taught) && words.MatchesPredicate(row,filter) &&
              (!taught || words.FieldInt(row,7)==32) && (words.FieldInt(row,4)<5)==taught,"Wrong dictionary for Kaeru's first July conversation");
        for(unsigned answer:{0u,1u}) {
            auto talk=std::make_unique<gameplay::RoomTalkState>(state->talk);
            const auto trace=talk_sweep::Track(*talk,true);
            Counts result;
            Paths path{Draws::zero,false,true};
            TopicProbe probe;
            probe.draws[0x124e]={taught?1u:45u,0,0,talk_sweep::Kind::lookup};
            RunPath(std::move(*talk),state->body,font,4,0,56,topic,path,{answer},result,&choice,nullptr,&probe);
            Check(result.direct==1 && result.accepted==1 && result.alternate==answer &&
                  probe.draws.at(0x124e).used==1 && probe.options.size()==1 && probe.options[0].size()==2 &&
                  probe.options[0][0]==pool.at(0xdf9b) && probe.options[0][1].find('7')!=std::string::npos &&
                  probe.messages.count(0x5a109) && probe.messages.count(0x5a19f) &&
                  std::any_of(trace->program.begin(),trace->program.end(),[](const auto& step) {
                      return step.site==0x5a1e5 && step.opcode==0x31;
                  }),"Wrong Kaeru July menu, lookup or return");
            probe.Expect(0x5a171,answer?"7":pool.at(0x9a84));
            CalendarWordAt(probe,words,0x5a1b1,1,row);
            for(const auto& step:trace->program)
                if(step.site>=topic && step.site<=0x5a1e5) commands.insert(step.site);
            RecordProgram(seen,*trace);
        }
    }
    Check(commands.size()==72,"Incomplete first July conversation");
}

// Kaeru's July question prefers trait 8 for draws of 25 or higher.
// If neither wearable has that trait, the lookup can still use either.
void CheckKaeruJulyClothes(const std::filesystem::path& dir,ReturnedVisit& state,
                           const recovered::PackageView& font,const std::string& player,
                           ObservedProgram& seen) {
    constexpr unsigned topic=0x5a1e6;
    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error,gameplay::RoomTopicTable::Actor::kaeru)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,5,"Kaeru July clothing");
    gameplay::RoomEventSelection choice;
    for(unsigned n=0;n<2 && choice.topic_pc!=topic;++n)
        choice=calendar.SelectCatalogTopic(1u<<(15+7),true,draws);
    Check(choice.topic_pc==topic && choice.selected_row==57 && !choice.progress_on_success,
          "Missing July clothing question");

    auto& words=state.talk.vocabulary();
    const auto& pool=talk_sweep::ReadSpeech(state.talk).pool;
    std::set<unsigned> commands;
    const auto visit=[&](unsigned roll,unsigned candidates,unsigned pick,unsigned answer) {
        auto run=std::make_unique<gameplay::RoomTalkState>(state.talk);
        run->vocabulary().BeginConversation();
        const auto trace=talk_sweep::Track(*run,true);
        Counts result;
        Paths path{Draws::zero,false,true};
        TopicProbe probe;
        probe.draws[0x9287]={100,roll};
        const unsigned lookup=roll<25?0x92a4:0x92b9;
        if(candidates) probe.draws[lookup]={candidates,pick,0,talk_sweep::Kind::lookup};
        RunPath(std::move(*run),state.body,font,4,0,57,topic,path,{answer},result,&choice,nullptr,&probe);
        Check(result.direct==1 && result.accepted==1 && result.alternate==answer &&
              probe.options.size()==1 && probe.draws.at(0x9287).used==1 &&
              PromptReturns(*trace,4,unsigned(candidates!=0),!candidates)==Answers{0x5a249},
              "Wrong Kaeru July lookup or menu");
        if(candidates) {
            Check(probe.draws.at(lookup).used==1 &&
                  probe.options.front()==std::vector<std::string>{pool.at(0xdfb2),pool.at(0xbc9b)} &&
                  probe.messages.count(0x5a369) && probe.messages.count(0x5a3a6),
                  "Kaeru lost the July question or its common ending");
            probe.Expect(0x5a2bf,player);
            CalendarWordAt(probe,words,0x5a324,2,163+pick);
        } else {
            Check(probe.options.front().size()==3 && !probe.messages.count(0x5a324),
                  "Kaeru skipped the missing-word question");
        }
        for(const auto& step:trace->program)
            if(step.site>=topic && step.site<=0x5a3c6) commands.insert(step.site);
        RecordProgram(seen,*trace);
    };

    Check(!words.CountMatches(0x87d3),"Unexpected starting wearable");
    visit(25,0,0,1);
    for(unsigned n=0;n<2;++n)
        capacity_test::Lesson(state.talk,state.body,font,n,163+n,false,14);
    words.BeginConversation();
    Check(words.CountMatches(0x87d3)==2 && !words.MatchesPredicate(163,0x87dc) &&
          !words.MatchesPredicate(164,0x87dc),"Unexpected trait before a repeat lesson");
    visit(25,2,1,0);
    RepeatForTraits(state.talk,state.body,font,4,1,2,TraitPolicy::general,"Kaeru July traits");
    words.BeginConversation();
    Check(words.MatchesPredicate(163,0x87d3) && words.MatchesPredicate(164,0x87d3) &&
          words.MatchesPredicate(163,0x87dc) && (words.FieldInt(164,15)&0x100) &&
          !words.MatchesPredicate(164,0x87dc),"Wrong wearable trait answers");
    for(unsigned answer:{0u,1u}) {
        visit(24,2,1,answer);
        visit(25,1,0,answer);
    }
    Check(commands.size()==106,"Incomplete July clothing dialogue");
}

// The other August question at 56332 asks for a place before it
// chooses a garment. Exercise the monthly selector and callback only.
void CheckUsagiAugustPlace(const std::filesystem::path& dir,const recovered::PackageView& font,
                           const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                           ObservedProgram& seen) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    capacity_test::Lesson(state->talk,state->body,font,0,163,false,14);
    auto& words=state->talk.vocabulary();
    words.BeginConversation(); // StartNamedTopicSelection, before selecting the next contact
    Check(words.MatchesPredicate(163,0x8bc4) && words.MatchesPredicate(163,0x8bca),
          "Missing taught garment for Usagi's August question");
    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error,gameplay::RoomTopicTable::Actor::usagi)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,3,"Usagi August place");
    gameplay::RoomEventSelection choice;
    for(unsigned n=0;n<4 && choice.topic_pc!=0x56332;++n)
        choice=calendar.SelectCatalogTopic(1u<<(15+8),true,draws);
    Check(choice.topic_pc==0x56332 && choice.selected_row==71 && !choice.progress_on_success,
          "Missing August place callback");

    const auto place=capacity_test::Word(1);
    enum Reply { decline, cancel, teach };
    for(unsigned opening:{0u,1u}) for(auto reply:{decline,cancel,teach}) {
        auto talk=std::make_unique<gameplay::RoomTalkState>(state->talk);
        const auto trace=talk_sweep::Track(*talk,true);
        Counts totals;
        Paths path{Draws::zero,false,true};
        TopicProbe visit;
        visit.expected_reservation=164;
        if(reply!=decline) visit.entries.push_back(reply==teach?place:std::string{});
        RunPath(std::move(*talk),state->body,font,2,0,71,0x56332,path,{opening,unsigned(reply==decline)},
                totals,&choice,nullptr,&visit);
        Check(totals.direct==1 && totals.accepted==visit.options.size() && visit.options.size()>=2 &&
              visit.options[0].size()==2 && visit.options[1].size()==3 &&
              visit.observed_reservations==unsigned(reply!=decline) &&
              visit.messages.count(0x56347) && visit.messages.count(0x56392),
              "Wrong opening question, lesson offer or editor reservation");
        const auto& code=trace->program;
        const auto gate=std::find_if(code.begin(),code.end(),[](const auto& step){return step.site==0x56425;});
        const bool taught=reply==teach;
        using Outcome=gameplay::RoomScriptVisits::Outcome;
        Check(gate!=code.end() && gate->opcode==0x11 &&
              gate->outcome==(taught?Outcome::jump:Outcome::fallthrough) &&
              visit.messages.count(0x5647e)==unsigned(taught) && visit.messages.count(0x5657e)==unsigned(taught) &&
              std::any_of(code.begin(),code.end(),[&](const auto& step) {
                  return step.site==(taught?0x565c5u:0x5642bu) && step.opcode==0x31;
              }),"Wrong August continuation or return");
        if(taught) {
            const auto expect=[&](unsigned line,unsigned control,int row,unsigned local,std::string_view text) {
                const auto& fields=visit.operands.at(line);
                Check(std::count_if(fields.begin(),fields.end(),[&](const auto& word) {
                    return word.row==row && word.field==1 && word.local==local && word.control_pc==control &&
                           visit.messages.at(line).substr(word.offset,word.length)==text;
                })==1,"Usagi substituted the wrong place or garment");
            };
            expect(0x5647e,0x56480,164,2,place);
            expect(0x56492,0x564b2,163,3,words.FieldText(163,1));
            expect(0x564e9,0x564f4,164,2,place);
            expect(0x56519,0x5651b,164,2,place);
        } else Check(totals.accepted==2,"A declined or cancelled place continued the interview");
        RecordProgram(seen,*trace);
    }
}

// Usagi's July, August and December contacts can all ask for a
// wearable. A lesson supplies it before the calendar callback starts.
void CheckUsagiCalendarClothes(const std::filesystem::path& dir,const recovered::PackageView& font,
                               const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                               ObservedProgram& seen) {
    struct Topic { int month; unsigned row,entry,filter,gate,line,control,questions; };
    constexpr Topic topics[]{
        {7,66,0x55cb7,0x8b04,0x55d17,0x55d69,0x55d72,1},
        {8,68,0x55f02,0x8b3d,0x55f62,0x56009,0x56014,2},
        {12,77,0x56beb,0x8c93,0x56c4b,0x56c90,0x56cab,0}
    };
    for(const auto& item:topics) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
        auto& current=state->talk;
        current.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
            {2026,item.month,10,14,0})));
        auto& words=current.vocabulary();
        Check(!words.CountMatches(item.filter),"Unexpected starting wearable");
        capacity_test::Lesson(current,state->body,font,0,163,false,14);
        words.BeginConversation();
        Check(words.CountMatches(item.filter)==1 && words.MatchesPredicate(163,item.filter) &&
              words.FieldInt(163,7)==8192 && words.FieldInt(163,8)==8,"Missing Usagi clothing lesson");

        gameplay::RoomActivityEvent calendar;
        std::string error;
        if(!calendar.Load(dir,0,error,gameplay::RoomTopicTable::Actor::usagi)) throw std::runtime_error(error);
        recovered::RngNativeOwner draws;
        draws.ApplyInitializerTimeT32(168,3,"Usagi clothing calendar");
        gameplay::RoomEventSelection choice;
        for(unsigned n=0;n<4 && choice.topic_pc!=item.entry;++n)
            choice=calendar.SelectCatalogTopic(1u<<(15+item.month),true,draws);
        Check(choice.selected_row==item.row && choice.topic_pc==item.entry && !choice.progress_on_success,
              "Wrong Usagi monthly selection");

        for(unsigned bits=0;bits<(1u<<item.questions);++bits) {
            Answers answers;
            for(unsigned i=0;i<item.questions;++i) answers.push_back((bits>>i)&1u);
            auto talk=std::make_unique<gameplay::RoomTalkState>(current);
            const auto trace=talk_sweep::Track(*talk,true);
            Paths path{Draws::zero,false,true};
            Counts totals;
            TopicProbe visit;
            visit.draws[0x9379]={1,0,0,talk_sweep::Kind::lookup};
            RunPath(std::move(*talk),state->body,font,2,0,item.row,item.entry,path,answers,
                    totals,&choice,nullptr,&visit);
            Check(totals.direct==1 && totals.accepted==item.questions && visit.draws.at(0x9379).used==1 &&
                  PromptReturns(*trace,2,1,false)==Answers{item.gate},"Usagi missed the known wearable");
            const auto& operands=visit.operands.at(item.line);
            Check(std::count_if(operands.begin(),operands.end(),[&](const auto& word) {
                      return word.row==163 && word.local==2 && word.field==1 && word.control_pc==item.control &&
                             visit.messages.at(item.line).substr(word.offset,word.length)==words.FieldText(163,1);
                  })==1,"Usagi did not display the taught spelling");
            if(item.month==8)
                Check(visit.messages.count(0x56053)==unsigned(!answers.back()) &&
                      visit.messages.count(0x560a9)==answers.back(),"Wrong August reply");
            RecordProgram(seen,*trace);
        }
    }
}

// Day 13 has separate topics for a favorite song and a piece of clothing.
// Only the song requires one of the two positive ratings.
void CheckPenultimateTopics(const std::filesystem::path& dir,const recovered::PackageView& font,
                          const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                          ObservedProgram& seen) {
    constexpr unsigned topic=0x8601f;
    gameplay::RoomActivityEvent calendar;
    std::string error;
    if(!calendar.Load(dir,0,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner draws;
    draws.ApplyInitializerTimeT32(168,1,"Penultimate song");
    calendar.SetStayDay(13,14,2);
    gameplay::RoomEventSelection choice,clothing;
    for(unsigned i=0;i<11 && (!choice.topic_pc || !clothing.topic_pc);++i) {
        const auto candidate=calendar.SelectPenultimateTopic(draws);
        if(candidate.topic_pc==topic) choice=candidate;
        if(candidate.topic_pc==0x86523) clothing=candidate;
    }
    Check(clothing.topic_pc==0x86523 && clothing.selected_row==91 && clothing.progress_on_success==0x200,
          "The ordinary penultimate selector missed the clothing topic");
    Check(choice.topic_pc==topic && choice.selected_row==88 && choice.progress_on_success==0x200,
          "The ordinary penultimate selector missed the song topic");
    for(unsigned n=0;n<5;++n) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
        auto& current=state->talk;
        current.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,12,13,14,0})));
        current.SetRoomDay(13);
        auto flags=current.ProgressFlagWords();
        flags[0].word|=2;
        current.RestoreContactHistory(current.ContactHistoryTables(),flags);
        if(n) {
            const Answers song{9,0,0,n==1?3u:n==3?1u:0u};
            capacity_test::Lesson(current,state->body,font,0,163,false,10,&song);
        }
        if(n==4) {
            const Answers both{5,1,2};
            capacity_test::Lesson(current,state->body,font,1,164,false,6,&both);
            capacity_test::Lesson(current,state->body,font,2,165,false,6);
        }
        auto& v=current.vocabulary();
        v.BeginConversation();
        const bool liked=n>=2;
        Check((!n || (v.FieldInt(163,7)==1024 && v.FieldInt(163,8)==4 &&
                      (v.FieldInt(163,12)&6)==(n==1?0:n==3?2:4) && v.MatchesPredicate(163,0xdf40)==liked)) &&
              v.CountMatches(0xdf40)==unsigned(liked) && (n!=4 || (v.MatchesPredicate(164,0xdf4f) &&
              v.MatchesPredicate(165,0xdf64))),"Wrong vocabulary for the song topic");
        for(unsigned answer=0;answer<(liked?2u:1u);++answer) {
            TopicProbe probe;
            const auto returned=CalendarWordReply(*state,font,choice,0x86075,liked,answer,probe,seen);
            const auto first=n==4 ? 164u : 77u;
            const auto second=n==4 ? 165u : 107u;
            if(liked) {
                Check(probe.messages.count(0x860bc) && probe.messages.count(0x861b1),
                      "Missing encouragement on the penultimate day");
                CalendarWordAt(probe,v,0x86122,3,first);
                CalendarWordAt(probe,v,0x8617e,4,second);
                CalendarWordAt(probe,v,0x861cf,1,163);
            } else {
                Check(!probe.messages.count(0x860bc) && !probe.messages.count(0x861cf),
                      "The song dialogue ran without a favorite song");
            }
            std::cout<<"Departure song "<<n<<" table "<<*choice.selected_row<<" options "<<probe.options.front().size()
                     <<" reply "<<answer+1<<" actions "<<(liked?first:0)<<' '<<(liked?second:0)
                     <<" song "<<(liked?163:0)<<" returns "<<returned<<std::endl;
        }

        // A known song alone leaves 8658A on the lesson path. The
        // clothing lesson unlocks two replies, each naming the new row.
        if(n!=2) continue;
        Check(!v.CountMatches(0xdfac),"A song qualified as clothing");
        TopicProbe missing;
        CalendarWordReply(*state,font,clothing,0x8658a,false,0,missing,seen);
        Check(!missing.messages.count(0x865d6),"Clothing dialogue ran before the lesson");
        capacity_test::Lesson(current,state->body,font,1,164,false,14);
        v.BeginConversation();
        Check(v.CountMatches(0xdfac)==1 && v.MatchesPredicate(164,0xdfac) &&
              v.FieldInt(164,7)==8192 && (v.FieldInt(164,8)&8),
              "Clothing lesson did not qualify for the penultimate day");
        for(unsigned answer:{0u,1u}) {
            TopicProbe reply;
            CalendarWordReply(*state,font,clothing,0x8658a,true,answer,reply,seen);
            Check(reply.messages.count(0x865d6) && !reply.messages.count(answer?0x86674:0x86705),
                  "Wrong reply to Toro's clothing question");
            CalendarWordAt(reply,v,answer?0x86705:0x86674,1,164);
        }
    }
}

void WriteCalendar(const Counts& totals,const std::vector<unsigned>& entries,
                   unsigned species,roster_sweep::Profile group) {
    roster_sweep::WriteCommands(totals.commands_seen,species,group);
    std::cout<<"room_callbacks "<<species<<' '<<static_cast<unsigned>(group);
    for(unsigned i=0;i<entries.size();++i)
        std::cout<<' '<<((entries[i]<<2)|totals.catalog_outcomes.at(i));
    std::cout<<std::endl;
}

// ROBO's night topic has separate draws for the sky direction and
// the adverb. Treat the two answers as independent inputs for each pair.
void RoboNightSky(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                  const recovered::PackageView& font,const std::vector<unsigned>& entries,Counts& totals) {
    constexpr unsigned topic=0x60382,rank=67;
    Check(entries.at(rank)==topic,"Robo constellation entry changed");
    const auto speech=talk_sweep::ReadSpeech(original);
    const auto& phrases=speech.phrases.at(0x24e6);
    constexpr unsigned compass[]{0xd470,0xd473,0xe322,0xe325,0xde1f,0xe328,0xde2b,0xe32d};
    Check(phrases.size()==9 && std::set<unsigned>(phrases.begin(),phrases.end()).size()==9,
          "Unexpected constellation descriptions");
    auto talk=std::make_unique<gameplay::RoomTalkState>(original);
    for(unsigned month=1;month<=12;++month) {
        talk->SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
            {2026,int(month),15,21,30})));
        const auto& season=speech.pool.at(0x9336+3*((month%12)/3));
        const auto when=season+"\x81\x41"+std::to_string(month)+"\x8c\x8e";
        const auto returned=totals.direct,accepted=totals.accepted,alternate=totals.alternate;
        for(unsigned direction=0;direction<8;++direction) {
            const auto& point=speech.pool.at(compass[direction]);
            for(unsigned phrase=0;phrase<9;++phrase) for(unsigned answer:{0u,1u}) {
                Paths paths{Draws::zero,false,true};
                TopicProbe visit;
                visit.draws[0x603f1]={8,direction};
                visit.draws[0x604ac]={9,phrase,0,talk_sweep::Kind::phrase};
                RunPath(*talk,actor,font,1,unsigned(entries.size()),rank,topic,paths,{answer},totals,
                        nullptr,nullptr,&visit);
                Check(visit.draws.at(0x603f1).used==1 && visit.draws.at(0x604ac).used==1 &&
                      visit.options.size()==1 && visit.options[0].size()==2 &&
                      visit.options[0][0]==speech.pool.at(0xe332) &&
                      visit.options[0][1].find(season)!=std::string::npos,"Wrong night sky prompt");
                visit.Expect(0x60501,when);
                visit.Expect(0x60527,point+"\x82\xcc\x8b\xf3\x82\xcc");
                visit.Expect(0x60527,speech.pool.at(phrases[phrase]));
            }
        }
        Check(totals.direct-returned==144 && totals.accepted-accepted==144 &&
              totals.alternate-alternate==72,"Incomplete constellation answers");
        std::cout<<"Robo sky month "<<month<<" season "<<(month%12)/3<<" directions 8 descriptions 9"
                 <<" returned "<<totals.direct-returned<<" second "<<totals.alternate-alternate<<'\n';
    }
}

// Check the night-time conversation that reads the date even when
// Robo still feels it is yesterday. No system time changes are needed.
void RoboLateDate(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                  const recovered::PackageView& font,const std::vector<unsigned>& entries,Counts& totals) {
    Check(entries.at(68)==0x6021b && entries.at(69)==0x60086,"Robo midnight callbacks moved");
    auto talk=std::make_unique<gameplay::RoomTalkState>(original);
    const auto speech=talk_sweep::ReadSpeech(*talk);
    const auto before=totals.direct,keys=totals.accepted,alternate=totals.alternate;
    constexpr unsigned weather[]{0x60254,0x6029b,0x602e5,0x6031c};
    for(int month=1;month<=12;++month) {
        talk->SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
            {2026,month,1,0,1})));
        const auto season=(month%12)/3;
        const auto when=std::to_string(month)+"\x8c\x8e";
        for(unsigned answer:{0u,1u}) {
            Paths paths{Draws::zero,false,true};
            TopicProbe visit;
            RunPath(*talk,actor,font,1,unsigned(entries.size()),68,entries[68],paths,{answer},totals,
                    nullptr,nullptr,&visit);
            for(unsigned i=0;i<4;++i)
                Check(visit.messages.count(weather[i])==(i==unsigned(season)),"Wrong late-night weather report");
            Check(visit.options.size()==1 && visit.options[0].size()==2 &&
                  visit.options[0][0]==speech.pool.at(0x9813) &&
                  visit.options[0][1]=="\x16"+std::to_string(month)+"\x16\x8c\x8e\x82\xbe\x82\xb5\x82\xc8",
                  "Wrong month in the prompt");
            visit.Expect(0x60359,when+"\x81\x41"+speech.pool.at(0x9336+3*season));
        }
    }
    Check(totals.direct-before==24 && totals.accepted-keys==24 &&
          totals.alternate-alternate==12,"Missing late-night weather reply");
    std::cout<<"Robo midnight weather months 12 returned "<<totals.direct-before
             <<" second "<<totals.alternate-alternate<<'\n';

    constexpr unsigned starts[]{0x600bb,0x600d0,0x600e5,0x600fe};
    constexpr unsigned ends[]{0x60149,0x60180,0x601aa,0x601eb};
    constexpr int dates[][3]{{2024,2,29},{2024,3,1},{2026,12,31},{2027,1,1}};
    for(const auto& [year,month,day]:dates) {
        talk->SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
            {year,month,day,0,1})));
        const auto date=std::to_string(month)+"\x8c\x8e"+std::to_string(day)+"\x93\xfa";
        const auto returned=totals.direct,asked=totals.accepted,second=totals.alternate;
        for(unsigned pair=0;pair<16;++pair) for(unsigned answer:{0u,1u}) {
            const unsigned start=pair/4,end=pair%4;
            Paths paths{Draws::zero,false,true};
            TopicProbe visit;
            visit.draws[0x600b2]={4,start};
            visit.draws[0x6013a]={4,end};
            // The common reaction helper asks for the player's opinion.
            // Vary its two labels independently of the two lines it follows.
            visit.draws[0x9748]={4,end,0,talk_sweep::Kind::phrase};
            visit.draws[0x974d]={4,start,0,talk_sweep::Kind::phrase};
            RunPath(*talk,actor,font,1,unsigned(entries.size()),69,entries[69],paths,{answer},totals,
                    nullptr,nullptr,&visit);
            Check(visit.draws.at(0x600b2).used==1 && visit.draws.at(0x6013a).used==1 &&
                  visit.draws.at(0x9748).used==1 && visit.draws.at(0x974d).used==1 &&
                  visit.options.size()==1 && visit.options[0].size()==2 &&
                  visit.options[0][0]==speech.pool.at(speech.phrases.at(0x2a7f).at(end)) &&
                  visit.options[0][1]==speech.pool.at(speech.phrases.at(0x2a84).at(start)) &&
                  visit.messages.count(answer?0x9888:0x97bd),"Wrong reply in the midnight date topic");
            for(unsigned i=0;i<4;++i)
                Check(visit.messages.count(starts[i])==(start==i) && visit.messages.count(ends[i])==(end==i),
                      "The opening and ending did not follow their respective draws");
            visit.Expect(0x60114,date);
            if(end==2) visit.Expect(0x601aa,date);
        }
        Check(totals.direct-returned==32 && totals.accepted-asked==32 &&
              totals.alternate-second==16,"Missing midnight calendar return");
        std::cout<<"Robo midnight date "<<year<<'-'<<month<<'-'<<day
                 <<" openings 4 endings 4 returned "<<totals.direct-returned<<" second "<<totals.alternate-second<<'\n';
    }
}

// Run one Monday through Sunday for each season. The three
// alternative replies use different locals (season, weekday, hour).
void RoboLateHours(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                   const recovered::PackageView& font,const std::vector<unsigned>& entries,Counts& totals) {
    Check(entries.at(71)==0x5fd75,"Robo late-hour callback moved");
    auto talk=std::make_unique<gameplay::RoomTalkState>(original);
    const auto speech=talk_sweep::ReadSpeech(*talk);
    constexpr int mondays[][2]{{1,5},{3,2},{6,1},{9,7}};
    constexpr unsigned lines[]{0x5fea7,0x5fec9,0x5fef8};
    for(const auto& [month,first]:mondays) {
        const auto returned=totals.direct,answered=totals.accepted,second=totals.alternate;
        for(int weekday=0;weekday<7;++weekday) {
            const int hour=(weekday+23)%24;
            talk->SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
                {2026,month,first+weekday,hour,7})));
            const std::string values[]{"\x16"+speech.pool.at(0x9336+3*((month%12)/3))+"\x16",
                speech.pool.at(0x9342+3*weekday)+"\x97\x6a\x93\xfa","\x16"+std::to_string(hour)+"\x16\x8e\x9e"};
            for(unsigned ending=0;ending<3;++ending) for(unsigned answer:{0u,1u}) {
                Paths paths{Draws::zero,false,true};
                TopicProbe visit;
                visit.draws[0x5fe9e]={3,ending};
                RunPath(*talk,actor,font,1,unsigned(entries.size()),71,entries[71],paths,{answer},totals,
                        nullptr,nullptr,&visit);
                Check(visit.draws.at(0x5fe9e).used==1 && visit.options.size()==1 &&
                      visit.options[0].size()==2 && visit.options[0][0]==speech.pool.at(0xe305) &&
                      visit.options[0][1]==speech.pool.at(0xe310),"Wrong late-night question");
                for(unsigned i=0;i<3;++i)
                    Check(visit.messages.count(lines[i])==(ending==i),"Unexpected reason for staying awake");
                visit.Expect(lines[ending],values[ending]);
            }
        }
        Check(totals.direct-returned==42 && totals.accepted-answered==42 &&
              totals.alternate-second==21,"Missing late-night return");
        std::cout<<"Robo awake month "<<month<<" monday "<<first<<" days 7 reasons 3 returned "
                 <<totals.direct-returned<<" second "<<totals.alternate-second<<'\n';
    }
}

// The same phrase list is used in three night topics, at different
// sites and around different dictionary lookups.
void RoboLatePhrases(const gameplay::RoomTalkState& original,const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,const std::vector<unsigned>& entries,Counts& totals) {
    Check(entries.at(70)==0x5ff1a && entries.at(72)==0x5fc3e,"Robo midnight topics moved");
    auto talk=std::make_unique<gameplay::RoomTalkState>(original);
    talk->SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
        {2026,1,1,0,45})));
    const auto speech=talk_sweep::ReadSpeech(*talk);
    constexpr unsigned lines[]{0x5ffcc,0x6001f,0x60054};
    const auto returned=totals.direct,asked=totals.accepted;
    for(unsigned phrase=0;phrase<9;++phrase) {
        const auto description="\x16"+speech.pool.at(speech.phrases.at(0x24e6).at(phrase))+"\x16";
        for(unsigned ending=0;ending<3;++ending) {
            Paths paths{Draws::zero,false,true};
            TopicProbe visit;
            visit.draws[0x5ff4e]={9,phrase,0,talk_sweep::Kind::phrase};
            visit.draws[0x5ffb5]={3,ending};
            RunPath(*talk,actor,font,1,unsigned(entries.size()),70,entries[70],paths,{},totals,
                    nullptr,nullptr,&visit);
            Check(visit.draws.at(0x5ff4e).used==1 && visit.draws.at(0x5ffb5).used==1 &&
                  visit.options.empty() && visit.messages.count(0x5ff59) &&
                  visit.messages.count(0x60006)==(ending==1),"Wrong midnight remark");
            for(unsigned i=0;i<3;++i)
                Check(visit.messages.count(lines[i])==(i==ending),"Wrong reply about being alone");
            visit.Expect(0x5ff8a,description);
        }
        Paths paths{Draws::zero,false,true};
        TopicProbe visit;
        visit.draws[0x5fc72]={9,phrase,0,talk_sweep::Kind::phrase};
        RunPath(*talk,actor,font,1,unsigned(entries.size()),72,entries[72],paths,{},totals,
                nullptr,nullptr,&visit);
        Check(visit.draws.at(0x5fc72).used==1 && visit.options.empty() &&
              visit.messages.count(0x5fc79) && visit.messages.count(0x5fcae) &&
              visit.messages.count(0x5fce5) && visit.messages.count(0x5fd2a) &&
              visit.messages.count(0x5fd57),"Truncated late-night advice");
        visit.Expect(0x5fc87,description);
    }
    Check(totals.direct-returned==36 && totals.accepted==asked,"Wrong number of late-night comments");
    std::cout<<"Robo midnight phrases 9 endings 3 advice 9 returned "<<totals.direct-returned<<'\n';
}

// Expected eligibility for this fixture only. A card supplies one person.
// Each of the two lessons about people supplies a different name.
bool ExpectedInvitation(unsigned species,unsigned index,unsigned mask) {
    if(species==2 && index==15) return (mask&8)!=0;
    Check(species==0,"Unexpected resident in the calendar prerequisites");
    const unsigned people=(mask&1)+((mask>>1)&1)+(mask>>3);
    const unsigned words=people+((mask>>2)&1);
    switch(index) {
    case 117: case 127: return people>=2;
    case 118: return words>=1;
    case 123: case 131: return words>=2;
    case 128: return people>=1;
    default: throw std::runtime_error("Unexpected calendar prerequisite");
    }
}

// Test each missing invitation with every subset of the three lessons and
// the real friend interview. Each household starts from the same pre-lesson state.
void CalendarRequirements(const std::filesystem::path& dir,const recovered::PackageView& font,
                          unsigned species,const gameplay::RoomTalkState& original,
                          const gameplay::ColdRoomActor& actor,const std::vector<unsigned>& entries,
                          const std::array<Answers,3>& routes,const std::vector<unsigned char>& initial) {
    std::vector<unsigned> refused;
    for(unsigned i=0;i<entries.size();++i)
        if(initial[i]==2) refused.push_back(i);
    Check(refused.size()==(species==0 ? 6u : species==2 ? 1u : 0u),"Initial calendar refusals changed");
    if(refused.empty()) return;
    ObservedProgram seen;
    for(unsigned mask=0;mask<16;++mask) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
        auto& talk=state->talk;
        auto& body=state->body;
        unsigned next=163,answers=0;
        for(unsigned i=0;i<routes.size();++i) if(mask&(1u<<i)) {
            answers+=capacity_test::Lesson(talk,body,font,i,next,false,routes[i][0]+1,&routes[i]);
            const auto& words=talk.vocabulary();
            Check((words.FieldInt(next,0)&0x24)==0x24 && words.FieldInt(next,7)==(i==2 ? 16 : 4) &&
                  words.FieldInt(next,8)==(i==0 ? 18 : 34) && words.FieldInt(next,12)==132,
                  "Calendar prerequisite changed its recorded word");
            ++next;
        }
        gameplay::RoomInventory inventory;
        if(mask&8) PrepareDisclosedCard(dir,font,species,talk,body,inventory,species==2);
        auto& words=talk.vocabulary();
        if(mask) words.BeginConversation();
        Check(!words.HasField(next,1) && gameplay::CountIntroductionFriends(words)==((mask&8) ? 1 : 0),
              "Calendar prerequisites leaked between households");
        std::cout<<"Calendar inputs "<<species<<" mask "<<mask<<" lessons "<<next-163
                 <<" answers "<<answers<<" friends "<<gameplay::CountIntroductionFriends(words)<<'\n';
        for(const auto index:refused) {
            roster_sweep::Plan plan{entries[index]};
            roster_sweep::Counts stats;
            roster_sweep::CalendarBranches(talk,body,font,species,index,plan,stats,seen);
            const bool eligible=ExpectedInvitation(species,index,mask);
            Check(eligible ? stats.trials==stats.direct && stats.labels>0 :
                  stats.refused==1 && !stats.direct && !stats.labels,
                  "Calendar eligibility disagrees with the completed lessons and interview");
            std::cout<<"Calendar requirement "<<species<<" index "<<index<<" entry "<<plan.root
                     <<" mask "<<mask<<" paths "<<stats.trials<<" direct "<<stats.direct<<" declines "<<stats.refused
                     <<" sites "<<plan.sites.size()<<" choices "<<stats.planned<<" labels "<<stats.labels
                     <<" expired "<<stats.timeouts<<'\n';
        }
    }
    if(!species) {
        CheckToroLunch(dir,font,original,actor,seen);
        CheckDecemberLayers(dir,font,original,actor,seen);
        CheckPenultimateTopics(dir,font,original,actor,seen);
    } else if(species==2) {
        CheckUsagiCalendarClothes(dir,font,original,actor,seen);
        CheckUsagiAugustPlace(dir,font,original,actor,seen);
    }
    roster_sweep::WriteCommands(seen,species,roster_sweep::Profile::catalog_inputs);
}

void CalendarAfterLessons(const std::filesystem::path& dir,const recovered::PackageView& font,
                          unsigned species,const gameplay::RoomTalkState& original,
                          const gameplay::ColdRoomActor& actor,const std::vector<unsigned>& entries) {
    auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{original,actor});
    auto& talk=state->talk;
    auto& body=state->body;
    // Two different people and one action, each with a positive preference.
    const std::array<Answers,3> routes{Answers{1,0,2,0,0,0},Answers{1,0,3,1,2,0},Answers{5,1,2}};
    unsigned answers=0;
    for(unsigned i=0;i<routes.size();++i)
        answers+=capacity_test::Lesson(talk,body,font,i,163+i,false,routes[i][0]+1,&routes[i]);
    gameplay::RoomInventory inventory;
    PrepareDisclosedCard(dir,font,species,talk,body,inventory,species==2);
    auto& words=talk.vocabulary();
    words.BeginConversation();
    for(unsigned i:{163u,164u,165u})
        Check((words.FieldInt(i,0)&0x24)==0x24 && words.FieldInt(i,7)==(i==165 ? 16 : 4) &&
              words.FieldInt(i,8)==(i==163 ? 18 : 34) && words.FieldInt(i,12)==132,
              "Calendar lesson did not reach its intended role");
    if(!species) {
        for(auto key:{0xe003,0xe012,0xe108,0xe117,0xe126})
            Check(words.CountMatches(key)==3 && words.MatchesPredicate(163,key) && words.MatchesPredicate(164,key),
                  "Missing two distinct people for Toro's calendar");
        for(auto key:{0xe0ab,0xe0b7,0xe192,0xe1a4})
            Check(words.CountMatches(key)==4 && words.MatchesPredicate(165,key),
                  "Missing the learned activity for Toro's calendar");
    } else if(species==2)
        Check(words.MatchesPredicate(601,0x8469),"Missing disclosed relationship for Usagi's calendar");
    Counts totals;
    totals.catalog_outcomes.resize(entries.size());
    for(unsigned rank=0;rank<entries.size();++rank) {
        const auto before=totals.direct;
        Paths paths{Draws::zero,false,true};
        for(size_t trial=0;trial<paths.pending.size();++trial)
            RunPath(talk,body,font,species,unsigned(entries.size()),rank,entries[rank],
                    paths,paths.pending[trial],totals);
        Check(totals.direct>before && totals.catalog_outcomes.at(rank)==1,
              "A resident calendar entry failed to return directly");
    }
    std::cout<<"calendar_resident actor="<<species<<" lessons=3 lesson_answers="<<answers<<" entries="<<entries.size()
             <<" paths="<<totals.runs<<" direct="<<totals.direct<<" refused="<<totals.refused
             <<" answers="<<totals.accepted<<" alternate="<<totals.alternate<<std::endl;
    if(species==1) {
        RoboNightSky(talk,body,font,entries,totals);
        RoboLateDate(talk,body,font,entries,totals);
        RoboLateHours(talk,body,font,entries,totals);
        RoboLatePhrases(talk,body,font,entries,totals);
    }
    roster_sweep::CalendarDecisions(talk,body,font,species,entries,totals.commands_seen,
                                     totals.catalog_outcomes,true);
    WriteCalendar(totals,entries,species,roster_sweep::Profile::catalog_resident);
    Counts fresh;
    fresh.catalog_outcomes.resize(entries.size());
    roster_sweep::CalendarDecisions(original,actor,font,species,entries,fresh.commands_seen,
                                    fresh.catalog_outcomes,false);
    WriteCalendar(fresh,entries,species,roster_sweep::Profile::catalog_untrained);
    CalendarRequirements(dir,font,species,original,actor,entries,routes,fresh.catalog_outcomes);
    Check(totals.direct==totals.runs && totals.alternate,"Unresolved resident calendar");
}

// Run ordinary calls using a resident dictionary, a local card interview,
// or calendar. A drawn question that immediately retries cannot meet a positive case.
template<class SetUp>
void CheckTopicConditions(const std::filesystem::path& dir, const recovered::PackageView& font,
                          unsigned actor, const gameplay::RoomTalkState& base,
                          const gameplay::ColdRoomActor& body, const gameplay::RoomFallbackList& roster,
                          gameplay::AcceptedProfile& profile, SetUp& initialize) {
    roster_sweep::Counts calls;
    calls.dispatch.enabled=true;
    ObservedProgram second,third,backup;
    calls.after_decline=&second;
    unsigned tested=0;
    const auto run=[&](const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& model,
                       unsigned rank,bool accept,unsigned context) {
        auto copy=roster;
        const auto root=copy.Consume(rank);
        const auto before=calls.trials, returned=calls.direct;
        const auto prior=calls.dispatch;
        roster_sweep::Exercise(font,actor,rank,talk,model,roster,root,calls,true);
        const auto paths=calls.trials-before, direct=calls.direct-returned;
        std::cout<<"topic_condition actor="<<actor<<" rank="<<rank<<" state="<<context
                 <<" paths="<<paths<<" direct="<<direct<<" errors="<<calls.errors
                 <<" accepted="<<calls.dispatch.accepted-prior.accepted
                 <<" retries="<<calls.dispatch.reselected-prior.reselected
                 <<" declines="<<calls.dispatch.declined-prior.declined
                 <<" fallback="<<calls.dispatch.last_resort-prior.last_resort<<std::endl;
        Check(paths && !calls.errors && (accept ? direct==paths : !direct),"Unexpected ordinary topic outcome");
        ++tested;
    };
    // Each run starts with the resident's current selector. Descending ranks stay
    // stable when a declined entry is removed from the candidate list.
    const auto three_draws=[&](const gameplay::RoomTalkState& talk,const gameplay::ColdRoomActor& model,
                               std::array<unsigned,3> ranks,const char* context) {
        const auto& available=talk.fallback_list();
        for(bool exhaust:{false,true}) {
            if(exhaust && !ranks[2]) break;
            auto cold=available;
            const auto first=cold.Consume(ranks[0]);
            auto fresh=available;
            Check(cold.Consume(ranks[1])==fresh.Consume(ranks[1]),"Second condition gate moved");
            fresh=available;
            const unsigned last=exhaust ? ranks[2] : 0;
            Check(cold.Consume(last)==fresh.Consume(last),"Third condition gate moved");
            roster_sweep::Counts checks;
            checks.dispatch.enabled=true;
            checks.after_decline=exhaust?&backup:&third;
            roster_sweep::Plan plan{first};
            roster_sweep::Trial(font,actor,ranks[0],talk,model,available,plan,{},checks,
                                nullptr,0,{ranks[1],last});
            const auto& d=checks.dispatch;
            Check(checks.trials==1 && !checks.errors && !checks.direct && checks.retried==1 &&
                  checks.retry_steps==2 && d.accepted==unsigned(!exhaust) && d.reselected==2 &&
                  d.declined==2u+exhaust && d.last_resort==unsigned(exhaust) && !checks.messages.empty(),
                  "Expected third topic or fallback and a full return");
            std::cout<<"topic_retry actor="<<actor<<" "<<context
                     <<" first="<<ranks[0]<<" second="<<ranks[1]<<" last="<<last<<" declines="<<d.declined
                     <<" accepted="<<d.accepted<<" fallback="<<d.last_resort<<" returned=1"<<std::endl;
        }
    };
    // Two day-three entries and one friend question before the first interview.
    restored_contact::StockLookups(base,body,font,actor);
    if(actor==0) three_draws(base,body,{847,846,26},"day=1");
    if(actor==1) three_draws(base,body,{268,267,266},"day=1");
    if(actor==2) {
        // Usagi writes these three marks on the first pass. Return to the
        // same resident after those topics leave the 100-entry history.
        auto talk=base;
        auto model=body;
        auto marks=[&]() {
            return talk.ContactHistoryTables().at(1).children.at(0).children.at(0).word & 0x1c0u;
        };
        Check(!marks(),"Usagi already knew the three topics before the first visit");
        roster_history::Verify(dir,font,actor,talk,model,roster,nullptr,true);
        const auto& current=talk.fallback_list();
        Check(marks()==0x1c0 && current.CandidateCount()==390,"Expected three ordinary repeat flags");
        auto copy=current;
        Check(copy.Consume(236)==0x33f8d && copy.Consume(235)==0x34061 && copy.Consume(234)==0x341ba,
              "Wrong eligible topics after the last hundred conversations");
        roster_sweep::Counts checks;
        checks.dispatch.enabled=true;
        checks.after_decline=&second;
        roster_sweep::Plan plan{0x33f8d};
        roster_sweep::Trial(font,actor,236,talk,model,current,plan,{},checks);
        const auto& d=checks.dispatch;
        Check(checks.trials==1 && !checks.errors && !checks.direct && checks.retried==1 &&
              checks.retry_steps==1 && d.accepted==1 && d.reselected==1 && d.declined==1 &&
              !d.last_resort && !checks.messages.empty(),"Expected an ordinary second choice for Usagi");
        std::cout<<"topic_repeat actor=2 history=490 flags="<<marks()<<" first=236 second=0 declines="
                 <<d.declined<<" accepted="<<d.accepted<<" returned=1"<<std::endl;
        three_draws(talk,model,{236,235,234},"history=490");
    }
    if(actor==0 || actor==2 || actor==4) {
        const auto rank=actor==0 ? 26u : 4u;
        const auto filter=actor==0 ? 0xc563u : actor==2 ? 0x8217u : 0x86a9u;
        auto talk=base;
        auto model=body;
        gameplay::RoomInventory inventory;
        auto& contacts=talk.vocabulary();
        contacts.BeginConversation();
        const auto eligible=[&] {
            for(unsigned g=0;g<contacts.PredicateGroupCount(filter);++g)
                if(contacts.MatchesPredicate(601,filter,g)) return true;
            return false;
        };
        Check(!eligible(),"Unexpected contact before local interview");
        if(actor!=2) run(talk,model,rank,false,0);
        PrepareDisclosedCard(dir,font,actor,talk,model,inventory);
        contacts.BeginConversation();
        Check(eligible(),"Matching contact absent after local interview");
        run(talk,model,rank,true,1);
    }
    if(actor==1) {
        run(base,body,272,false,0);
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,body});
        // The sixth class with answers 2,3 supplies both fields used by C4C2.
        // Callback 43 must set the remembered response before the second draw.
        const Answers path{5,1,2};
        capacity_test::Lesson(state->talk,state->body,font,0,163,false,path.front()+1,&path);
        auto& words=state->talk.vocabulary();
        words.BeginConversation();
        Check(words.FieldInt(163,7)==16 && words.FieldInt(163,8)==34 &&
              words.MatchesPredicate(163,0xc4c2),"Missing word for Robo's first-day callback");
        gameplay::RoomTopicTable table;
        std::string error;
        if(!table.Load(dir,gameplay::RoomTopicTable::Actor::robo,0,error))
            throw std::runtime_error(error);
        recovered::RngNativeOwner rng;
        rng.ApplyInitializerTimeT32(20261221+actor,1,"Robo first day topics");
        Counts log;
        bool applied=false;
        for(unsigned n=0;n<20;++n) {
            const auto next=table.Select(1,false,rng);
            Check(next.topic_pc && next.selected_row,"Missing first-day topic");
            Paths paths{Draws::zero,false,true};
            RunPath(state->talk,state->body,font,actor,0,*next.selected_row,*next.topic_pc,paths,{},log,nullptr,state.get());
            if (*next.topic_pc!=0x62d21) continue;
            Check(*next.selected_row==43 && log.direct==log.runs,"Missing Robo callback");
            applied=true;
            std::cout<<"robo_catalog row="<<*next.selected_row<<" visits="<<log.runs<<" answers="<<log.accepted<<std::endl;
            break;
        }
        Check(applied,"Robo catalog did not select row 43");
        run(state->talk,state->body,272,true,1);
    }
    if(actor==3) {
        // Both partner relationships suppress rank 261. First decline the
        // fifth-day subject, then test the lesson before accepting rank 0.
        for(unsigned relation:{1u,3u}) {
            auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,body});
            const Answers path{1,0,relation,0,0,0};
            capacity_test::Lesson(state->talk,state->body,font,0,163,false,2,&path);
            const auto& words=state->talk.vocabulary();
            Check(words.FieldInt(163,7)==4 && words.FieldInt(163,8)==(relation==1 ? 14 : 34) &&
                  words.MatchesPredicate(163,0x5d23,relation==1 ? 1 : 0),"Missing Inu partner name");
            auto copy=state->talk.fallback_list();
            Check(copy.Consume(479)==0x18073 && copy.Consume(261)==0x3244e,"Unexpected Inu selector order");
            three_draws(state->talk,state->body,{479,261,0},relation==1 ? "partner=14" : "partner=34");
            restored_contact::InuThird(state->talk,state->body,font,words.FieldInt(163,8));
        }
        for(int day:{4,5}) {
            auto talk=base;
            talk.SetRoomDay(day);
            talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({2026,11,18+day,12,0})));
            run(talk,body,479,day==5,day);
        }
    }
    if(actor==4) {
        for(int month:{6,7,9,10,11,12,2,3}) {
            auto state=std::make_unique<ReturnedVisit>();
            profile.adopted_at[5]=month;
            initialize(state->talk,state->body,2,12);
            if(month==6) three_draws(state->talk,state->body,{417,412,409},"month=6");
            if(month>=6 && month<=10) {
                for(unsigned rank:{409u,412u,417u,418u,421u,427u})
                    run(state->talk,state->body,rank,month==7 || month==9,month);
            } else {
                for(unsigned rank:{419u,420u})
                    run(state->talk,state->body,rank,month==2 || month==12,month);
            }
        }
    }
    Check(tested && calls.direct && !calls.errors && !calls.unreached && !calls.sampled_out,"Incomplete conditions");
    constexpr unsigned replacements[]{131,37,0,31,1445};
    Check(calls.retried==replacements[actor] && calls.retry_steps==calls.retried &&
          calls.dispatch.accepted==calls.direct+calls.retried && !calls.dispatch.last_resort &&
          !second.sites.empty() && !third.sites.empty() &&
          backup.sites.empty()==(actor==3),"Unexpected replacement conversation trace");
    using roster_sweep::Profile;
    roster_sweep::WriteCommands(calls.commands_seen,actor,Profile::conditions);
    roster_sweep::WriteCommands(second,actor,Profile::second_choice);
    roster_sweep::WriteCommands(third,actor,Profile::third_choice);
    if(actor!=3) {
        roster_sweep::WriteCommands(backup,actor,Profile::backup);
    }
}


// Each trial runs a copy of the resident. Keep the actual lesson output
// across sweeps of the same words, resetting to the initial resident for
// each new set. A completed trial cannot supply a word to its sibling.
void SweepProfiles(const recovered::PackageView& font,unsigned species,
                   const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& base_actor,
                   const gameplay::RoomFallbackList& roster) {
    using roster_sweep::Profile;
    auto first=roster_sweep::Verify(font,species,base,base_actor,roster,{});
    const auto sweep=[&](const auto& talk,const auto& body,Profile profile) {
        const auto snapshot=[&] {
            return gameplay::EncodeKscSaveGraph(talk.vocabulary().DictionarySaveTable().children.at(0));
        };
        const auto prior=snapshot();
        const auto counts=roster_sweep::Verify(font,species,talk,body,roster,{},profile);
        Check(prior==snapshot(),"Replaying a contact changed the starting dictionary");
        roster_sweep::Compare(first,counts,species,profile);
    };
    {
        auto talk=base;
        auto body=base_actor;
        unsigned questions=0;
        // Use the ordinary lesson controller for all eighteen categories. Choice
        // nineteen is the restart action, already exercised by the lesson test.
        constexpr int classes[]{1,4,8,8,2,32,64,128,512,1024,2048,4096,8192,8192,16384,32768,65536,131072};
        constexpr int details[]{18,6,4,26,2,18,32,2,2,4,2,10,2,8,0,24,0,0};
        for(unsigned n=0;n<std::size(classes);++n) {
            questions+=capacity_test::Lesson(talk,body,font,n,163+n,false,n+1);
            const auto& words=talk.vocabulary();
            if(words.FieldInt(163+n,7)!=classes[n] || words.FieldInt(163+n,8)!=details[n]) {
                std::cerr<<"Lesson class "<<n+1<<" fields "<<words.FieldInt(163+n,7)
                         <<" "<<words.FieldInt(163+n,8)<<std::endl;
                throw std::runtime_error("Mismatched taught class");
            }
        }
        std::cout<<"Warm roster actor "<<species<<" lessons "<<std::size(classes)<<" questions "<<questions
                 <<" first 163 last 180"<<std::endl;
        sweep(talk,body,Profile::categories);
    }

    TeachingPaths paths,before;
    CheckLessonChoices(base,base_actor,font,species,&paths,&before);
    {
        auto talk=base;
        auto body=base_actor;
        unsigned questions=0;
        Check(paths.size()==81,"Unexpected number of distinct lesson subtypes");
        unsigned index=0;
        for(unsigned pass=0;pass<2;++pass) for(const auto& [kind,path]:paths) {
            const unsigned row=163+index;
            questions+=capacity_test::Lesson(talk,body,font,index,row,false,path.front()+1,&path);
            const auto& words=talk.vocabulary();
            if(words.FieldInt(row,7)!=kind.first || words.FieldInt(row,8)!=kind.second) {
                std::cerr<<"Expected subtype "<<kind.first<<' '<<kind.second<<" row "<<row<<" received "
                         <<words.FieldInt(row,7)<<' '<<words.FieldInt(row,8)<<" path";
                for(auto n:path) std::cerr<<' '<<n+1;
                throw std::runtime_error("Mismatched learned subtype");
            }
            ++index;
        }
        std::cout<<"Subtype roster actor "<<species<<" pairs "<<paths.size()<<" lessons "<<index
                 <<" answers "<<questions<<" first 163 last "<<162+index<<std::endl;
        sweep(talk,body,Profile::pairs);
        RepeatForTraits(talk,body,font,species,81,2);
        sweep(talk,body,Profile::traits);
    }
    {
        auto talk=base;
        auto body=base_actor;
        unsigned questions=0;
        // Use the last five-way question of each complete path. Repeat all
        // five choices, including the neutral answer, for every subtype.
        Check(before.size()==81 && paths.size()==81,"Missing a preference question");
        unsigned index=0;
        std::map<unsigned,int> preferences;
        for(unsigned option=0;option<5;++option) for(const auto& [kind,route]:before) {
            auto path=route;
            path.push_back(option);
            const unsigned row=163+index;
            questions+=capacity_test::Lesson(talk,body,font,index,row,false,path.front()+1,&path);
            const auto& words=talk.vocabulary();
            int value=words.FieldInt(row,12)&0x1e;
            const auto entry=preferences.try_emplace(option,value).first;
            if(words.FieldInt(row,7)!=kind.first || words.FieldInt(row,8)!=kind.second ||
               entry->second!=value) {
                std::cerr<<"Expected type "<<kind.first<<' '<<kind.second<<" choice "<<option<<" row "<<row
                         <<" received "<<words.FieldInt(row,7)<<' '<<words.FieldInt(row,8)
                         <<' '<<words.FieldInt(row,12)<<" path";
                for(auto n:path) std::cerr<<' '<<n+1;
                throw std::runtime_error("Mismatched learned preference");
            }
            ++index;
        }
        std::set<int> unique;
        std::cout<<"Ratings actor "<<species<<" recipes "<<before.size()<<" lessons "<<index<<" answers "<<questions;
        for(const auto& [option,value]:preferences) {
            std::cout<<' '<<option<<'='<<value;
            unique.insert(value);
        }
        std::cout<<std::endl;
        Check(unique==std::set<int>{0,2,4,8,16} && index==405,"Incomplete preferences");
        sweep(talk,body,Profile::ratings);
        RepeatForTraits(talk,body,font,species,81,5);
        sweep(talk,body,Profile::rated_traits);
    }
}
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
        talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({
            int(profile.adopted_at[6]),int(profile.adopted_at[5]),int(profile.adopted_at[4]),hour,0})));
        body.EnterWithoutInvitation();
        for (unsigned i=0;i<512 && !body.entrance_finished();++i)
            if (!body.Advance()) throw std::runtime_error(body.error());
        Check(body.entrance_finished(),"No actor entrance before fallback suite");
    };
    gameplay::RoomTalkState base;
    gameplay::ColdRoomActor base_actor;
    initialize(base,base_actor,2,12);
    // Each copy shares its starting room's dispatch log. Fresh rooms created by
    // the same test get their own log. Publish the union only after all checks.
    using Route=roster_sweep::Profile;
    std::vector<std::shared_ptr<const gameplay::RoomScriptVisits>> rooms;
    const auto tracked=[&](auto& talk,auto& body,unsigned period,int hour) {
        initialize(talk,body,period,hour);
        rooms.push_back(talk_sweep::Track(talk,true));
    };
    ObservedProgram seen;
    const auto verify=[&](Route route,auto exercise) {
        rooms.push_back(talk_sweep::Track(base,true));
        exercise();
        for(const auto& log:rooms) RecordProgram(seen,*log);
        roster_sweep::WriteCommands(seen,species,route);
    };
    if(mode=="guest-topics") return verify(Route::guests,[&]{
        CheckGuestTopics(base,font,species,dir,base_actor,*rooms.back());
    });
    if(mode=="earned-trips") return verify(Route::earned,[&]{
        CheckEarnedTrips(base,font,species,tracked);
        if(species==1) {
            const auto prior=profile.gender;
            for(unsigned gender:{0u,1u}) {
                profile.gender=gender;
                CheckRoboSouvenirName(dir,font,gender,initialize,seen);
            }
            profile.gender=prior;
        }
    });
    if(mode=="trip-series") return verify(Route::series,[&]{
        CheckCumulativeTrips(base,base_actor,font,species,tracked);
    });
    if(mode=="familiar-trips") return verify(Route::familiar,[&]{
        CheckKnownTrips(base,base_actor,font,species,tracked);
    });
    if(mode=="travel-periods") return verify(Route::periods,[&]{
        CheckTravelPeriods(base,base_actor,font,species,tracked);
    });
    if(mode=="invitation") {
        if(species==0 || species==3 || species==4) {
            const auto prior=profile.adopted_at;
            const auto date=[&](unsigned year,unsigned month,unsigned day) {
                profile.adopted_at={0,0,0,12,day,month,year};
                auto state=std::make_unique<ReturnedVisit>();
                initialize(state->talk,state->body,2,12);
                if(species==0) calendar_contact::MonthBoundary(state->talk,state->body,font,month,day,seen);
                else calendar_contact::StudyOrSale(state->talk,state->body,font,species,month,day,seen);
                if(species==3 && day==9 && month!=11)
                    calendar_contact::InuSeasonQuestion(dir,state->talk,state->body,font,month,seen);
                std::cout<<"Calendar date "<<year<<'-'<<month<<'-'<<day
                         <<(species==0?" prompts 2 answers 4 returned 4\n":" prompts 1 answers 2 returned 2\n");
            };
            for(unsigned month=1;month<=12;++month)
                for(unsigned day:{9u,10u,20u,21u}) date(2026,month,day);
            date(2024,2,29);
            date(2026,2,28);
            date(2026,3,1);
            date(2026,12,31);
            profile.adopted_at=prior;
        }
        if(species==0 || species==1 || species==3) {
            const auto prior=profile.adopted_at;
            profile.adopted_at={0,0,0,0,19,11,2026};
            for(unsigned hour=0;hour<24;++hour) {
                constexpr unsigned minutes[]{0,7,59};
                const auto minute=minutes[hour%3];
                auto state=std::make_unique<ReturnedVisit>();
                initialize(state->talk,state->body,2,int(hour));
                state->talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8({
                    2026,11,19,int(hour),int(minute)})));
                const auto check=species==0 ? calendar_contact::Clock :
                                 species==1 ? calendar_contact::RoboClock : calendar_contact::InuClock;
                check(state->talk,state->body,font,hour,minute,seen);
                if(species==3 && hour==7)
                    calendar_contact::InuSeasonQuestion(dir,state->talk,state->body,font,11,seen);
            }
            profile.adopted_at=prior;
        }
        if(species==0 || species==1) {
            for(unsigned month=1;month<=12;++month) {
                profile.adopted_at[5]=month;
                auto state=std::make_unique<ReturnedVisit>();
                initialize(state->talk,state->body,2,12);
                if(species) calendar_contact::Robo(state->talk,state->body,font,month,seen);
                else calendar_contact::Toro(state->talk,state->body,font,month,seen);
                std::cout<<"Calendar actor "<<species<<" month "<<month<<" season "<<(month%12)/3
                         <<" answers 14 returned 8\n";
                if(!species) calendar_contact::ToroSeasonQuestion(dir,state->talk,state->body,font,month,seen);
            }
            profile.adopted_at[5]=11;
        }
        if(species==0) {
            const auto prior=profile.gender;
            for(unsigned gender:{0u,1u}) {
                profile.gender=gender;
                auto state=std::make_unique<ReturnedVisit>();
                initialize(state->talk,state->body,2,12);
                const auto trace=talk_sweep::Track(state->talk,true);
                const Answers path{5u,0u,gender,0u,0u,0u,0u,0u};
                const auto accepted=capacity_test::Lesson(state->talk,state->body,font,0,163,false,6,&path);
                Check(accepted==path.size(),"Missing an action lesson answer");
                RepeatForTraits(state->talk,state->body,font,0,1,1);
                CheckToroAction(state->talk,state->body,font,gender,seen);
                RecordProgram(seen,*trace);
            }
            profile.gender=prior;
            CheckToroTitleReplies(base,base_actor,font,seen);
            CheckToroPurchasePlans(base,base_actor,font,seen);
            CheckToroShoppingTrip(base,base_actor,font,seen);
            CheckToroFreeTime(base,base_actor,font,seen);
            CheckToroLottery(base,base_actor,font,seen);
        }
        if(species==1) {
            const auto prior=profile.gender;
            for(unsigned gender:{0u,1u}) {
                profile.gender=gender;
                auto state=std::make_unique<ReturnedVisit>();
                initialize(state->talk,state->body,2,12);
                const auto trace=talk_sweep::Track(state->talk,true);
                const Answers path{0u,0u,0u,0u,1-gender,0u,0u,0u,0u};
                const auto answers=capacity_test::Lesson(state->talk,state->body,font,0,163,false,1,&path);
                Check(answers==path.size(),"Missing a Robo name answer");
                RepeatForTraits(state->talk,state->body,font,1,1,1);
                CheckRoboComparison(state->talk,state->body,font,gender,seen);
                RecordProgram(seen,*trace);
            }
            profile.gender=prior;
        }
        if(species==2) {
            CheckMonthlyRanking(base,base_actor,font,0,seen);
            profile.gender=1;
            gameplay::RoomTalkState other;
            gameplay::ColdRoomActor body;
            initialize(other,body,2,12);
            CheckMonthlyRanking(other,body,font,1,seen);
            profile.gender=0;
            for(unsigned month=1;month<=12;++month) {
                profile.adopted_at[5]=month;
                auto state=std::make_unique<ReturnedVisit>();
                initialize(state->talk,state->body,2,12);
                CheckSeasonQuestion(state->talk,state->body,font,month,seen);
                calendar_contact::Usagi(state->talk,state->body,font,month,seen);
            }
            profile.adopted_at[5]=11;
            CheckUsagiShowplace(base,base_actor,font,seen);
            CheckUsagiFeatures(base,base_actor,font,seen);
            CheckUsagiPlaceReplies(dir,base,base_actor,font,seen);
            CheckUsagiEditors(base,base_actor,font,seen);
            CheckUsagiStoredDraws(base,base_actor,font,seen);
            CheckUsagiJobs(base,base_actor,font,0,seen);
            CheckUsagiJobs(other,body,font,1,seen);
            CheckUsagiComparison(base,base_actor,font,0,seen);
            CheckUsagiComparison(other,body,font,1,seen);
            for(unsigned gender:{0u,1u}) {
                auto student=std::make_unique<ReturnedVisit>(ReturnedVisit{
                    gender?other:base,gender?body:base_actor});
                const Answers path{0u,0u,0u,0u,gender,0u,0u,0u,0u};
                const auto trace=talk_sweep::Track(student->talk,true);
                const auto accepted=capacity_test::Lesson(student->talk,student->body,font,0,163,false,1,&path);
                const auto& words=student->talk.vocabulary();
                std::cout<<"Comparison lesson profile "<<gender<<" answers "<<accepted<<" returned 1\n";
                Check(accepted==path.size() && words.FieldInt(163,7)==1 &&
                      (words.FieldInt(163,9)&3)==(gender?2:1) && (words.FieldInt(163,12)&4),
                      "Missing the eligible comparison name");
                CheckUsagiComparison(student->talk,student->body,font,gender,seen);
                RecordProgram(seen,*trace);
            }
        }
        if(species==3) {
            const auto prior=profile;
            for(int year:{2016,2006,1980,1926}) for(int day:{20,19,18}) {
                profile=gameplay::AdoptProfile(species,prior.nickname,prior.player,prior.gender,
                                               year,11,day,prior.blood,prior.phone,prior.adopted_at);
                auto state=std::make_unique<ReturnedVisit>();
                initialize(state->talk,state->body,2,12);
                CheckAgeQuestion(state->talk,state->body,font,year,day,seen);
            }
            profile=prior;
        }
        if(species==1) {
            CheckRoboShow(base,base_actor,font,seen);
            CheckRoboPuzzle(base,base_actor,font,seen);
            CheckBulletins(base,base_actor,font,dir,seen);
            CheckRoboInvitationReplies(dir,font,base,base_actor,seen);
        }
        if(species==4) {
            CheckKaeruFriend(base,base_actor,font,0,seen);
            profile.gender=1;
            auto other=std::make_unique<ReturnedVisit>();
            initialize(other->talk,other->body,2,12);
            profile.gender=0;
            CheckKaeruFriend(other->talk,other->body,font,1,seen);
            CheckKaeruCondiments(base,base_actor,font,seen);
            CheckKaeruShows(base,base_actor,font,seen);
            CheckKaeruNeighborhood(base,base_actor,font,seen);
            CheckKaeruRestaurant(base,base_actor,font,seen);
            CheckKaeruPlaces(base,base_actor,font,seen);
        }
        if(species==3) {
            CheckInuActionFilm(base,base_actor,font,seen);
            CheckInuReplies(base,base_actor,font,seen);
            CheckInuPlaces(base,base_actor,font,seen);
            CheckInuStation(base,base_actor,font,seen);
            CheckInuProfileReplies(base,base_actor,font,0,seen);
            profile.gender=1;
            auto other=std::make_unique<ReturnedVisit>();
            initialize(other->talk,other->body,2,12);
            profile.gender=0;
            CheckInuProfileReplies(other->talk,other->body,font,1,seen);
        }
        CheckInvitations(dir,base,base_actor,font,species,seen);
        return roster_sweep::WriteCommands(seen,species,Route::invite);
    }
    if(mode=="sleep") return verify(Route::sleep,[&]{
        CheckSleepResponses(base,base_actor,font,species);
    });
    if(mode=="categories") return verify(Route::lessons,[&]{
        // Exercise the first three lessons with no letter and after a letter
        // from each previous companion, including a return of the same species.
        for(int sender=-1;sender<5;++sender) {
            const auto trace=TraceSenderLessons(dir,font,species,sender);
            Check(trace && !trace->program.empty(),"Missing the three lessons after re-adoption");
            RecordProgram(seen,*trace);
        }
        TeachingPaths types,ratings;
        const bool need_ratings=species==2 || species==4;
        CheckLessonChoices(base,base_actor,font,species,need_ratings?&types:nullptr,
                           need_ratings?&ratings:nullptr,nullptr,&seen);
        if(species==2) known_word::UsagiDislikes(dir,base,base_actor,font,ratings,seen);
        if(species==2) known_word::UsagiFoodQuestion(dir,base,base_actor,font,seen);
        if(species==2) CheckUsagiShow(dir,base,base_actor,font,seen);
        CheckRepeatedTrait(base,base_actor,font,species,*rooms.back());
        if(species<2) known_word::StartingPreference(base,base_actor,font,species,seen);
        if(species==1) {
            known_word::InheritedReading(dir,profile,base_actor,font,seen);
            CheckRoboRepeat(base,base_actor,font,seen);
            CheckRoboSeries(base,base_actor,font,seen);
            CheckRoboBirthdays(dir,profile,initialize,font,seen);
            CheckRoboClasses(dir,profile,initialize,font,seen);
            CheckRoboMornings(dir,profile,initialize,font,seen);
            player_forms::RoboSeptember(dir,profile,tracked,font,seen);
            known_word::RoboContest(base,base_actor,font,seen);
            known_word::RoboStoryTraits(dir,base,base_actor,font,seen);
        }
        player_forms::Verify(profile,initialize,font,species,seen);
        if(species==0 || species==4) timed_question::Snack(profile,initialize,font,species,seen);
        if(!species) {
            timed_question::Anniversary(base,base_actor,font,seen);
            timed_question::TimeLeft(base,base_actor,font,seen);
            timed_question::Television(base,base_actor,font,seen);
            timed_question::Recipe(profile,initialize,font,seen);
            first_day::Toro(dir,font,base,base_actor,seen);
            known_word::ToroBonus(base,base_actor,font,seen);
            known_word::ToroRomance(base,base_actor,font,seen);
            known_word::ToroStartingRatings(base,base_actor,font,seen);
            known_word::ExhaustTrait(base,base_actor,font,seen,{903,0x266ee,0x26705,0x543d,8,8,1});
            known_word::ExhaustTrait(base,base_actor,font,seen,{951,0x21c89,0x21ca0,0x4e64,9,48,2});
            known_word::ExhaustTrait(base,base_actor,font,seen,{806,0x2fcf3,0x2fd0a,0x602b,21,62,1});
        }
        if(species==2) first_day::Usagi(dir,font,base,base_actor,seen);
        if(species==2) known_word::UsagiParty(base,base_actor,font,seen);
        if(species==4) known_word::KaeruHome(base,base_actor,font,seen);
        if(species==4) known_word::KaeruStory(dir,base,base_actor,font,seen);
        if(species==4) known_word::KaeruFood(dir,base,base_actor,font,seen);
        if(species==4) known_word::KaeruJoke(dir,base,base_actor,font,ratings,seen);
        if(species==4) {
            auto july=std::make_unique<ReturnedVisit>();
            const auto prior=profile.adopted_at;
            profile.adopted_at[5]=7;
            tracked(july->talk,july->body,2,12);
            profile.adopted_at=prior;
            CheckKaeruJulyChoice(dir,*july,font,seen);
            CheckKaeruJulyClothes(dir,*july,font,std::string(profile.player.text()),seen);
        }
        known_word::Residence(dir,base,base_actor,font,species,seen);
        if(species==3) {
            first_day::Inu(dir,font,base,base_actor,seen);
            first_day::InuBreaks(dir,font,base,base_actor,seen);
            player_forms::InuProfileStory(dir,profile,initialize,font,seen);
            player_forms::InuMatchmaking(profile,initialize,font,seen);
            player_forms::InuFeelingOlder(profile,initialize,font,seen);
            player_forms::YoungAge(profile,initialize,font,seen);
            known_word::InuPartner(base,base_actor,font,seen);
            known_word::InuThread(base,base_actor,font,seen);
            known_word::InuCalendar(dir,base,base_actor,font,seen);
            known_word::InuOccupations(dir,base,base_actor,font,seen);
            known_word::InuLastCatalogWord(dir,base,base_actor,font,seen);
        }
        CheckStockWord(base.vocabulary(),species);
        CheckProfileNames(dir,base,base_actor,font,species,seen);
        CheckLessonCallbacks(dir,base,base_actor,font,species,seen);
        CheckSingleUse(base,base_actor,font,species,seen);
        CheckSecondWord(base,base_actor,font,species,seen);
        CheckWordAfterTraits(base,base_actor,font,species,seen);
        CheckThirdWord(base,base_actor,font,species,seen);
        if(!species) {
            CheckLaterPerson(base,base_actor,font,seen);
            CheckHeartbreak(base,base_actor,font,seen);
            CheckKnownPartner(dir,base,base_actor,font,seen);
        }
        if(species==4) {
            CheckCityOnly(base,base_actor,font,seen);
            CheckKaeruThreePlaces(base,base_actor,font,seen);
        }
        if(species<2) {
            // Profile bit 1 selects the other action or name list. Test the
            // empty list before teaching the corresponding word elsewhere.
            const auto prior=profile.gender;
            profile.gender=1;
            auto cold=std::make_unique<ReturnedVisit>();
            initialize(cold->talk,cold->body,2,12);
            profile.gender=prior;
            Check(cold->talk.vocabulary().FieldInt(600,9)==1,"Wrong profile for an empty word request");
            CheckUnfinishedWord(*cold,font,species,species==0?128u:455u,0,seen);
        }
    });
    if(mode=="readings") return verify(Route::reading,[&]{
        CheckReadingRoutes(base,base_actor,font,species,game);
    });
    if(mode=="capacity") return verify(Route::capacity,[&]{
        CheckVocabularyCapacity(base,base_actor,font,species,seen);
        capacity_test::CheckMemoFocus(base.vocabulary(),font,game);
    });
    if(mode=="home-offers") return verify(Route::places,[&]{
        CheckPlaceVisits(font,species,tracked,dir.parent_path());
        CheckHomeOffers(base,base_actor,font,species,seen);
        CheckTripPrompts(dir,base,base_actor,font,species,seen);
    });
    if(mode=="rumors") {
        CheckRumors(base,base_actor,font,species,seen);
        return roster_sweep::WriteCommands(seen,species,Route::rumors);
    }
    if(mode=="meetings") return CheckCompanionExchange(dir,font,species,base,base_actor);
    gameplay::RoomFallbackList roster;
    if (!roster.Load(dir,error,species)) throw std::runtime_error(error);
    Check(roster.CandidateCount()==counts[species],"Missing full source fallback roster");
    if(mode=="conditions") return CheckTopicConditions(dir,font,species,base,base_actor,roster,profile,initialize);
    if(mode=="revisit") {
        if(species==0) {
            profile.gender=1;
            gameplay::RoomTalkState other;
            gameplay::ColdRoomActor body;
            initialize(other,body,2,12);
            profile.gender=0;
            Check(other.vocabulary().FieldInt(600,9)==1 && base.vocabulary().FieldInt(600,9)==2,
                  "Alternate resident did not receive the other player profile");
            roster_history::Revisit visit{{966,985,1048,1050},roster_history::Replies::teach_other,
                                          std::nullopt,roster_sweep::Profile::alternate,false};
            roster_history::Verify(dir,font,species,other,body,roster,&visit);
            for(unsigned pc:{0x2006eu,0x200c7u})
                for(unsigned answer:{1u,2u})
                    Check(visit.counts.direct_answers.count({pc,answer}),"Missing reply on the other profile");
        }
        return RevisitProfiles(dir,font,species,base,base_actor,roster);
    }
    if(mode=="history") return roster_history::Verify(dir,font,species,base,base_actor,roster);
    if(mode=="sweep") {
        SweepProfiles(font,species,base,base_actor,roster);
        return;
    }
    if(mode.substr(0,5)=="sweep") {
        roster_sweep::Verify(font,species,base,base_actor,roster,mode.substr(5));
        return;
    }
    if(mode=="branches" && species==3) restored_contact::Inu(base,base_actor,font);
    if(mode=="branches" && species==1) restored_contact::Robo(dir,base,base_actor,font);
    if(mode=="branches" && species==0) restored_contact::Toro(dir,base,base_actor,font);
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
        if(!species) CheckElapsedQuestions(base,base_actor,roster,font);
        CheckStayDays(dir,font,base,base_actor,topics,species);
        calendar_contact::SelectionHistory(dir,species);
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
        if(catalog) totals.catalog_outcomes.resize(count);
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
                RunPath(base,base_actor,font,species,count,rank,selected,paths,paths.pending[trial],totals,
                        nullptr,nullptr,nullptr,mode=="answers"?&seen:nullptr);
        }
        if(catalog) {
            using roster_sweep::Profile;
            WriteCalendar(totals,entries,species,draws==Draws::zero ? Profile::catalog_first : Profile::catalog_seeded);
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
        if (!catalog && species==1 && answers) {
            const bool custom=draws==Draws::seeded;
            Check(totals.suffix_outputs.count(1) && totals.suffix_outputs.count(2)==unsigned(custom) &&
                  (totals.suffix_cancels!=0)==!custom && totals.suffix_retries,
                  "Missing Robo preset, custom answer, cancellation or retry");
        }
        if (!catalog && draws==Draws::seeded && (species==1 || species==3))
            Check(totals.joined_lines==(species==1?3u:1u),"A joined message path was skipped");
        complete=complete && totals.direct+totals.retried+totals.refused==totals.runs &&
            (!answers || (totals.alternate && totals.runs>count)) && totals.quizzes==(!catalog && species==2?2u:0u);
    }
    Check(complete,"Incomplete conversation suite");
    if(catalog) CalendarAfterLessons(dir,font,species,base,base_actor,entries);
    // Both draw policies share one mask. Retries and partial paths have no
    // effect on it, even when they visit an otherwise unobserved command.
    if(mode=="answers") roster_sweep::WriteCommands(seen,species,Route::answers);
}
