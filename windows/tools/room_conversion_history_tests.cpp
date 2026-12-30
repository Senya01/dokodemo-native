#include "core_hash.h"
#include "gameplay/room_word_entry.h"
#include "gameplay/title_renderer.h"
#include "test_font.h"
#include "gameplay/retail_save_slot.h"
#include <algorithm>
#include <array>
#include <fstream>
#include "gameplay/room_word_conversion.h"

#include <iostream>
#include <stdexcept>

namespace {
using dokodemo::gameplay::RoomWordConversion;
using Text = std::string;
const Text prefix = "\x82\xc8"; // na
const Text suffixes[]{"", "\x82\xc9", "\x82\xdc", "\x82\xd6", "\x82\xe0",
                      "\x82\xaa", "\x82\xf0", "\x82\xcd", "\x82\xa9", "\x82\xab"};

void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

// The recorded lists use CP932 strings followed by NUL, little-endian 16-bit
// counts and the grammatical classes of the first and last pieces in a row.
struct Lists {
    dokodemo::core::Sha256 digest;
    unsigned lists=0, rows=0;
    void number(unsigned value) {
        check(value<=65535, "Unexpected candidate extent or class");
        const std::uint8_t bytes[]{std::uint8_t(value), std::uint8_t(value>>8)};
        digest.update(bytes, sizeof(bytes));
    }
    void text(const Text& value) {
        digest.update(reinterpret_cast<const std::uint8_t*>(value.c_str()), value.size()+1);
    }
    void read(const RoomWordConversion& engine, const Text& query) {
        const auto candidates=engine.Lookup(query);
        check(candidates && !candidates->empty() && candidates->size()<=65535, "Missing candidate list");
        ++lists;
        text(query);
        number(unsigned(candidates->size()));
        for (const auto& entry : *candidates) {
            ++rows;
            text(entry.reading);
            text(entry.written);
            number(entry.left_pos);
            number(entry.right_pos);
        }
    }
    void verify(const char* label, const char* expected) const {
        const auto result=dokodemo::core::hex_digest(digest.digest());
        std::cout << label << " lists=" << lists << " candidates=" << rows << " sha256=" << result << '\n';
        check(result==expected, "Candidate spelling, reading, class or order changed");
    }
};

void learned_particle(const RoomWordConversion& cold) {
    // Select a real single-kanji alternative absent from the cold joins.
    const Text stem="\x82\xd0", particle="\x82\xf0", blocked="\x82\xa2";
    const auto heads=cold.Lookup(stem), plain=cold.Lookup(stem+particle), other=cold.Lookup(stem+blocked);
    check(heads && plain && other,"Missing phonetic queries for a learned stem");
    const auto absent=[](const auto& rows,const Text& spelling) {
        return std::none_of(rows.begin(),rows.end(),[&](const auto& r){ return r.written==spelling; });
    };
    const auto head=std::find_if(heads->begin(),heads->end(),[&](const auto& row) {
        return row.reading==stem && row.left_pos==186 && row.right_pos==32 &&
               absent(*plain,row.written+particle) && absent(*other,row.written+blocked);
    });
    check(head!=heads->end(),"No single-kanji selection for the learned join");
    auto live=cold;
    Text written,reading,input=stem;
    check(live.CommitCandidate(*head,written,reading,input,8)==true &&
          written==head->written && reading==stem,"Failed to learn the selected head");
    const auto verify=[&](const RoomWordConversion& engine,unsigned left) {
        const auto joined=engine.Lookup(stem+particle), denied=engine.Lookup(stem+blocked);
        check(joined && !joined->empty() && joined->front().written==written+particle &&
              joined->front().reading==stem+particle && joined->front().left_pos==left &&
              joined->front().right_pos==257,"Lost learned head or terminal class on a legal join");
        check(denied && absent(*denied,written+blocked),"Attached an incompatible ending");
    };
    verify(live,190);
    check(live.FinishWord(written,reading) && reading==stem,"Failed to register the learned head");
    verify(live,198);
    auto restored=cold;
    check(restored.RestoreHistory(live.SaveHistory()),"Cannot reload the learned head");
    verify(restored,198);
}

void learn(const RoomWordConversion& cold, unsigned index, unsigned alternative, const char* reference) {
    const auto query=prefix+suffixes[index];
    const auto candidates=cold.Lookup(query);
    check(candidates && !candidates->empty(), "No source candidates");
    Lists selected, loaded;
    for (const auto& candidate : *candidates) {
        auto engine=cold;
        Text written, reading, composition=query;
        check(engine.CommitCandidate(candidate,written,reading,composition,8)==true &&
              written==candidate.written && !reading.empty() && composition.empty(), "Candidate not committed");
        const auto bytes=engine.SaveHistory();
        auto restored=cold;
        check(restored.RestoreHistory(bytes) && restored.SaveHistory()==bytes, "Lost candidate history");
        for (auto* lists : {&selected,&loaded}) {
            const auto& converter=lists==&selected ? engine : restored;
            lists->read(converter,query);
            if (alternative) lists->read(converter,prefix+suffixes[alternative]);
            lists->read(converter,prefix);
        }
    }
    selected.verify("After selection",reference);
    loaded.verify("After history reload",reference);
}
}

#include "room_long_history_test.inc"
#include "room_keyboard_spans_test.inc"
#include "room_grammar_test.inc"

int main(int argc, char** argv) try {
    if(argc==3 && Text(argv[2])=="--stems") return grammar_test::Stems(argv[1]);
    if(argc==3 && Text(argv[2])=="--connections") return grammar_test::Connections(argv[1]);
    if(argc==3 && Text(argv[2])=="--punctuation") return grammar_test::Punctuation(argv[1]);
    if(argc==3 && Text(argv[2])=="--spans") return keyboard_spans::Run(argv[1]);
    if(argc==3 && Text(argv[2])=="--mixed") return keyboard_spans::Mixed(argv[1]);
    if(argc==3 && Text(argv[2])=="--phonetic") return keyboard_spans::Phonetic(argv[1]);
    if(argc==3) return long_history::Run(argv[1],argv[2]);
    check(argc==2,"Supply the local post-profile assets");
    RoomWordConversion cold;
    Text error;
    if (!cold.Load(argv[1],error)) throw std::runtime_error(error);
    learned_particle(cold);
    Lists original;
    for (const auto& suffix : suffixes) original.read(cold,prefix+suffix);
    original.verify("Cold","3d464f4dd1cc8ae7488feb5a61b331307e14a7f58f08c05606e352233daee5e5");
    // Each selection starts from a fresh history. Also check the competing
    // parse before the prefix for naka and naki.
    learn(cold,1,0,"e897b5ab87b1d1d81492bd33b8f7ce9bc76afee949a237b584174211797e93ff");
    learn(cold,8,9,"0ca44b1f42adc77c1537138ba2b99c7e5d1c2efeb59c7645709c9a3e30dc6faa");
    learn(cold,9,8,"bf7b91404ee94002ee0319ecf176e6a3c272950a5e06caf0fb49ae855ab402d8");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
