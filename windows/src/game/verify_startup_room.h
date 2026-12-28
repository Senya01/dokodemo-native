#pragma once
#include <memory>

namespace dokodemo::gameplay {
class BootToDisplay;
struct RoomScriptVisits;
void VerifyStartupRoom(BootToDisplay& boot, unsigned actor=0, bool replace_departed=false,
                       std::shared_ptr<const RoomScriptVisits>* greeting=nullptr);
}
