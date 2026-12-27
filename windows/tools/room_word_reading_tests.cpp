#include "gameplay/room_word_reading.h"
#include <iostream>
#include <stdexcept>

using dokodemo::gameplay::FinishWordReading;
namespace {
void Check(bool value) { if(!value) throw std::runtime_error("Wrong source reading or registration"); }

std::string Pair(unsigned code) {
    return {static_cast<char>(code >> 8),static_cast<char>(code & 255)};
}

void CheckSourceReadings() {
    unsigned kana=0, letters=0, digits=0;
    auto direct=[](const std::string& input,const std::string& expected) {
        std::string text="old";
        Check(FinishWordReading(input,text,{}) && text==expected);
    };
    for(unsigned i=0;i<83;++i) {
        // Skip the vacant byte 0x7f. Prefix the input to retain small tsu.
        direct("a"+Pair(i<63 ? 0x8340+i : 0x8380+(i-63)),"A"+Pair(0x829f+i));
        ++kana;
    }
    for(unsigned i=0;i<26;++i) {
        // At BOOT 14EC0 both ranges share the same subtraction, including
        // the odd last output for a full-width lower-case z.
        direct(Pair(0x8260+i),std::string(1,static_cast<char>('A'+i)));
        direct(Pair(0x8281+i),std::string(1,static_cast<char>('b'+i)));
        letters+=2;
    }
    for(unsigned i=0;i<10;++i) {
        // Full-width digits add 0xfff7db3f at 14E9C and are filtered by
        // the signed comparison at 15054. Ordinary digits remain intact.
        const std::string decimal(1,static_cast<char>('0'+i));
        direct(Pair(0x824f+i)+decimal,decimal);
        ++digits;
    }
    direct(Pair(0x8362)+"-"+Pair(0x8394),Pair(0x82d4));
    direct("A"+Pair(0x8160)+"-"+Pair(0x817c),"A"+Pair(0x815b)+Pair(0x815b)+Pair(0x815b));
    std::cout<<"GAME39 kana "<<kana<<" letters "<<letters<<" digits "<<digits<<" mark cases 2\n";
}
}
int main() {
    try {
        const std::string kanji="\x96\xbc", na="\x82\xc8", katakana="\x83\x69";
        CheckSourceReadings();
        int calls=0;
        std::string key,form,reading="old";
        auto record=[&](std::string_view k,std::string_view v) {
            ++calls; key=k; form=v; return true;
        };
        Check(FinishWordReading("",reading,record) && reading=="old" && calls==0);
        Check(FinishWordReading(katakana,reading,record) && reading==na && calls==0);
        reading=na;
        Check(FinishWordReading(kanji,reading,record) && reading==na && calls==1 && key==na && form==kanji);
        reading=kanji+katakana;
        Check(FinishWordReading(kanji,reading,record) && reading==na && key==kanji+katakana);
        reading.clear();
        Check(FinishWordReading(kanji,reading,record) && reading.empty() && key==kanji && form==kanji);
        reading=katakana;
        Check(!FinishWordReading(kanji,reading,{}) && reading==katakana);
        std::cout<<"Word reading normalization and conditional NJ arguments passed\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<"\n"; return 1; }
}
