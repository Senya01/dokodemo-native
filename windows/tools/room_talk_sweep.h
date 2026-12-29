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

template<class Bits>
std::string DispatchIds(const Bits& seen, char separator=',') {
    std::string ids;
    for (unsigned i=0;i<seen.size();++i) if (seen[i]) {
        if (!ids.empty()) ids+=separator;
        ids+=std::to_string(i);
    }
    return ids.empty() ? std::string("-") : ids;
}

struct Speech {
    const std::string& suffix;
    bool nil;
    const std::map<unsigned,std::string>& pool;
    const std::map<unsigned,std::vector<unsigned>>& phrases;
};

// The observer in the opcode tests reads the paused VM. The driver has no
// write access to its program counter, stack, registers or script result.
std::shared_ptr<const dokodemo::gameplay::RoomScriptVisits> Track(dokodemo::gameplay::RoomTalkState&,bool program=false);
Pause Observe(const dokodemo::gameplay::RoomTalkState&);
std::string Literal(const dokodemo::gameplay::RoomTalkState&,unsigned root,unsigned pc);
std::string Remark(const dokodemo::gameplay::RoomTalkState&,unsigned entry,const std::string& word);
Speech ReadSpeech(const dokodemo::gameplay::RoomTalkState&);
unsigned RetryRow(const dokodemo::gameplay::RoomTalkState&);
unsigned Procedure(const dokodemo::gameplay::RoomTalkState&,unsigned selection);
}
