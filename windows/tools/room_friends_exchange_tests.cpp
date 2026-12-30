#include "gameplay/room_friends.h"
#include "gameplay/room_record_exchange.h"
#include "room_talk_sweep.h"
#include "gameplay/cold_room_actor.h"
#include "recovered/rng_native.h"
#include <iostream>
#include "gameplay/room_inventory.h"
#include "gameplay/room_talk_state.h"
#include "gameplay/room_word_entry.h"
#include "gameplay/nickname_owner.h"
#include "gameplay/room_learned_word.h"

#include <algorithm>
#include <map>
#include <stdexcept>

using namespace dokodemo;
namespace {
void Check(bool value,const char* reason) {
    if(!value) throw std::runtime_error(reason);
}

#include "room_talk_program_test.inc"
#include "room_friends_custom_question_test.inc"

const std::vector<std::string> places{
    "\x82\xc7\x82\xf1\x82\xae\x82\xe8\x82\xcc\x96\xd8", // どんぐりの木
    "\x83\x52\x83\x58\x83\x82\x83\x58\x94\xa8",         // コスモス畑
    "\x82\xa2\x82\xbf\x82\xe5\x82\xa4\x95\xc0\x96\xd8", // いちょう並木
    "\x82\xc2\x82\xc2\x82\xb6\x82\xcc\x8b\x75",         // つつじの丘
    "\x82\xe2\x82\xc1\x82\xcf\x83\x84\x83\x81"          // やっぱヤメ
};

struct ExchangeResult {
    std::map<unsigned,std::string> messages;
    std::vector<unsigned> order;
    bool visible_mode=false,clean_location_prompt=false;
    void ExpectOrder(std::initializer_list<unsigned> sites) const {
        auto from=order.begin();
        for(unsigned site:sites) {
            from=std::find(from,order.end(),site);
            if(from==order.end()) throw std::runtime_error("Missing exchange message "+std::to_string(site));
            ++from;
        }
    }
};

const char* ActivityName(unsigned argument) {
    switch(argument) {
    case 7: return "\x82\xdf\x82\xa2\x82\xb5\x8c\xf0\x8a\xb7"; // めいし交換
    case 8: return "\x82\xb5\x82\xe8\x82\xc6\x82\xe8"; // しりとり
    case 9: return "\x83\x76\x83\x8c\x83\x5b\x83\x93\x83\x67\x8c\xf0\x8a\xb7"; // プレゼント交換
    default: throw std::runtime_error("Unknown friends action");
    }
}

ExchangeResult Exchange(gameplay::RoomTalkState& talk,gameplay::RoomInventory& bag,
        const recovered::PackageView& font,unsigned argument,std::optional<unsigned> cursor,
        bool expire=false) {
    Check(talk.BeginFriendsExchange(argument,bag),"Fresh local exchange did not start");
    Check(!talk.BeginFriendsExchange(argument,bag),"Local exchange was reentered");
    ExchangeResult result;
    unsigned last=0,confirmed=0,active=0;
    for(unsigned tick=0;tick<14000 && !talk.finished() && !talk.ordinary_frontier();++tick) {
        if(auto range=talk.random_requested()) {
            Check(*range>0,"Empty farewell draw");
            talk.SupplyRandom(0);
        }
        unsigned input=0;
        const bool interactive=talk.answer_interactive();
        if(interactive) {
            Check(cursor && talk.answer_options()==places,"Wrong meeting ASK or early refusal");
            if(!last) {
                if(talk.answer_cursor()!=*cursor) input=0x40;
                else if(!expire) { input=0x2000; ++confirmed; }
            }
        }
        last=input;
        talk.Step(input,true,true,&font);
        if(expire && interactive) {
            ++active;
            Check(active<=5400 && talk.answer_ticks()==active &&
                  talk.answer_closing()==(active==5400) && talk.last_answer()==-1,
                  "Meeting venue timed out early or accepted the highlighted row");
            if(active==5400)
                Check(talk.answer_cursor()==*cursor,"Meeting venue moved during the timeout");
        }
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(talk.visible()) {
            const auto pc=talk.message_pc();
            if(result.order.empty() || pc!=result.order.back()) result.order.push_back(pc);
            result.messages[pc]=std::string(talk.text());
            if(pc==0x89fd7 || (pc==0x89ff9 && talk.message_revealed())) {
                bool has_mode=false;
                for(const auto& line:talk.lines()) {
                    Check(line.find('\x04')==std::string::npos,"Room message displayed the control byte 04");
                    has_mode|=line.find(ActivityName(argument))!=std::string::npos;
                }
                if(pc==0x89fd7) result.visible_mode|=has_mode;
                else {
                    Check(!has_mode,"Meeting question retained text from before the 04 close");
                    result.clean_location_prompt=true;
                }
            }
        }
    }
    Check(confirmed==unsigned(cursor.has_value() && !expire),"Wrong number of confirmed meeting choices");
    if(cursor) {
        const char* mode=ActivityName(argument);
        result.ExpectOrder({0x89fd7,0x89ff9});
        Check(result.visible_mode && result.clean_location_prompt,"Missing visible offer and its 04 transition to the question");
        Check(result.messages.at(0x89fd7).find(mode)!=std::string::npos,"Wrong activity in Toro's offer");
        if(expire)
            Check(active==5400 && talk.last_answer()==-1 && !talk.meeting_request() && talk.counted_contact(),
                  "Venue expiry did not return through the meeting farewell");
        else Check(talk.last_answer()==int(*cursor+1),"Meeting place lost its source menu index");
        if(!expire && *cursor!=4) {
            Check(talk.ordinary_frontier()==0x8d0b5 && !talk.ordinary_source_return() &&
                  !talk.finished() && !result.messages.count(0x8a0de),"Meeting-place choice fabricated a local return");
            return result;
        }
        result.ExpectOrder({0x89ff9,0x8a0de});
        Check(result.messages.at(0x8a0de).find(mode)!=std::string::npos,"Wrong activity in Toro's cancellation reply");
    } else {
        Check(!result.messages.count(0x89fd7) && !result.messages.count(0x8a0de),
              "Prerequisite refusal opened the meeting or its cancellation reply");
    }
    Check(talk.finished() && talk.ordinary_source_return() && !talk.ordinary_frontier(),"Local friends action failed to return");
    Check(talk.friends_reset_contact_timer()==cursor.has_value(),"Wrong cleanup after refusal or meeting cancellation");
    return result;
}

// The menu for a new visitor has three presets. Reopening one should
// recover its own confirmation, even when it replaced another preset.
void CheckRoboGuestPresets(const gameplay::RoomTalkState& original,const recovered::PackageView& font,
                           ObservedProgram& questions) {
    struct Preset { unsigned label,subject,confirm,flags,allocate,gate,ask; };
    constexpr Preset presets[]{
        {0x9d79,0x9d79,0x9e90,0x2020040a,0x1130c,0x10f9e,0x10fad},
        {0x9d87,0x9d87,0x9eb2,0x2020080a,0x1132c,0x10fc3,0x10fd2},
        {0x9eeb,0x9e65,0x9ec5,0x2022000a,0x1134d,0x10fe9,0x10ff8}
    };
    const auto& pool=talk_sweep::ReadSpeech(original).pool;
    enum class Action { prepare,back,keep,replace };
    for(unsigned first=0;first<3;++first) {
        auto talk=std::make_unique<gameplay::RoomTalkState>(original);
        unsigned current=first,minute=620,stamp=0;
        for(auto action:{Action::prepare,Action::back,Action::keep,Action::replace,Action::keep}) {
            const bool back=action==Action::back,replace=action==Action::replace;
            const bool compose=action==Action::prepare || replace,recall=action==Action::keep || replace;
            const auto& prior=presets[current];
            if(replace) current=(current+1)%3;
            const auto& next=presets[current];
            talk->SetCalendarMinute(++minute);
            const auto trace=talk_sweep::Track(*talk,true);
            CustomQuestionVisit visit(*talk,font);
            visit.Choose(3,1,pool.at(0x9f8e));
            visit.Choose(2,back?1u:0u,pool.at(back?0x953e:0x9f29));
            if(recall) {
                visit.WaitForAsk();
                const auto& options=talk->answer_options();
                Check(options.size()==2 && options[0]==pool.at(prior.confirm) && options[1]==pool.at(0x9ea1),
                      "Robo reopened a different preset");
                visit.Choose(2,unsigned(replace),pool.at(replace?0x9ea1:prior.confirm));
            }
            if(compose) visit.Choose(5,current+1,pool.at(next.label));
            visit.Choose(3,2,pool.at(0x9ccf));
            visit.Finish();

            const auto hits=[&](unsigned site,unsigned arm=0) {
                return std::count_if(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                    return step.site==site && step.arm==arm;
                });
            };
            // With an empty address book, the second recipient choice is
            // converted to switch arm three before any question lookup.
            Check(hits(0x114b7,back?3:1)==1 && hits(0x1149b)==back && hits(0x11418)==!back &&
                  hits(0x112ee,current+2)==compose && hits(next.allocate)==compose &&
                  hits(0x10f8f)==recall && hits(prior.ask)==recall && hits(0x110ed)==replace,
                  "Wrong Robo recipient, preset allocation or repeat path");
            if(recall) Check(std::any_of(trace->program.begin(),trace->program.end(),[&](const auto& step) {
                return step.site==prior.gate && step.outcome==gameplay::RoomScriptVisits::Outcome::fallthrough;
            }),"Robo skipped the pending preset");
            Check(visit.messages.count(0xd5b1)==recall && visit.messages.count(0xd541)==replace &&
                  visit.messages.count(0xd520)==!back && visit.messages.count(0xd509)==compose &&
                  (!compose || visit.messages.at(0xd509).find(pool.at(next.subject))!=std::string::npos),
                  "Missing Robo question acknowledgement or stale subject");

            const auto& words=talk->vocabulary();
            if(!back) stamp=minute;
            for(unsigned row=0;row<words.question_slots;++row) for(unsigned field=0;field<7;++field) {
                const auto expected=row?0u:field==0?next.flags:field==2?(0x30000000u|stamp):0u;
                Check(words.QuestionField(row,field)==expected && words.QuestionText(row,field).empty(),
                      "Robo changed the wrong question, timestamp or text");
            }
            Check(!gameplay::CountIntroductionFriends(words),"Preparing a question registered a guest");
            RecordProgram(questions,*trace);
        }
    }
    std::cout<<"Robo guest presets 3 kept 6 replaced 3 recipient cancels 3 returns 15\n";
}

