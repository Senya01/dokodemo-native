#pragma once
#include <memory>
#include <string_view>

namespace dokodemo::gameplay {
class BootToDisplay;
struct RoomScriptVisits;
void VerifyStartupRoom(BootToDisplay& boot, unsigned actor=0, bool replace_departed=false,
                       std::shared_ptr<const RoomScriptVisits>* greeting=nullptr,
                       std::string_view expected_player="AKI");
}
