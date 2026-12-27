#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace dokodemo::gameplay { class RoomTalkState; struct RoomScriptVisits; }

namespace talk_sweep {
enum class Kind { running, roster, ask, draw, phrase, procedure, editor, lookup };
struct Pause {
    Kind kind;
    unsigned resume, block, topic, caller;
};

struct Speech {
    const std::string& suffix;
    bool nil;
    const std::map<unsigned,std::string>& pool;
    const std::map<unsigned,std::vector<unsigned>>& phrases;
};

// The observer in the opcode tests reads the paused VM. The driver has no
// write access to its program counter, stack, registers or script result.
std::shared_ptr<const dokodemo::gameplay::RoomScriptVisits> Track(dokodemo::gameplay::RoomTalkState&);
Pause Observe(const dokodemo::gameplay::RoomTalkState&);
Speech ReadSpeech(const dokodemo::gameplay::RoomTalkState&);
unsigned Procedure(const dokodemo::gameplay::RoomTalkState&,unsigned selection);
}
