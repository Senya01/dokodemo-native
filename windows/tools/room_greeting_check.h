#pragma once

// Message locations belong to different actor scripts. Several actors use
// common helpers on the way back from the greeting.
inline bool IsContactGreeting(unsigned actor, unsigned pc) {
    switch (actor) {
    case 0:return pc>=0x7d445 && pc<0x7d4cc;
    case 1:return pc==0x5bde2 || pc==0x5bdf9;
    case 2:return pc==0x620a4 || (pc>=0x9624 && pc<0x967f);
    case 3:return pc==0x65510 || (pc>=0x9561 && pc<0x9646);
    case 4:return pc==0x66083 || (pc>=0xa216 && pc<0xa2d5);
    default:return false;
    }
}