#include "room_card_interview_test.inc"
#include "room_card_repeat_visit_test.inc"
#include "room_friend_award_test.inc"
}

void PrepareDisclosedCard(const std::filesystem::path& dir,const recovered::PackageView& font,
                          unsigned actor,gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body,
                          gameplay::RoomInventory& inventory,bool close_friend) {
    std::string error;
    if(!inventory.Load(dir.parent_path(),error)) throw std::runtime_error(error);
    talk.EnablePeerMeetings();
    CheckCardInterview(dir,font,actor,talk,body,inventory,true,close_friend);
}

void CheckFriendsExchange(const std::filesystem::path& media,const recovered::PackageView& font) {
    gameplay::AcceptedProfile profile{};
    profile.nickname.Assign("Toro"); profile.player.Assign("Nana");
    gameplay::RoomInventory bag;
    gameplay::RoomTalkState talk;
    std::string error;
    if(!bag.Load(media.parent_path(),error) || !talk.Load(media,profile,error)) throw std::runtime_error(error);
    talk.SetCalendarMinute(400);
    Check(!talk.BeginFriendsExchange(7,bag),"Friends action started before room readiness");
    talk.Step(0,true,true,&font,true);
    for(unsigned tick=0;tick<8000 && !talk.finished();++tick) {
        if(talk.gift_requested()) talk.SupplyGift(-1);
        if(talk.random_requested()) talk.SupplyRandom(0);
        talk.Step(0,true,true,&font);
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
    }
    auto& vocab=talk.vocabulary();
    Check(talk.finished() && gameplay::CountIntroductionFriends(vocab)==0,"Missing cold exchange profile");
    Exchange(talk,bag,font,7,4);
    Exchange(talk,bag,font,9,{}).ExpectOrder({0x8ab44,0x8ab6a,0x8ab94});

    // Use the normal item owner to issue Toro's stored backpack in this component.
    const int slot=bag.AwardGift(0,3,profile.nickname.text(),2026,11,19);
    Check(slot==0 && bag.slot_item(slot) && bag.slot_item(slot)->id==98,"No owned backpack for present exchange");
    Exchange(talk,bag,font,9,4);
    // 8D091..8D0A1 also cancels on a negative index. Leave a real venue highlighted.
    Exchange(talk,bag,font,9,2,true);
    Check(bag.slot_item(slot) && bag.slot_item(slot)->id==98 && bag.slot_item(slot)->category==1,
          "Cancelling present exchange changed the owned item");

    // E25E counts dictionary flags. Compare the same reading before and
    // after a memo correction using the normal reservation and editor owners.
    const auto learn=[&](const std::string& spelling,const std::string& reading) {
        Check(vocab.FindWritten(spelling)<0,"Expected a new first-day spelling");
        const auto row=unsigned(vocab.ReserveWord());
        vocab.InitializeReserved(row,spelling,reading);
        Check(vocab.AcceptReserved(row),"Could not commit a first-day word");
        return row;
    };
    const auto shortage=[&](unsigned count) {
        const auto reply=Exchange(talk,bag,font,8,{});
        reply.ExpectOrder({0x8abb6,0x8abc6,0x8ac02});
        const std::string missing="\x82\xa0\x82\xc6 "+std::to_string(3-count)+"\x8c\xc2\x82\xae\x82\xe7\x82\xa2";
        Check(reply.messages.at(0x8ac02).find(missing)!=std::string::npos,"Wrong missing learned word count");
    };
    shortage(0);
    learn("\x82\xe0\x82\xe0","\x82\xe0\x82\xe0"); // momo
    shortage(1);
    learn("\x82\xdd\x82\xdd","\x82\xdd\x82\xdd"); // mimi
    shortage(2);
    const std::string spelling="\x83\x57\x83\x83\x81\x5b\x83\x93"; // katakana
    const std::string ja="\x82\xb6\x82\xe1\x81\x5b", ending=ja+"\x82\xf1";
    const auto edited_row=learn(spelling,ending);
    Check(vocab.FieldInt(edited_row,0)==0x3024 && !gameplay::ShiritoriKana(vocab.FieldText(edited_row,2)),
          "Fresh terminal n counted as a playable word");
    shortage(2);

    gameplay::RoomWordEntry editor;
    if(!editor.Load(media.parent_path()/"title",error)) throw std::runtime_error(error);
    const auto edit=[&](std::initializer_list<unsigned> keys,const std::string& expected) {
        editor.OpenReading(vocab.FieldText(edited_row,2),0,false);
        const auto tap=[&](unsigned key) {
            editor.Step(key,&font);
            for(unsigned tick=0;tick<10;++tick) editor.Step(0,&font);
            Check(!editor.boundary_pc(),"Reading correction hit a conversion boundary");
        };
        tap(0);
        for(unsigned key:keys) tap(key);
        tap(0x8000);
        tap(0x8000);
        Check(editor.phase()==gameplay::RoomWordEntry::Phase::closed_word &&
              editor.written()==expected,"Wrong corrected reading from keyboard");
        vocab.ChangeMemoReading(edited_row,editor.written());
        Check(vocab.FieldText(edited_row,1)==spelling && vocab.FieldText(edited_row,2)==expected &&
              vocab.FieldInt(edited_row,18)==0xb682,"Memo correction changed the spelling or initial");
    };
    edit({0x4000},ja);
    const auto kana=gameplay::ShiritoriKana(vocab.FieldText(edited_row,2));
    Check(kana && (*kana)[0]==0xb6 && (*kana)[1]==0xe2 && vocab.FieldInt(edited_row,0)==0x7024,
          "Trailing long mark must leave small ya as full ya");
    Exchange(talk,bag,font,8,4);

    // Reinsert n from the bottom center group. NEKO 14F7 skips setting
    // 0x4000 on this branch but only 150C clears an existing flag.
    edit({0x40,0x40,0x2000,0x20,0x20,0x2000},ending);
    Check(vocab.FieldInt(edited_row,0)==0x7024 && !gameplay::ShiritoriKana(vocab.FieldText(edited_row,2)),
          "The menu flag survives this edit even though the match rejects terminal n");
    Exchange(talk,bag,font,8,4);

    for(unsigned row=601;row<700;++row) vocab.WriteText(row,1,"Card");
    Check(gameplay::CountIntroductionFriends(vocab)==99,"Wrong full-card test state");
    Exchange(talk,bag,font,7,{}).ExpectOrder({0x8aaa7,0x8aace,0x8ab01,0x8ab16});
    Check(gameplay::CountIntroductionFriends(vocab)==99,"Refusal changed card ownership");

    // A genuine place choice reaches GAME49. This component provides no peer.
    Exchange(talk,bag,font,9,0);
    Check(bag.slot_item(slot) && bag.slot_item(slot)->id==98,"Starting a meeting consumed the gift");
}

