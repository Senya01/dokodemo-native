// Check the room controller, including the hand-off after the KSC greeting.
#include "game/verify_startup_room.h"
#include "gameplay/boot_to_display.h"
#include "gameplay/retail_slot_files.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dokodemo::gameplay;
constexpr unsigned circle=0x2000, square=0x8000;

void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

#include "room_session_controls.inc"

void CheckContact(const std::filesystem::path& install, bool lesson, bool cold, unsigned minutes) {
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
        VerifyStartupRoom(*boot);
        SaveLinkedStayRoom(*boot,step,saves);
        for (unsigned i=0;i<60;++i) step();
    }
    const auto ready=[&] { return boot->RoomActivity().remaining_ticks>3 && !boot->RoomTeaching().menu_open; };
    for (unsigned i=0;i<2200 && !ready();++i) step();
    Require(ready() && loads==unsigned(cold),"Room did not resume exactly once");
    const auto bytes=ReadRetailSlot(slot);
    auto clock=boot->Calendar();
    Require(DecodeRetailUtilityRequest(bytes,RetailSaveProfile{}).profile.SavedAt()==clock &&
            clock[2]==0 && clock[3]==12,"Unexpected calendar at the saved room");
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
    bool editor=false,body=false;
    unsigned answers=0;
    std::set<unsigned> greetings;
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
            if (c.message_pc>=0x7d445 && c.message_pc<0x7d4cc) {
                Require(!body && !editor && !c.topic_pc,"Late or mislabelled greeting");
                greetings.insert(c.message_pc);
            } else if (c.topic_pc) body=true;
        }
        if (c.word_entry_interactive) {
            const bool teaching=lesson && c.topic_pc==0x8dba && boot->RoomTeaching().menu_result==0;
            const bool lunch=!lesson && c.topic_pc==0x83569 && answers==2;
            Require(!editor && (teaching || lunch),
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
    Require(lesson ? editor && !boot->RoomTeaching().learned_serial : body && answers>0,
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
    Require(argc==4,"Usage: room-contact-tests install talk|lesson before|due|reload");
    const std::string_view action=argv[2], when=argv[3];
    Require(action=="talk" || action=="lesson","Unknown room action");
    Require(when=="before" || when=="due" || when=="reload","Unknown timing");
    CheckContact(argv[1],action=="lesson",when=="reload",when=="before"?4:when=="due"?5:0);
    return 0;
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
