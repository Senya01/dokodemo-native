#include "gameplay/room_word_entry.h"
#include "gameplay/nickname_owner.h"
#include "gameplay/profile_adoption.h"
#include <fstream>
#include "gameplay/title_renderer.h"
#include "test_font.h"

#include <algorithm>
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
void check_phone_field(const std::filesystem::path& title,const dokodemo::gameplay::TitleRenderer& ui,
                       const dokodemo::recovered::PackageView& font) {
    using namespace dokodemo::gameplay;
    NicknameEditor phone;
    std::string error;
    if(!phone.Load(title,error)) throw std::runtime_error(error);
    const auto draw=[&] {
        std::vector<std::uint8_t> frame(512*272*4);
        check(phone.Draw(ui,font,frame,0),"Cannot draw the phone keypad");
        return frame;
    };
    phone.OpenPhone("",0);
    for(unsigned i=0;i<9;++i) phone.Step(0);
    const auto empty=draw();
    const auto field=[&](std::string_view digits) {
        // SOFTKEY clip 17 frame 9, node 42. Each keypad character advances
        // a full cell regardless of the ink width stored in FONT.XFT.
        auto expected=empty;
        for(unsigned i=0;i<digits.size();++i)
            DrawUiText(digits.substr(i,1),290+16*int(i),65,font,expected,0,{85,47,13});
        check(phone.editing() && expected!=empty,"Missing phone digits");
        const auto actual=draw();
        for(int y=65;y<81;++y) {
            const int at=4*(512*y+290);
            check(std::equal(expected.data()+at,expected.data()+at+128*4,actual.data()+at),
                  "Editable phone field lost digits during scrolling");
        }
    };
    const std::string number="050-2580-1235";
    check(phone.AppendCommitted(number.substr(0,12)),"Phone prefix refused");
    phone.Step(circle); // The center key supplies the final 5.
    check(phone.text()==number && !phone.AppendCommitted("0"),"Wrong phone limit");
    field(number.substr(5));
    for(unsigned i=0;i<6;++i) check(phone.EraseLast(),"Phone Backspace refused");
    field(number.substr(0,7));

    phone.OpenPhone(number,0);
    for(unsigned i=0;i<9;++i) { draw(); phone.Step(0); }
    field(number.substr(5));
    phone.Step(square);
    phone.Step(0);
    phone.Step(circle);
    for(unsigned i=0;i<9;++i) phone.Step(0);
    check(phone.result() && *phone.result()==number,"Phone confirmation lost the displayed value");
}