// The real preflight and cancellation paths must work with each script's
// own text and actor. A local handoff ticket never counts as a peer.
void CheckCompanionExchange(const std::filesystem::path& dir,const recovered::PackageView& font,
        unsigned actor,gameplay::RoomTalkState& talk,gameplay::ColdRoomActor& body) {
    std::string error;
    gameplay::RoomInventory bag;
    if(!bag.Load(dir.parent_path(),error)) throw std::runtime_error(error);
    auto& words=talk.vocabulary();
    Check(gameplay::CountIntroductionFriends(words)==0,"Expected an empty address book");
    ObservedProgram questions,meetings;
    if(actor==1) CheckRoboGuestPresets(talk,font,questions);
    const auto custom=talk_sweep::Track(talk,true);
    PreparedCustomQuestion(talk,font,actor);
    RecordProgram(questions,*custom);
    std::cout<<"Actor "<<actor<<" prepared, kept and withdrew the custom question"<<std::endl;
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"Local friends menu");
    talk.EnablePeerMeetings();
    unsigned refused=0,cancelled=0,handoffs=0,commands=0,balloons=0;
    auto visit=[&](unsigned arg,int choice,int missing=0) {
        const auto visits=talk_sweep::Track(talk,true);
        std::cout<<"Exchange "<<actor<<" action "<<arg<<" venue "<<choice<<" missing "<<missing<<std::endl;
        Check(talk.BeginFriendsExchange(arg,bag) && !talk.BeginFriendsExchange(arg,bag),
              "Local exchange unavailable or started twice");
        bool pressed=false,confirmed=false,waiting=false,offered=false,declined=false,shortage=false;
        unsigned prev=0,lines=0;
        for(unsigned tick=0;tick<16000 && !talk.finished();++tick) {
            if(!body.Advance()) throw std::runtime_error(body.error());
            if(auto bound=talk.random_requested()) {
                Check(*bound>0,"Empty meeting response draw");
                talk.SupplyRandom(rng.NextC3234()%*bound);
            }
            if(auto ticket=talk.meeting_request()) {
                Check(!waiting && choice>=0 && choice<4 && confirmed && int(ticket->mode)==int(arg-7) &&
                      int(ticket->venue)==choice,"Wrong meeting request");
                waiting=true;
                talk.FinishPeerMeeting(false);
            }
            if(talk.visible() && talk.message_revealed() && talk.message_pc()!=prev) {
                prev=talk.message_pc();
                std::string text;
                for(const auto& line:talk.lines()) text+=line;
                if(text.find('\x04')!=std::string::npos)
                    throw std::runtime_error("Unresolved meeting text at "+std::to_string(prev));
                if(!text.empty()) ++lines;
                if(text.find(ActivityName(arg))!=std::string::npos) {
                    if(confirmed) declined=true;
                    else offered=true;
                }
                if(missing && text.find(std::to_string(missing))!=std::string::npos) shortage=true;
            }
            unsigned keys=0;
            if(talk.answer_interactive()) {
                Check(choice>=0 && !confirmed && talk.answer_options()==places,"Unexpected venue list");
                if(!pressed) {
                    if(int(talk.answer_cursor())==choice) { keys=0x2000; confirmed=true; }
                    else keys=0x40;
                }
            }
            talk.Step(keys,true,body.command_ready(),&font,false,{},&rng);
            pressed=keys!=0;
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Meeting stopped at "+std::to_string(*pc));
            if(auto command=talk.actor_command()) {
                if(!body.Request(*command)) throw std::runtime_error("Missing meeting motion "+std::to_string(*command));
                ++commands;
            }
            body.SetMood(talk.mood());
        }
        Check(talk.finished() && talk.ordinary_source_return() && !talk.ordinary_frontier() &&
              !talk.meeting_request() && lines && confirmed==(choice>=0) &&
              waiting==(choice>=0 && choice<4),"Meeting did not return to owner");
        Check(confirmed==talk.friends_reset_contact_timer() && confirmed==talk.counted_contact(),
              "Wrong meeting contact or timer");
        Check(!confirmed || (offered && declined),"Activity name absent from meeting or cancellation");
        Check(!missing || shortage,"Wrong missing-word count");
        RecordProgram(meetings,*visits);
        balloons+=lines;
        if(!confirmed) ++refused;
        else if(waiting) ++handoffs;
        else ++cancelled;
        std::cout<<"Exchange dispatch actor "<<actor<<" action "<<arg<<" venue "<<choice
                 <<" services "<<talk_sweep::DispatchIds(visits->services)<<std::endl;
    };
    visit(9,-1);
    const int slot=bag.AwardGift(actor,0,"Pokepi",2026,11,19);
    Check(slot==0 && bag.slot_item(slot),"Missing test gift");
    const auto item=bag.slot_item(slot)->id;
    for(int count=0;count<3;++count) {
        visit(8,-1,3-count);
        words.WriteNumber(520+count,0,0x4000);
    }
    for(unsigned arg=7;arg<=9;++arg) {
        visit(arg,4);
        for(int venue=0;venue<4;++venue) visit(arg,venue);
    }
    const auto first=talk_sweep::Track(talk,true);
    CheckCardInterview(dir,font,actor,talk,body,bag);
    RecordProgram(meetings,*first);
    CheckCardRepeatVisit(dir,font,actor,meetings);
    CheckCardAwards(dir,font,actor,meetings);
    CheckCardAwards(dir,font,actor,meetings,true);
    for(unsigned row=602;row<700;++row) words.WriteText(row,1,"Card");
    visit(7,-1);
    Check(gameplay::CountIntroductionFriends(words)==99 && bag.slot_item(slot) &&
          bag.slot_item(slot)->id==item && bag.slot_item(slot)->category==1,"Exchange changed an owned item or card");
    Check(refused==5 && cancelled==3 && handoffs==12 && commands>0,"Missing meeting outcomes");
    std::cout<<"Actor "<<actor<<" local meetings refused "<<refused<<" cancelled "<<cancelled
             <<" tickets withdrawn "<<handoffs<<" lines "<<balloons<<" commands "<<commands<<std::endl;
    roster_sweep::WriteCommands(meetings,actor,roster_sweep::Profile::meetings);
    roster_sweep::WriteCommands(questions,actor,roster_sweep::Profile::questions);
}
