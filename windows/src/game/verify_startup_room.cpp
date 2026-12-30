#include "verify_startup_room.h"

#include "gameplay/boot_to_display.h"
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>

namespace dokodemo::gameplay {
namespace {
constexpr unsigned circle = 0x2000;
constexpr unsigned cross = 0x4000;
constexpr std::string_view player = "AKI";

void Require(bool passed, const char* error) {
    if (!passed) throw std::runtime_error(error);
}

void Advance(BootToDisplay& boot, unsigned buttons = 0) {
    if (!boot.AdvanceTitle(buttons))
        throw std::runtime_error(boot.SaveReadBoundary() ? boot.SaveReadBoundary() : "Game frame update failed");
}

void Rest(BootToDisplay& boot, unsigned frames) {
    while (frames--) Advance(boot);
}

void Press(BootToDisplay& boot, unsigned buttons) {
    Advance(boot, buttons);
    Advance(boot);
}

template<class Ready>
void Await(BootToDisplay& boot, Ready ready, const char* error) {
    for (unsigned remaining = 750; remaining && !ready(); --remaining) Advance(boot);
    Require(ready(), error);
}

void AdoptCompanion(BootToDisplay& boot, unsigned actor, bool replace_departed) {
    Require(actor<5, "Invalid companion");
    const auto& title = boot.Title();
    const auto panel = [&](unsigned index) { return title.panel() == index && title.interactive(); };
    const auto finish_name = [&] {
        Rest(boot, 12);
        Press(boot, 0x8000);
        Press(boot, circle);
        Rest(boot, 12);
    };
    // The first title actor arrives after the slot and free-space requests.
    if (replace_departed) {
        Await(boot, [&] { return panel(0) && title.menu_variant()==2; }, "Missing completed slot at title");
        Rest(boot,4);
        Press(boot,0x40);
        Require(title.menu_variant()==3, "Missing new companion row");
        Press(boot,circle);
        Rest(boot,20);
        Require(title.overwrite_requested() && !title.replacing_slot(), "Missing replacement confirmation");
    } else {
        Await(boot, [&] { return panel(0) && title.menu_variant() == 1 && title.actor_visible(0); },
              "Missing new game menu");
    }
    Press(boot, circle);
    Await(boot, [&] { return panel(2) && title.actor_x(0) == 0; }, "Missing character selection");
    Require(title.selected_actor() == 0, "Expected Toro as the initial selection");
    // Visit the selected actor through the carousel, keeping each movement and
    // its completion separate from the input that opens the nickname editor.
    std::vector<std::uint32_t> prior, current;
    for (unsigned next=1; next<=actor; ++next) {
        Require(boot.Screen().CopyPixels(prior), "Missing carousel frame");
        Press(boot, 0x20);
        Await(boot, [&] { return panel(2) && title.selected_actor()==next &&
                                title.actor_visible(next) && title.actor_x(next)==0; },
              "Selected actor did not reach the center");
        Require(boot.Screen().CopyPixels(current) && current!=prior, "Static carousel image");
    }
    Press(boot, circle);
    Await(boot, [&] { return panel(3); }, "Missing nickname editor");
    if (replace_departed) {
        Rest(boot,12);
        for (unsigned i=0; i<4 && boot.BackspaceNickname(); ++i) {}
        Require(boot.CommitNickname("NEXT"), "Could not name the new companion");
    }
    finish_name();
    if (replace_departed) {
        // 342D8 restored the player. A full form goes directly to Yes/No
        // after the new companion's nickname is accepted.
        Await(boot, [&] { return panel(4) && title.confirmation_requested(); },
              "Missing inherited profile confirmation");
        Require(title.replacing_slot() && title.profile_present_mask() == 127 && title.active_profile_row() == 0,
                "Replacement did not retain the complete player profile");
    } else {
        Await(boot, [&] { return panel(4) && title.profile_present_mask() == 1; }, "Missing profile editor");
        Rest(boot, 12);
        Require(boot.CommitNickname(player), "Could not enter the player name");
        finish_name();
        Await(boot, [&] { return title.gender_list_visible(); }, "Missing gender list");
        Rest(boot, 12);
        Press(boot, circle);
        Rest(boot, 34);
        for (unsigned field = 0; field < 3; ++field) {
            Press(boot, circle);
            Rest(boot, 24);
        }
        Await(boot, [&] { return title.blood_list_visible(); }, "Missing blood group list");
        Rest(boot, 12);
        Press(boot, circle);
        Rest(boot, 26);
        Require(boot.CommitNickname("123"), "Could not enter the phone number");
        finish_name();
    }
    Await(boot, [&] { return title.profile_present_mask() == 127; }, "Profile did not accept all seven fields");
    Rest(boot, 24);
    Press(boot, circle);
    Await(boot, [&] { return title.title_complete(); }, "The completed profile did not enter the room");
    Require(title.replacing_slot()==replace_departed && title.selected_actor()==actor, "Title selection changed during adoption");
    if (!actor) std::printf("verified_toro_profile at_frame=%u\n", boot.TitleFrame());
    else std::printf("verified_profile actor=%u at_frame=%u\n", actor, boot.TitleFrame());
}
}

void VerifyStartupRoom(BootToDisplay& boot, unsigned actor, bool replace_departed,
                       std::shared_ptr<const RoomScriptVisits>* greeting,
                       std::string_view expected_player) {
    // Keep the room in the midday period while advancing the test's frames.
    // The startup worker still used the Windows clock to initialize the session.
    auto calendar = boot.Calendar();
    calendar[1] = calendar[2] = 0;
    calendar[3] = 12;
    boot.SetUpdateCalendar(calendar);
    AdoptCompanion(boot,actor,replace_departed);
    if(greeting) *greeting=boot.TraceCurrentScript(actor);
    std::vector<unsigned> questions;
    unsigned shown_pc=0;

    unsigned gifts = 0, diaries = 0, previous = 0;
    bool invited = false, bag_closed = false;
    for (unsigned frame = 0; frame < 6500; ++frame) {
        const auto conversation = boot.RoomConversation();
        // The question bubble can finish fading before its menu accepts input.
        if (replace_departed && conversation.message_revealed && !conversation.displayed_lines.empty())
            shown_pc=conversation.message_pc;
        const auto bag = boot.RoomBag();
        unsigned buttons = 0;
        if (!previous && !invited && conversation.invitation_ready) {
            buttons = circle;
            invited = true;
        } else if (!previous && invited && conversation.option_count) {
            if (replace_departed) {
                if (conversation.option_count!=2 || !shown_pc)
                    throw std::runtime_error("Greeting actor "+std::to_string(actor)+" options "+
                                             std::to_string(conversation.option_count)+" last message "+std::to_string(shown_pc));
                questions.push_back(shown_pc);
                std::printf("Answered introduction actor %u site %x options %u\n",actor,shown_pc,conversation.option_count);
                shown_pc=0;
            }
            buttons = circle;
        } else if (!previous && invited && !bag_closed && bag.list_ready) {
            Require(bag.count == 1 && bag.slot == 0 && bag.id >= 0, "Missing gift in the introductory inventory");
            buttons = cross;
            bag_closed = true;
        }
        Advance(boot, buttons);
        previous = buttons;

        for (const auto& event : boot.DepartureEvents()) {
            const std::string_view name = event.name;
            if (name == "gift-received") ++gifts;
            if (name == "diary-created") {
                Require(event.text.size() == 1 && event.text.front() == expected_player, "Room did not use the adopted player name");
                ++diaries;
            }
        }
        const auto activity = boot.RoomActivity();
        if (activity.serial == 1 && activity.pause_ticks) {
            Require(invited && gifts == 1 && bag_closed && !boot.RoomBag().visible && diaries == 1 &&
                    !buttons && !boot.RoomConversation().running, "The room started activity before the introduction returned");
            Require(activity.inputs.scene == 0 && activity.inputs.first_after_cleanup &&
                    activity.started_command && activity.started_command == activity.selected_command &&
                    activity.actor_wait_released && activity.pause_ticks >= 30 && activity.pause_ticks <= 60,
                    "First room activity did not finish and schedule its pause");
            if (replace_departed) {
                static constexpr unsigned first_question[]{0x7be42,0x5adf5,0x5faea,0x639a3,0x628cf};
                Require(!questions.empty() && questions.front()==first_question[actor], "Missing letter sender greeting");
                if (!actor) Require(questions==std::vector<unsigned>{0x7be42,0x7bf7a},
                                    "The second Toro did not ask both questions");
                if (actor==1) Require(questions.size()==1 || questions==std::vector<unsigned>{0x5adf5,0x5aec2},
                                      "Unexpected Robo greeting after the sender question");
                if (actor>1) Require(questions.size()==1, "Repeated question after replacement");
                std::printf("Replacement greeting actor %u first %x answers %u gift 1 diary 1\n",
                            actor, questions.front(), unsigned(questions.size()));
            }
            std::vector<std::uint32_t> pixels;
            Require(boot.Screen().CopyPixels(pixels) && pixels.size() == Display::width * Display::height &&
                    std::count_if(pixels.begin(), pixels.end(), [](auto color) { return color & 0xffffffu; }) > 1000,
                    "Missing visible room frame");
            std::printf("verified_first_room_activity serial=%u asc=%u pause=%u at_frame=%u\n",
                        activity.serial, *activity.started_command, activity.pause_ticks, boot.TitleFrame());
            return;
        }
    }
    throw std::runtime_error("Timed out waiting for the first room activity to finish");
}
}