// BOOT 22B14..22BB8 with the type-1 override at 202FC. Compare actual
// button selections to the original packed strings, including tabs and
// row separators. Never consult the editor's parsed groups or set a cursor.
void check_name_keys(const std::filesystem::path& title) {
    using namespace dokodemo::gameplay;
    struct Shape { unsigned columns, rows; };
    constexpr Shape groups[]={{5,5},{5,4},{5,4},{5,6},{5,2},{5,6},{5,2},{3,4},{5,2},{2,1},{4,2}};
    NicknameEditor keys;
    std::string error;
    if (!keys.Load(title,error)) throw std::runtime_error(error);
    const auto press=[&](unsigned button) {
        keys.Step(button);
        const auto sound=keys.se_mask();
        keys.Step(0);
        return sound;
    };
    const auto move_cursor=[&](unsigned direction) {
        check(press(direction)==(1u<<6),"Name cursor did not reach the requested cell");
    };
    for (bool player:{true,false}) {
        const auto owner=player ? "player" : "toro";
        std::ifstream source(title/"nickname-groups.bin",std::ios::binary);
        const auto open=[&](unsigned group) {
            if (player) keys.OpenName("",0);
            else keys.Open(0,0);
            for (unsigned i=0;i<9;++i) keys.Step(0);
            check(keys.editing() && keys.text().size()==(player?0u:4u),"Wrong name editor entry");
            const auto draft=keys.text();
            if (group/3==0) move_cursor(0x10);
            for (unsigned row=1;row<group/3;++row) move_cursor(down);
            if (group%3!=1) move_cursor(group%3 ? right : left);
            const auto cue=press(circle);
            keys.Step(0);
            keys.Step(0);
            check(keys.text()==draft && keys.choosing_kana()==(group!=11) &&
                  cue==(1u<<(group==11 ? 9 : 4)),"Wrong type-1 keyboard group");
            return draft;
        };
        for (unsigned group=0;group<11;++group) {
            const auto [columns,rows]=groups[group];
            unsigned accepted=0,blanks=0;
            for (unsigned y=0;y<rows;++y) {
                if (y) check(source.get()=='\n',"Name group row changed");
                for (unsigned x=0;x<columns;++x) {
                    const auto draft=open(group);
                    for (unsigned i=0;i<y;++i) move_cursor(down);
                    for (unsigned i=0;i<x;++i) move_cursor(right);
                    if (source.peek()=='\t') {
                        source.get();
                        check(press(circle)==(1u<<9) && keys.choosing_kana() && keys.text()==draft &&
                              press(cross)==(1u<<5) && !keys.choosing_kana() && keys.text()==draft,
                              "Blank name cell inserted text or trapped the cursor");
                        ++blanks;
                        continue;
                    }
                    char glyph[2];
                    check(bool(source.read(glyph,2)),"Missing source name cell");
                    const auto expected=draft+std::string(glyph,2);
                    check(press(circle)==(1u<<4) && !keys.choosing_kana() && keys.text()==expected,
                          "Name button committed the wrong character");
                    press(square);
                    press(circle);
                    for (unsigned i=1;i<9;++i) keys.Step(0);
                    ProfileText result;
                    check(keys.result() && result.Assign(*keys.result()) && result.text()==expected,
                          "Confirmed name differs from the selected cell");
                    ++accepted;
                }
            }
            check(source.get()==0,"Missing name group boundary");
            std::cout<<"Name keys "<<owner<<" group "<<group<<" columns "<<columns<<" rows "<<rows
                     <<" accepted "<<accepted<<" blanks "<<blanks<<'\n';
        }
        check(source.peek()==std::char_traits<char>::eof(),"Unexpected type-1 name group");
        open(11);
        check(keys.editing() && !keys.result(),"Disabled name key closed the editor");
        std::cout<<"Name keys "<<owner<<" disabled_group 11\n";
    }
}

