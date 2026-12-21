// Check the room controller, including the hand-off after the KSC greeting.
#include "game/verify_startup_room.h"
#include "gameplay/boot_to_display.h"
#include "gameplay/retail_slot_files.h"
#include "room_greeting_check.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace dokodemo::gameplay;
constexpr unsigned circle=0x2000, square=0x8000;

void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

#include "room_session_controls.inc"

// These two branches return true immediately after their last message.
// Check every displayed line, including the follow-up, instead of asking
// the player to choose an answer that the script never offers.
bool Monologue(unsigned actor, unsigned topic, const std::vector<unsigned>& lines) {
    if (actor==3 && topic==0x654e7)
        return lines==std::vector<unsigned>{0x2a3a,0x1dc32,0x1dc48,0x1dcb2,0x1dcc9,
                                             0x1dcee,0x1dd03,0x1dd2f,0x1dd52,0x1dd7b,0xa682};
    if (actor==4 && topic==0x66058 && lines.size()==7)
        return (lines[4]==0x3a98c || lines[4]==0x3a9ac) &&
            lines==std::vector<unsigned>{0x29d5,0x3a8f4,0x3a913,0x3a94e,lines[4],0x3a9c8,0x960a};
    return false;
}

void CheckContact(const std::filesystem::path& install, bool lesson, bool cold, unsigned minutes, unsigned actor) {
    const auto slot=install/"savedata"/"UCJS10002000";
    Require(cold==std::filesystem::is_directory(slot),"Unexpected starting slot");
    auto boot=std::make_unique<BootToDisplay>();
    std::array<std::uint8_t,16> initial{0xea,0x07,11,0,30,0,12};
    if (cold) {
        const auto date=DecodeRetailUtilityRequest(ReadRetailSlot(slot),RetailSaveProfile{}).profile.SavedAt();
        for (unsigned i=0;i<6;++i) {
            initial[2*i]=std::uint8_t(date[6-i]);
            initial[2*i+1]=std::uint8_t(date[6-i]>>8);
        }
    }
    Require(boot->Initialize() && boot->InitializeClock(initial,168) &&
            boot->MountDataArchive(install/"assets/iso/PSP_GAME/USRDIR/data/DATA.BP") &&
            boot->PrepareTitle(),"Room startup failed");
    unsigned saves=0,loads=0;
    const auto step=[&](unsigned buttons=0) {
        if (!boot->AdvanceTitle(buttons))
            throw std::runtime_error(boot->SaveReadBoundary()?boot->SaveReadBoundary():"Frame failed");
        for (const auto& event:boot->DepartureEvents()) {
            const std::string_view name=event.name;
            if (name=="system-save-written") ++saves;
            if (name=="room-load-restored") ++loads;
            Require(name!="system-save-unavailable","Unexpected unavailable save");
        }
    };
    if (cold) {
        Require(boot->Title().title_complete(),"No automatic continuation");
    } else {
        VerifyStartupRoom(*boot,actor);
        SaveLinkedStayRoom(*boot,step,saves);
        for (unsigned i=0;i<60;++i) step();
    }
    const auto ready=[&] { return boot->RoomActivity().remaining_ticks>3 && !boot->RoomTeaching().menu_open; };
    for (unsigned i=0;i<2200 && !ready();++i) step();
    Require(ready() && loads==unsigned(cold),"Room did not resume exactly once");
    const auto bytes=ReadRetailSlot(slot);
    auto clock=boot->Calendar();
    const auto saved=DecodeRetailUtilityRequest(bytes,RetailSaveProfile{}).profile;
    const auto profile=saved.ReadProfile();
    Require(saved.SavedAt()==clock && clock[2]==0 && clock[3]==12,"Unexpected calendar at the saved room");
    Require(profile.actor==actor && profile.player.text()=="AKI" && profile.phone.text()=="123" &&
            !profile.nickname.text().empty(),"Room save lost the selected character or profile");
    clock[2]=minutes;
    boot->SetUpdateCalendar(clock);
    const auto serial=boot->RoomConversation().serial+1;
    const auto activity=boot->RoomActivity().serial;
    const auto tap=[&](unsigned key) { step(); step(key); step(); };
    std::cout<<"room "<<(cold?"reload":"live")<<" minutes="<<minutes<<" action="
             <<(lesson?"lesson":"talk")<<std::endl;
    if (lesson) {
        OpenLinkedStayMenu(*boot,step);
        for (int i=0;i<14;++i) step();
    }
    tap(circle);
    bool editor=false;
    unsigned answers=0;
    std::set<unsigned> greetings;
    std::vector<unsigned> lines;
    const auto shown=[&](unsigned pc) { return std::find(lines.begin(),lines.end(),pc)!=lines.end(); };
    for (unsigned i=0;i<6000;++i) {
        const auto c=boot->RoomConversation();
        if (c.boundary_pc) {
            std::cerr<<"Contact stopped at 0x"<<std::hex<<c.boundary_pc<<std::dec<<'\n';
            throw std::runtime_error("Room conversation did not return");
        }
        if (c.serial<serial) { step(); continue; }
        Require(c.serial==serial && c.argument==unsigned(lesson),"Contact changed owner");
        if (c.completed) break;
        if (c.message_revealed && !c.message.empty()) {
            if (IsContactGreeting(actor,c.message_pc)) {
                Require(lines.empty() && !editor && !c.topic_pc,"Late or mislabelled greeting");
                greetings.insert(c.message_pc);
            } else if (c.topic_pc) {
                if (lines.empty() || lines.back()!=c.message_pc) lines.push_back(c.message_pc);
            }
        }
        if (c.word_entry_interactive) {
            static constexpr unsigned entries[]{0x8dba,0x8e05,0x8e05,0x8da4,0x8d2d};
            const bool teaching=lesson && c.topic_pc==entries[actor] && boot->RoomTeaching().menu_result==0;
            const bool lunch=!lesson && !actor && c.topic_pc==0x83569 && answers==2;
            std::cout<<"editor topic=0x"<<std::hex<<c.topic_pc<<std::dec<<" answers="<<answers<<'\n';
            // Both ROBO prompts call 9405. A cancelled edit returns -1 to the topic.
            const bool robo_prompt=!lesson && actor==1 && answers==1 &&
                ((c.topic_pc==0x6260d && shown(0x62623)) ||
                 (c.topic_pc==0x6203f && shown(0x620df)));
            Require(!editor && (teaching || lunch || robo_prompt),
                    "Unexpected word editor");
            editor=true;
            tap(square);
            tap(square); // confirm the empty editor
        } else if (c.option_count) {
            ++answers;
            tap(circle);
        } else step();
    }
    const auto c=boot->RoomConversation();
    std::cout<<"greetings="<<greetings.size()<<" topic=0x"<<std::hex<<c.topic_pc<<std::dec
             <<" answers="<<answers<<" editor="<<editor<<" completed="<<c.completed<<std::endl;
    Require(c.completed && c.serial==serial && !c.boundary_pc,"Contact did not finish");
    Require(greetings.size()==unsigned(cold || minutes>=5),"Wrong elapsed-time greeting");
    Require(lesson ? editor && !boot->RoomTeaching().learned_serial :
            !lines.empty() && (answers || Monologue(actor,c.topic_pc,lines)),
            "The original request was lost after the greeting");
    for (unsigned i=0;i<1800 && !(boot->RoomActivity().serial>activity &&
                                      boot->RoomActivity().started_command);++i) step();
    Require(boot->RoomActivity().serial>activity && boot->RoomActivity().started_command &&
            !boot->RoomConversation().running,"No fresh activity after contact");
    Require(ReadRetailSlot(slot)==bytes,"An unsaved contact changed the disk slot");
    std::cout<<"room resumed ASC "<<*boot->RoomActivity().started_command<<'\n';
}
}

int main(int argc, char** argv) try {
    char audio[5]{};
    std::size_t length=0;
    Require(!getenv_s(&length,audio,sizeof(audio),"DOKODEMO_TEST_AUDIO") &&
            length==sizeof(audio) && std::string_view(audio)=="null","Tests require null audio");
    Require(argc==4 || argc==5,"Usage: room-contact-tests install talk|lesson before|due|reload [actor]");
    const auto actor=argc==5 ? std::stoul(argv[4]) : 0u;
    Require(actor<5,"Unknown actor");
    const std::string_view action=argv[2], when=argv[3];
    Require(action=="talk" || action=="lesson","Unknown room action");
    Require(when=="before" || when=="due" || when=="reload","Unknown timing");
    CheckContact(argv[1],action=="lesson",when=="reload",when=="before"?4:when=="due"?5:0,actor);
    return 0;
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
