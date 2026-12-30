#include "gameplay/room_memories_renderer.h"
#include "gameplay/nickname_owner.h"

namespace diary_pages {
using namespace dokodemo::gameplay;
using Bytes=std::vector<std::uint8_t>;

void Close(RoomNotebookDiary& diary) {
    diary.Step(0);
    diary.Step(0x4000);
    Require(diary.closing(),"Diary ignored Back");
    diary.Step(0);
    Require(!diary.visible(),"Diary failed to close");
}

void Turn(RoomNotebookDiary& diary,unsigned key,unsigned expected) {
    const auto was=diary.current();
    diary.Step(0);
    diary.Step(key);
    Require(diary.turning_page() && diary.selection()==expected && diary.current()==was,
            "The new leaf appeared before the page turn");
    diary.FinishPageTurn(0);
    Require(!diary.ready() && diary.current()==expected,"The page did not change under cover");
    diary.Step(0);
    Require(diary.ready(),"The page never finished opening");
}

void Pages(RoomNotebookDiary& diary, const RetailSaveProfile& clean,unsigned actor,
           RoomMemoriesRenderer& renderer,const dokodemo::recovered::PackageView& font) {
    constexpr unsigned left=0x80,right=0x20;
    // Profiles, including their archive banks, are 68,432 bytes apiece.
    // Reuse two independent buffers throughout the five diary cases.
    const auto working=std::make_unique<RetailSaveProfile>(clean);
    auto& profile=*working;
    const auto owner=profile.ReadProfile();
    dokodemo::recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(54,1,"Diary page regression");
    RoomMessages staging;
    diary.Restore(profile);
    const auto name=(actor==1 || actor==3)?owner.nickname.text():owner.player.text();
    Require(diary.RecordFirstDay(staging,rng,name,2026,11,18) &&
            diary.RecordToday(7,"draft",2026,11,19) &&
            diary.RecordToday(8,"second",2026,11,19) &&
            diary.RecordToday(9,"third",2026,11,20) &&
            !diary.RecordToday(10,"",2026,11,21) &&
            !diary.RecordToday(10,std::string(200,'x'),2026,11,21) &&
            !diary.RecordToday(10,"invalid date",2026,2,29) &&
            profile.StoreDiary(diary),"Diary staging or input bounds failed");
    const auto first=std::string(diary.entry_text());
    diary.Restore(profile);
    diary.Open(0,2026,11,20,18);
    diary.Step(0);
    Require(diary.page_count()==3 && diary.current()==2 && !diary.page_has_content() &&
            diary.page().photo==9 && diary.page().text=="third","Today's page was exposed early");
    Bytes hidden(0x200000),visible(0x200000);
    Require(renderer.DrawDiary(diary,font,hidden,0),"Could not render a hidden page");
    diary.Step(right);
    Require(diary.ready() && diary.current()==2,"Went past the latest page");
    Turn(diary,left,1);
    Require(diary.page_has_content() && diary.page().photo==8 && diary.page().date[2]==19 &&
            diary.page().text=="second" && !diary.RecordToday(11,"replacement",2026,11,19),
            "The second day was overwritten or not exposed");
    Turn(diary,left,0);
    Require(diary.entry_revealed() && diary.page().photo==12 && diary.page().date[2]==18 &&
            diary.page().text==first,"Lost the original first-day entry");
    diary.Step(left);
    Require(diary.ready() && diary.current()==0,"Went past the earliest page");
    Turn(diary,right,1);
    Turn(diary,right,2);
    Close(diary);
    Require(profile.StoreDiary(diary),"Could not save page visibility");
    const auto comparison=std::make_unique<RetailSaveProfile>(profile);
    diary.Restore(*comparison);
    diary.Open(0,2026,11,20,8,true);
    diary.Step(0);
    Require(diary.page_has_content() && comparison->StoreDiary(diary),"The departed diary stayed blank");
    Close(diary);
    diary.Restore(profile);
    diary.Open(0,2026,11,20,19);
    diary.Step(0);
    Require(diary.page_has_content() && diary.current()==2 && diary.page().photo==9 &&
            renderer.DrawDiary(diary,font,visible,0) && visible!=hidden &&
            profile.StoreDiary(diary) && profile.bytes()==comparison->bytes(),
            "The evening and post-departure reveals differ");
    Close(diary);

    // Occupy the last slot and reopen the same list with a clean change flag.
    {
        constexpr unsigned circle=0x2000;
        RoomMemories book;
        const auto step=[&](unsigned buttons) {
            Require(!book.Step(*comparison,buttons),"Unexpected diary overwrite");
        };
        const auto last_slot=[&] {
            book.Open(*comparison,true,0);
            step(0); step(0x10); step(0);
            Require(book.ready() && book.selection()==9,"Cannot reach the last archive slot");
        };
        last_slot();
        Require(book.Step(*comparison,circle)==10u,"Cannot fill the last archive slot");
        last_slot();
        for(unsigned arrow:{right,left}) for(bool early:{false,true}) {
            if(early) step(arrow);
            step(arrow|circle);
            for(unsigned n=0;n<11;++n) step(arrow); // Prepare and ten opening frames.
            Require(book.prompt().active() && !book.prompt().cursor(),"Overwrite did not open on Yes");
            if(early) {
                step(arrow);
                Require(!book.prompt().cursor() && !book.prompt().se_mask(),"Early archive repeat");
            }
            step(arrow|circle);
            Require(book.prompt().active() && book.prompt().cursor()==unsigned(arrow==right) &&
                    book.prompt().se_mask()==(1u<<6),"Overwrite lost the held arrow to Circle");
            step(0);
            if(arrow==left) { step(right); step(0); }
            Require(book.prompt().cursor()==1,"Cannot decline the overwrite");
            step(circle);
            for(unsigned n=0;n<20 && !book.ready();++n) step(0);
            Require(book.ready() && !book.changed() && book.selection()==9,
                    "Declining an overwrite changed the last archive");
        }

        // Two identical unselected rows on the same paper. Only the
        // third end date reaches the button guide at the bottom of the list.
        book.Open(*comparison,true,0);
        step(0);
        for(unsigned slot:{2u,3u}) {
            step(0x40); step(0);
            Require(book.Step(*comparison,circle)==slot,"Cannot stage matching archive rows");
            step(0);
        }
        constexpr unsigned page_offset=512*272*4;
        const auto capture=[&](Bytes& out) {
            std::fill(out.begin(),out.end(),0);
            book.Open(*comparison,false,0);
            step(0);
            const auto& row=book.snapshot().banks.at(2);
            Require(row.actor==int(actor) && row.nickname==owner.nickname.text() &&
                    row.player==owner.player.text() && row.first[2]==18 && row.last[2]==20 &&
                    renderer.Draw(book,font,out,0),"Wrong owner or dates on the third memory");
            step(0x40); step(0); step(0x40); step(0);
            for(unsigned key:{circle,right,right}) {
                step(key);
                Require(book.turning_page(),"Missing archive turn");
                book.FinishPageTurn(0);
                step(0);
            }
            Require(book.selection()==2 && book.snapshot().page.photo==9 &&
                    renderer.Draw(book,font,out,page_offset),"Cannot draw the archived last photo");
        };
        capture(hidden);
        // ENIKKI node 78 and ENIKKI_OMOIDE node 173 both put layout 1 at
        // (46,81). Compare the same 110 x 80 interior as the picture checks.
        for(unsigned y=81+32;y<81+112;++y) {
            const unsigned at=4*(512*y+46+16);
            Require(std::equal(visible.begin()+at,visible.begin()+at+440,hidden.begin()+page_offset+at),
                    "Archive changed the resident's illustration");
        }
        auto next=owner;
        next.actor=(actor+1)%5;
        Require(next.nickname.Assign("NAME") && next.player.Assign("AKI"),"Replacement profile");
        comparison->AdoptReplacing(next);
        capture(visible);
        Require(visible==hidden,"Replacement changed the archive labels, seal or illustrated page");

        unsigned ink=0,lost=0,changed=0;
        for(int y=162;y<178;++y) for(int x=322;x<384;++x) {
            const auto* middle=visible.data()+4*(512*y+x);
            const bool differs=!std::equal(middle,middle+3,middle+4*512*60);
            changed+=differs;
            if(middle[0]==137 && middle[1]==101 && middle[2]==71) { ++ink; lost+=differs; }
        }
        Require(ink>0,"Archive did not draw the end date");
        if(changed) throw std::runtime_error("Third archive date differs in "+std::to_string(changed)+
            " pixels including "+std::to_string(lost)+" of "+std::to_string(ink)+" ink pixels");
    }
    diary.Restore(profile);
    diary.Open(0,2026,11,19,7);
    diary.Step(0);
    Require(diary.current()==1 && diary.page_count()==3 && diary.page_has_content(),
            "A reversed date lost a revealed page");
    Turn(diary,right,2);
    Close(diary);

    // Empty rows do not terminate a bank copy. The first empty row is selectable
    // and later revealed rows retain their physical positions and unused bytes.
    profile.StampForSave({0,0,0,19,20,11,2026});
    const auto& bytes=profile.bytes();
    std::vector<std::uint8_t> data(bytes.begin(),bytes.end());
    constexpr unsigned base=0x114, size=0xdc;
    std::copy_n(data.data()+base+2*size,size,data.data()+base+3*size);
    std::copy_n(clean.bytes().data()+base+2*size,size,data.data()+base+2*size);
    data[base+size+2]=0x57;
    data[base+3*size+83]=0x7d;
    *comparison=clean;
    Require(comparison->RestoreFromUtility(data.data(),data.size()),"Cannot load a sparse diary");
    diary.Restore(*comparison);
    diary.Open(0,2026,11,21,19);
    diary.Step(0);
    Require(diary.current()==2 && diary.page_count()==4 && diary.row_index()==2 && !diary.page_has_content(),
            "Empty page hid a later entry");
    Turn(diary,right,3);
    Require(diary.row_index()==3 && diary.page().photo==9 && diary.page().text=="third" &&
            comparison->StoreDiary(diary) &&
            std::equal(data.begin()+base,data.end(),comparison->bytes().begin()+base),
            "Restoring pages changed padding, owner or archive bytes");
    Close(diary);

    profile=clean;
    diary.Restore(profile);
    for(unsigned day=1;day<=28;++day)
        Require(diary.RecordToday(day,"row",2026,12,day),"Diary filled before row 28");
    Require(!diary.RecordToday(29,"overflow",2026,12,29) && profile.StoreDiary(diary),
            "Full diary accepted an extra row");
    diary.Restore(profile);
    diary.Open(0,2026,12,29,0);
    diary.Step(0);
    Require(diary.page_count()==28 && diary.current()==27 && diary.page_has_content(),
            "Full diary selected a nonexistent page");
    for(int i=27;i>=0;--i) {
        Require(diary.row_index()==unsigned(i) && diary.page().photo==i+1 &&
                diary.page().date[2]==unsigned(i+1) && diary.page_has_content(),"Wrong page after cold restore");
        if(i) Turn(diary,left,unsigned(i-1));
    }
    Close(diary);
    std::string first_turn;
    for(unsigned duration=1;duration<=37;++duration) {
        DirectionRepeats room;
        for(unsigned n=0;n<duration;++n) room.Tick(left);
        diary.Restore(profile);
        diary.Open(left,2026,12,29,0,false,room.samples());
        for(unsigned n=0;n<10;++n) diary.Step(left,n==9);
        Require(diary.ready() && diary.selection()==27,"Left leaked through the diary cover");
        diary.Step(left);
        Require(diary.turning_page()==(duration%2==0),"Lost the incoming diary repeat phase");
        first_turn.push_back(diary.turning_page()?'1':'2');
        if(diary.ready()) diary.Step(left);
        Require(diary.turning_page() && diary.selection()==26 && diary.current()==27,
                "The old diary leaf was replaced before closing");
        for(unsigned n=0;n<17;++n) diary.Step(left,false);
        diary.FinishPageTurn(left);
        diary.Step(left);
        diary.Step(left);
        Require(diary.ready() && diary.current()==26,"Second page turn started too soon");
        diary.Step(left);
        Require(diary.turning_page() && diary.selection()==25,"Left lost its phase across two page turns");
        diary.FinishPageTurn(0);
        diary.Step(0);
        Close(diary);
    }
    std::cout<<"First move diary "<<actor<<' '<<first_turn<<'\n';
    std::cout<<"Input diary actor "<<actor<<" holds 37 turns 74\n";
    diary.Restore(profile);
    diary.Open(0,2026,12,29,0);
    diary.Step(0);
    // A held arrow becomes eligible on tick 11, then once every two ticks.
    diary.Step(left|0x4000);
    Require(diary.turning_page() && diary.selection()==26,"Page turns lost precedence over Back");
    diary.FinishPageTurn(left);
    for(unsigned tick=2;tick<=10;++tick) {
        diary.Step(left);
        Require(diary.ready() && diary.current()==26,"Held direction repeated too soon");
    }
    diary.Step(left);
    Require(diary.turning_page() && diary.selection()==25,"Missing direction repeat");
    diary.FinishPageTurn(left);
    diary.Step(left);
    diary.Step(left);
    Require(diary.turning_page() && diary.selection()==24,"Wrong repeat interval");
    diary.FinishPageTurn(0);
    diary.Step(0);
    Close(diary);
    // A malformed late row must not replace the first rows already loaded.
    for(const unsigned field : {0u,4u,8u,0xd4u}) {
        auto malformed=data;
        auto at=malformed.begin()+base+3*size;
        if(field==8) std::fill_n(at+8,200,std::uint8_t{'x'});
        else at[field]=0xfe;
        *comparison=clean;
        Require(comparison->RestoreFromUtility(malformed.data(),malformed.size()),"Cannot set up malformed diary");
        bool rejected=false;
        try { diary.Restore(*comparison); } catch(const std::invalid_argument&) { rejected=true; }
        Require(rejected && diary.entry_date()==std::array<unsigned,3>{2026,12,1} &&
                diary.entry_text()=="row","Invalid diary partially replaced an existing bank");
    }
    Require(profile.StoreDiary(diary) && std::equal(profile.bytes().begin()+base+28*size,
            profile.bytes().end(),clean.bytes().begin()+base+28*size),"Diary overran the current rows");
}

// Event 7, Usagi writing to Toro. Use two names accepted by the title
// picker and the released descriptor, including its whole body and photo.
void LetterCaption(const std::filesystem::path& game, const RetailSaveProfile& clean,
                   RoomNotebookDiary& diary, RoomMemoriesRenderer& renderer,
                   const dokodemo::recovered::PackageView& font) {
    constexpr unsigned id=131;
    const auto media=game/"assets/game/post-profile";
    const auto entry=calendar_diary_checks::ReadCatalog(media,0).rows.at(id);
    Require(entry.key==0x500002,"Missing Usagi letter to Toro");
    const auto profile=clean.ReadProfile();
    std::string error;
    NicknameEditor keys;
    if(!keys.Load(game/"assets/game/title",error)) throw std::runtime_error(error);
    const auto tap=[&](unsigned key) {
        keys.Step(key);
        for(unsigned n=0;n<10;++n) keys.Step(0);
    };
    // Each number denotes a title key group times ten plus a cell
    // on its first row. Return the bytes accepted by the picker.
    const auto name=[&](bool nickname,const std::vector<unsigned>& cells) {
        if(nickname) keys.Open(2,0);
        else keys.OpenPlayer(0);
        tap(0);
        for(unsigned n=0;n<4 && !keys.text().empty();++n) tap(0x4000);
        unsigned row=1,col=1;
        for(const auto cell:cells) {
            const unsigned r=cell/10/3,c=cell/10%3;
            while(row<r) { tap(0x40); ++row; }
            while(row>r) { tap(0x10); --row; }
            while(col<c) { tap(0x20); ++col; }
            while(col>c) { tap(0x80); --col; }
            tap(0x2000);
            for(unsigned x=0;x<cell%10;++x) tap(0x20);
            tap(0x2000);
        }
        tap(0x8000); tap(0x8000);
        Require(keys.result() && keys.result()->size()==2*cells.size(),"Wrong title name length");
        return *keys.result();
    };
    const auto sender_player=name(false,{20,12,80,14}); // Sakurako
    RoomVocabulary words;
    RoomMessages clean_messages;
    if(!words.Load(media,profile,error)) throw std::runtime_error(error);
    dokodemo::recovered::RngNativeOwner rng;
    rng.ImportCurrentState64(1,1,"letter caption");
    words.SetCalendarMinute(calendar_diary_checks::Minute(11,21));
    words.StartActorScript(0,&rng);
    if(!clean_messages.LoadDiary(media,0,profile.packed_birthday,words,error))
        throw std::runtime_error(error);
    unsigned total_lost=0,total_outside=0;
    const auto capture=[&](const std::string& nick) {
        auto messages=clean_messages;
        diary.Restore(clean);
        Require(diary.RecordFirstDay(messages,rng,profile.player.text(),2026,11,18),"Missing first day");
        messages.Clear();
        Require(messages.RecordScheduledDiary(id,entry.text,0x500000,
                {words,rng,profile.nickname.text(),profile.player.text(),{},nick,sender_player}) &&
                diary.RecordToday(id,messages.DiaryText(),2026,11,21),"Missing letter entry");
        diary.Open(0,2026,11,21,19);
        diary.Step(0);
        Require(diary.page_has_content() && diary.row_index()==1 && diary.page().photo==int(id),
                "Wrong evening page for the return letter");
        const auto text=messages.DiaryText();
        const auto first=text.find('\n');
        Require(first!=text.npos && text.substr(0,first).find(sender_player)!=text.npos,
                "Missing previous player on first line");
        const auto second=text.substr(first+1);
        const auto line=second.substr(0,second.find('\n'));
        Require(line.size()==24+nick.size() && line.substr(0,nick.size())==nick,
                "Previous nickname changed or the letter lost its suffix");
        Bytes frame(0x200000),mask(512*272*4);
        Require(renderer.DrawDiary(diary,font,frame,0),"Cannot draw Usagi letter");
        DrawUiText(line,42,216,font,mask,0,{255,255,255});
        unsigned opaque=0,lost=0,outside=0;
        for(int y=216;y<232;++y) for(int x=42;x<480;++x) {
            const auto p=4*(512*y+x);
            if(mask[p] && x>=308) ++outside;
            if(mask[p]!=255) continue;
            ++opaque;
            if(frame[p]!=253 || frame[p+1]!=253 || frame[p+2]!=253) ++lost;
        }
        std::cout<<"Usagi letter Toro 131 nickname "<<nick.size()/2<<" width "<<MeasureUiText(nick,font)
                 <<" line width "<<MeasureUiText(line,font)<<" available 266 strokes "<<opaque
                 <<" missing "<<lost<<" ink outside photo "<<outside<<'\n';
        Require(opaque!=0,"No visible letter stroke reference");
        total_lost+=lost;
        total_outside+=outside;
        return frame;
    };
    const auto brief=capture(name(true,{51,40}));       // Hina
    const auto full=capture(name(true,{51,60,100,81})); // Himawari
    // ENIKKI 78 places the 272x204 photograph at (36,29). Node 94
    // starts at (42,198). Only the second white caption may change.
    unsigned changed=0,escaped=0;
    for(int y=0;y<272;++y) for(int x=0;x<480;++x) {
        const auto p=4*(512*y+x);
        if(std::equal(brief.begin()+p,brief.begin()+p+3,full.begin()+p)) continue;
        ++changed;
        if(x<42 || x>=308 || y<216 || y>=232) ++escaped;
    }
    std::cout<<"Usagi letter Toro 131 changed "<<changed<<" outside photo caption "<<escaped<<std::endl;
    Require(!total_lost && !total_outside,"Letter caption obscured or outside photograph");
    Require(changed && !escaped,"The sender nickname changed pixels outside its photo caption");
}

int Test(const std::filesystem::path& game) {
    constexpr unsigned counts[]{135,136,136,138,135};
    // SHA-256 of the 110 by 80 pixel rectangle at (16,32) in descriptor order.
    // The reference is decoded from the original GIM records using graphics_gim.
    constexpr const char* reference[]{
        "39747f019adaf392924ea12962824676862926b42fb3f6a2affdd46e36666834",
        "2d6c5184d9b8f9c1c0c3f91eeb8284696d5af38f92b0bee0cb04551e504af167",
        "d2f219ba0979ba3c98138a215f3e9ebe9543875457c5f5502b04d74f226dc36a",
        "303458e1e9c699bcf60e5604c2bbf39fef542bf8f8195f0b4ba2a2348b6644a9",
        "2a2e37336dc94993a73085758a65a36ff0d5c520bb41db7209a10ef8084d048f"};
    const auto font=RoomFont(game);
    const auto directory=game/"assets/game/notebook";
    std::ifstream table(directory/"memories.bin",std::ios::binary);
    Bytes rows((std::istreambuf_iterator<char>(table)),{});
    Require(rows.size()==27416,"Expected the complete diary picture table");
    std::size_t next=rows.size()-680*40;
    std::string error;
    RoomMemoriesRenderer renderer;
    if(!renderer.Load(game,error)) throw std::runtime_error(error);
    ProfileText nickname, player, phone;
    // Both names use all four kana allowed by the profile editor.
    Require(nickname.Assign("\x82\xd0\x82\xdc\x82\xed\x82\xe8") &&
            player.Assign("\x82\xb3\x82\xad\x82\xe7\x82\xb1") && phone.Assign("123"),"Diary profile");
    std::array<std::uint32_t,7> calendar{0,0,32,11,18,11,2026};
    Bytes ram(0x200000);
    constexpr std::size_t frame=512u*272*4;
    for(unsigned actor=0;actor<5;++actor) {
        RetailSaveProfile clean;
        clean.AdoptReplacing(AdoptProfile(actor,nickname,player,2,1980,2,29,1,phone,calendar));
        RoomNotebookDiary diary;
        if(!diary.Load(directory,error,actor)) throw std::runtime_error(error);
        Pages(diary,clean,actor,renderer,font);
        if(!actor) LetterCaption(game,clean,diary,renderer,font);

        // CB2A positions the current diary photograph independently of the archive.
        std::array<int,4> px{},py{};
        for(int layout=1;layout<=3;++layout) {
            unsigned found=0;
            const auto collect=[&](unsigned node,int x,int y) {
                if(node==78) { px[layout]=x; py[layout]=y; ++found; }
            };
            const std::vector<Cb2aClip> pose{{0,1},{1,layout},{2,layout},{3,1}};
            Require(diary.scene().Draw(0,pose,ram,0,{},collect) &&
                    diary.scene().Draw(1,pose,ram,0,{},collect) && found==1 &&
                    px[layout]>=-16 && px[layout]+126<=480 && py[layout]>=-32 && py[layout]+112<=272,
                    "Invalid CB2A placement for the selected illustration");
        }
        Bytes samples;
        std::array<unsigned,4> layouts{};
        samples.reserve(counts[actor]*110*80*4);
        std::fill(ram.begin(),ram.end(),std::uint8_t{0xa5});
        for(unsigned id=0;id<counts[actor];++id,next+=40) {
            const unsigned layout=rows[next+6]+256u*rows[next+7];
            Require(layout>=1 && layout<=3,"Invalid page layout");
            ++layouts[layout];
            diary.Restore(clean);
            Require(diary.RecordToday(id,"caption\nstory\nthird line\nfourth line",2026,11,20),"Cannot stage a diary illustration");
            diary.Open(0,2026,11,20,19);
            diary.Step(0);
            std::fill_n(ram.begin()+frame,frame,std::uint8_t{0xa5});
            Require(diary.page_has_content() && renderer.DrawDiary(diary,font,ram,frame),
                    "Could not render a selected diary photograph");
            if(layout==3) {
                // Node 94 at (42,198) carries the two lines returned by 14D2C.
                // Rebuild just the ink over the same photograph with empty headings.
                diary.Restore(clean);
                Require(diary.RecordToday(id,"\n\nthird line\nfourth line",2026,11,20),"Cannot stage a bare page");
                diary.Open(0,2026,11,20,19);
                diary.Step(0);
                Bytes expected(0x200000,0xa5);
                Require(renderer.DrawDiary(diary,font,expected,frame),"Bare page render failed");
                Require(ram!=expected,"Special diary photograph covered both caption lines");
                DrawUiText("caption",42,198,font,expected,frame,{253,253,253});
                DrawUiText("story",42,216,font,expected,frame,{253,253,253});
                Require(ram==expected,"Wrong special diary caption placement");
            }
            for(int y=32;y<112;++y) {
                const auto p=ram.begin()+frame+4*((py[layout]+y)*512+px[layout]+16);
                samples.insert(samples.end(),p,p+110*4);
            }
        }
        const auto unmodified=[](std::uint8_t v){return v==0xa5;};
        Require(std::all_of(ram.begin(),ram.begin()+frame,unmodified) &&
                std::all_of(ram.begin()+frame*2,ram.end(),unmodified),"Diary drew on another buffer");
        const auto hash=dokodemo::core::sha256_hex(samples.data(),samples.size());
        std::cout<<"Diary actor "<<actor<<" rows 28 pages 3 pictures "<<counts[actor]
                 <<" layouts "<<layouts[1]<<' '<<layouts[2]<<' '<<layouts[3]
                 <<" captions "<<layouts[3]<<" pixels "<<samples.size()/4<<" sha "<<hash<<'\n';
        Require(hash==reference[actor],"Wrong diary illustration or coordinates");
    }
    Require(next==rows.size(),"Diary image table did not end on the final photograph");
    return 0;
}
} // namespace diary_pages
