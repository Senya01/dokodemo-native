#include "gameplay/room_word_entry.h"
#include "gameplay/title_renderer.h"
#include "test_font.h"

#include <iostream>

namespace {
using Editor=dokodemo::gameplay::RoomWordEntry;
using Phase=Editor::Phase;
constexpr unsigned down=0x40, right=0x20, left=0x80, circle=0x2000, cross=0x4000, square=0x8000;

void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}
void advance(Editor& e, unsigned count=10, unsigned key=0) {
    for (unsigned i=0;i<count;++i) e.Step(key);
}
void tap(Editor& e, unsigned key) {
    e.Step(key);
    e.Step(0);
}
void group(Editor& e, unsigned page, unsigned cell, unsigned choice) {
    for (unsigned i=0; e.row()!=cell/3 && i<5; ++i) tap(e,down);
    for (unsigned i=0; (e.column()!=cell%3 || e.page()!=page) && i<6; ++i) {
        tap(e,right);
        advance(e,5);
    }
    check(e.row()==cell/3 && e.column()==cell%3 && e.page()==page, "Wrong keyboard page or cell");
    tap(e,circle);
    advance(e,5);
    if (e.picking()) {
        for (unsigned i=0; i<choice/5; ++i) tap(e,down);
        for (unsigned i=0; i<choice%5; ++i) tap(e,right);
        tap(e,circle);
    }
    check(!e.picking() && e.composition().empty() && !e.candidate_count(), "Reading triggered conversion");
}
}

int main(int argc, char** argv) try {
    check(argc==3, "Need title media and font");
    const auto font=dokodemo::load_test_font(argv[2]);
    Editor editor;
    dokodemo::gameplay::TitleRenderer ui;
    std::string error;
    if (!editor.Load(argv[1],error) || !ui.LoadSoftkey(argv[1],error)) throw std::runtime_error(error);
    const auto draw=[&] {
        std::vector<std::uint8_t> frame(512*272*4);
        check(editor.Draw(ui,frame,0,&font), "Reading keyboard rendering");
        return frame;
    };
    const std::string na="\x82\xc8", original=na+"\x82\xa9";
    editor.OpenReading(original,circle);
    advance(editor,12,circle);
    check(editor.is_reading_edit() && editor.written()==original && !editor.picking(), "Held selection leaked");
    const auto initial=draw();
    advance(editor,10000);
    check(editor.phase()==Phase::editing,"A notebook session inherited the script timeout");
    tap(editor,cross);
    advance(editor,6);
    check(editor.written()==na, "Erase one kana");
    group(editor,0,4,1);
    check(editor.written()==na+"\x82\xc9" && draw()!=initial, "Edited reading and display");
    for (auto k : {square,left,left,circle}) tap(editor,k);
    advance(editor);
    check(editor.phase()==Phase::closed_empty, "Cancel returned a draft");
    constexpr std::string_view keys[]{" ", "ABC", "DEF", "GHI", "JKL", "MNO",
                                     "PQRS", "TUV", "WXYZ", "-", " ", "1234567890"};
    for (unsigned cell=0;cell<12;++cell) {
        for (unsigned c=0;c<keys[cell].size();++c) {
            editor.OpenReading("",0);
            advance(editor);
            group(editor,1,cell,c);
            const bool disabled=cell==0 || cell==9 || cell==10;
            check(editor.written()==(disabled ? std::string{} : std::string(1,keys[cell][c])),
                  "Unexpected literal or active key");
        }
    }
    editor.OpenReading(original,0);
    advance(editor);
    group(editor,1,1,0);
    group(editor,1,11,0);
    group(editor,1,9,0);
    check(draw()!=initial && editor.written()==original+"A1-", "Second page input");
    tap(editor,square);
    tap(editor,square);
    advance(editor);
    check(editor.phase()==Phase::closed_word && editor.written()==original+"A1-" &&
          editor.reading()==original+"A1\x81\x5b", "Literal and normalized fields diverged");
    editor.OpenReading(std::string(15,'A'),0);
    advance(editor);
    group(editor,0,4,0);
    group(editor,0,4,0);
    check(editor.written()==std::string(15,'A')+na, "Wrong 16-unit reading limit");
    editor.OpenReading(original,0,true);
    advance(editor,10000);
    check(editor.phase()==Phase::timed_out, "Script editing did not time out");
    std::cout << "Reading layouts, erase, cancel, commit, display, length and timeout passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