void check_keyboard_holds(Editor& e,const dokodemo::recovered::PackageView& font) {
    for (unsigned held=1;held<=37;++held) {
        dokodemo::gameplay::SoftkeyDirections owner;
        for (unsigned n=0;n<held;++n) owner.Read(right);
        for (unsigned source=0;source<3;++source) {
            if (!source) e.Open(right,owner.samples());
            else e.OpenReading("",right,source==2,owner.samples());
            advance(e,9,right);
            check(e.row()==1 && e.column()==1,"Cursor advanced during opening");
            e.Step(right);
            const bool due=((held+9)%2)==0;
            check(e.column()==1+unsigned(due),"Caller repeat phase lost in the editor");
            e.Step(right);
            check(e.column()==2,"Held key did not repeat in the editor");
        }
    }

    // The edit clip consumes nine frames. A direction first sampled
    // inside it is still held on the first frame that accepts movement.
    e.OpenReading("",0);
    advance(e,9,down);
    e.Step(down);
    const auto early=e.row();
    e.Step(down);
    const auto repeated=e.row();

    e.Open(0);
    advance(e);
    e.Step(down);
    e.Step(down|right);
    const auto blocked=e.column();
    e.Step(0);

    // In a candidate list the two horizontal buttons have priority.
    e.Open(0);
    advance(e);
    tap(e,circle);
    advance(e,5);
    tap(e,circle);
    advance(e,5);
    check(e.candidate_count()==24,"Cold na candidates not available");
    tap(e,0x1000);
    check(e.choosing_candidate(),"Cold na candidates did not open");
    e.Step(left,&font);
    e.Step(left|right,&font);
    const auto index=e.candidate_index();
    std::cout<<"Editor opening "<<early<<" repeated "<<repeated<<" column "<<blocked<<" candidate "<<index<<'\n';
    check(early==1 && repeated==2 && blocked==1 && !index,"Keyboard hold order changed across editor modes");
    e.Step(0,&font);
    e.Step(right,&font);
    e.Step(right|down,&font);
    check(e.candidate_index()==1,"A held Right did not keep the candidate on its line");
    e.Step(0,&font);
    constexpr unsigned up=0x10;
    e.Step(down|up,&font);
    const auto wrapped=e.candidate_index();
    check(wrapped>1,"Fresh Up must wrap before Down on the first candidate line");
    e.Step(up,&font);
    e.Step(up|down,&font);
    check(e.candidate_index()<wrapped,"A held Up blocked a fresh Down in the vertical candidate path");
    // The word group has two rows. The reading group has one.
    e.Open(0);
    advance(e);
    e.Step(circle);
    for(unsigned n=0;n<10;++n) e.Step(down);
    check(e.picking() && !e.se_mask(),"Cursor moved before the next repeat");
    e.Step(down);
    check(e.se_mask()==1u<<6,"The opening key clip discarded repeat ticks");
    e.Step(down|right);
    e.Step(0);
    e.Step(circle);
    check(e.composition()=="\x83\x69","Second direction leaked into the kana group");

    e.OpenReading("",0);
    advance(e);
    e.Step(circle);
    advance(e,11,down);
    check(e.picking() && !e.se_mask(),"Reading picker grew a second row");
    e.Step(0);
    e.Step(right);
    e.Step(0);
    e.Step(circle);
    check(e.written()=="\x82\xc9","Reading picker moved to the wrong kana");
    e.OpenReading("",0);
    advance(e);
    e.Step(circle);
    advance(e,10,right);
    check(e.picking() && !e.se_mask(),"The reading clip generated an early repeat");
    e.Step(right);
    check(e.se_mask()==1u<<6,"The reading clip discarded repeat ticks");
    e.Step(0);
    e.Step(circle);
    check(e.written()=="\x82\xc9","Reading picker did not advance one cell");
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
    check_phone_field(argv[1],ui,font);
    check_name_keys(argv[1]);
    check_keyboard_holds(editor,font);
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
    // Two full readings with a common prefix. On the first editable frame
    // SOFTKEY node 42 starts at (28,97), with the last cell at (140,97).
    for(const auto& tail:{na,std::string("\x82\xc9")}) {
        const std::string prefix(15,'A');
        editor.OpenReading(prefix+tail,0);
        for(unsigned n=0;n<9;++n) {
            draw();
            editor.Step(0);
        }
        check(editor.phase()==Phase::editing,"Reading input did not open");
        const auto frame=draw();
        std::vector<std::uint8_t> mask(frame.size());
        dokodemo::gameplay::DrawUiText(tail,140,97,font,mask,0,{255,255,255});
        unsigned strokes=0;
        for(int y=97;y<113;++y) for(int x=140;x<156;++x) {
            const auto p=4*(512*y+x);
            if(mask[p]!=255) continue;
            ++strokes;
            check(frame[p]==85 && frame[p+1]==47 && frame[p+2]==13,"Last editable kana is clipped");
        }
        check(strokes>0,"Expected a final kana glyph");
        editor.Step(cross);
        check(editor.written()==prefix,"Cross did not remove the visible kana");
        advance(editor,5);
        for(auto k:{square,left,left,circle}) tap(editor,k);
        advance(editor);
        check(editor.phase()==Phase::closed_empty,"A cancelled suffix edit escaped");
    }
    editor.OpenReading(original,0,true);
    advance(editor,10000);
    check(editor.phase()==Phase::timed_out, "Script editing did not time out");
    std::cout << "Reading layouts, erase, cancel, commit, display, length and timeout passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
