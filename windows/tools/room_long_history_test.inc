// Input limits, two NJ dictionaries and a native history round trip.
namespace long_history {
using namespace dokodemo::gameplay;
using Bytes=std::vector<std::uint8_t>;

Bytes ThroughUtility(const Bytes& data) {
    // A minimal 27-field graph isolates the space available to the native
    // history extension. No slot is opened or written by this test.
    RetailSaveProfile profile;
    profile.StampForSave({2026,1,1,12,0,0,0});
    KscSaveValue root{0x9000001bu,{},{{0x30000000u,{},{}}}};
    for(unsigned i=1;i<27;++i) root.children.push_back({0xb0000000u,{},{{}}});
    const auto request=BuildRetailUtilityRequest(profile,root,data);
    const auto restored=DecodeRetailUtilityRequest(request,RetailSaveProfile{});
    check(EncodeKscSaveGraph(restored.actor)==EncodeKscSaveGraph(root),"History touched the actor graph");
    check(restored.word_history==data,"History changed during utility round trip");
    return restored.word_history;
}

void Tap(RoomWordEntry& editor, unsigned key) {
    editor.Step(key);
    for(unsigned i=0;i<10;++i) editor.Step(0);
    check(editor.boundary_pc()==0,"Word editor reached a conversion boundary");
}

void Enter(RoomWordEntry& editor, unsigned count, const Text& reading) {
    editor.Open(0);
    Tap(editor,0);
    for(unsigned j=0;j<count;++j) {
        Tap(editor,0x2000);
        check(editor.picking(),"No kana group");
        Tap(editor,0x2000);
        check(!editor.picking() && editor.composition()==reading.substr(0,2*j+2),"Wrong kana");
    }
    check(editor.candidates_known() && editor.candidate_count(),"No candidates at the full reading");
    Tap(editor,0x1000);
    check(editor.choosing_candidate(),"Could not open conversion list");
}

void Select(const std::filesystem::path& directory,const char* path) {
    const auto font=dokodemo::load_test_font(path);
    TitleRenderer renderer;
    Text load_error;
    check(renderer.LoadSoftkey(directory,load_error),"Cannot load joined conversion UI");
    for(unsigned n:{6,7,8}) {
        Text reading,katakana;
        for(unsigned j=0;j<n;++j) { reading+=prefix; katakana+="\x83\x69"; }
        Text error;
        RoomWordEntry editor;
        check(editor.Load(directory,error),"Cannot load editor");
        Enter(editor,n,reading);
        const auto candidates=editor.candidate_texts();
        Tap(editor,0x4000);
        check(!editor.choosing_candidate() && editor.composition()==reading &&
              editor.SaveHistory().empty(),"Cancel must keep the reading and cold banks");
        constexpr unsigned up=0x10,right=0x20,left=0x80,triangle=0x1000,circle=0x2000,cross=0x4000,square=0x8000;
        constexpr unsigned select=1u<<4,warning=1u<<9;
        if(n==8) {
            Tap(editor,circle);
            editor.Step(circle);
            check(editor.picking() && editor.se_mask()==warning && editor.composition()==reading &&
                  editor.candidate_texts()==candidates && editor.SaveHistory().empty(),
                  "Ninth kana changed the pending conversion");
            Tap(editor,cross);
        }
        Tap(editor,0x1000);
        const auto selected=std::find(candidates.begin(),candidates.end(),katakana);
        check(selected!=candidates.end(),"Missing long katakana conversion");
        check(std::find(candidates.begin(),candidates.end(),reading)!=candidates.end(),
              "Missing long hiragana conversion");
        const auto index=static_cast<unsigned>(selected-candidates.begin());
        for(unsigned j=0;j<index;++j) Tap(editor,0x20);
        check(editor.choosing_candidate() && editor.candidate_index()==index,"Wrong conversion cursor");
        Tap(editor,0x2000);
        check(editor.written()==katakana && editor.reading()==reading && editor.composition().empty(),
              "Long candidate not committed");
        Tap(editor,0x8000);
        Tap(editor,0x8000);
        check(editor.phase()==RoomWordEntry::Phase::closed_word &&
              editor.written()==katakana && editor.reading()==reading,"Long word did not close");
        const auto history=editor.SaveHistory();
        RoomWordEntry resumed;
        check(!history.empty() && resumed.Load(directory,error) &&
              resumed.RestoreHistory(ThroughUtility(history)) && resumed.SaveHistory()==history,
              "Missing long word after resume");
        Enter(resumed,n,reading);
        check(resumed.candidate_texts().front()==katakana,"Lost the latest conversion");
        if(n<8) {
            Tap(resumed,circle);
            const auto draw=[&] {
                Bytes frame(512*272*4);
                check(resumed.Draw(renderer,frame,0,&font),"Joined conversion drawing failed");
                return frame;
            };
            const auto before=draw();
            const auto prior=resumed.SaveHistory();
            for(unsigned k:{right,right,right,up,circle,circle,circle,right,circle,triangle}) Tap(resumed,k);
            check(resumed.choosing_candidate() && resumed.candidate_texts()==std::vector<Text>{"AB"},
                  "Missing AB after the committed kana");
            Tap(resumed,cross);
            check(!resumed.choosing_candidate() && resumed.composition()=="AB" && resumed.written()==katakana &&
                  resumed.reading()==reading && resumed.SaveHistory()==prior,"Cross changed a pending join");
            Tap(resumed,triangle);
            // Tap alone advances input without rendering the scrolled field.
            for(unsigned i=0;i<10;++i) {
                resumed.Step(0,&font);
                draw();
            }
            resumed.Step(circle,&font);
            const auto accepted=draw();
            // 20A20 learns the full selection before 20910 clips the joined spelling.
            const auto learned=resumed.SaveHistory();
            const auto spelling=katakana+(n==6?"AB":"A");
            check(resumed.se_mask()==(select|(n==7?warning:0u)) && resumed.written()==spelling &&
                  resumed.reading()==reading+"AB" && resumed.composition().empty() &&
                  !resumed.choosing_candidate() && !resumed.candidate_count() && learned!=prior,
                  "Wrong fit, reading or history for a joined conversion");
            // Compare the unchanged prefix at its original position on the
            // very first frame. The eighth cell holds B on fit or A on overflow.
            const auto brown=[](const Bytes& frame,unsigned x,unsigned y) {
                const auto p=4*((97+y)*512+28+x);
                return frame[p]==85 && frame[p+1]==47 && frame[p+2]==13;
            };
            unsigned last_ink=0;
            for(unsigned y=0;y<16;++y) {
                for(unsigned x=0;x<16*n;++x)
                    check(brown(before,x,y)==brown(accepted,x,y),"Joined spelling shifted its prefix");
                for(unsigned x=112;x<128;++x) last_ink+=brown(accepted,x,y);
            }
            check(last_ink>0,"Last accepted letter missing from cell eight");
            resumed.Step(0);
            resumed.Step(circle);
            check(resumed.se_mask()==warning && !resumed.picking() && resumed.written()==spelling &&
                  resumed.reading()==reading+"AB" && resumed.SaveHistory()==learned,
                  "A full spelling accepted another key or lost text");
            for(unsigned k:{0u,square,left,left,circle}) Tap(resumed,k);
            check(resumed.phase()==RoomWordEntry::Phase::closed_empty && resumed.SaveHistory()==learned,
                  "Lesson cancel reverted the earlier candidate selection");
            resumed.Open(0);
            for(unsigned k:{0u,right,right,right,up,circle,circle,triangle}) Tap(resumed,k);
            check(resumed.candidate_texts()==std::vector<Text>{"AB","A"},"Learned a clipped spelling");
        } else {
            const auto choices=resumed.candidate_texts();
            for(unsigned k:{cross,right,right,right,0x40u,0x40u}) Tap(resumed,k);
            check(resumed.page()==1 && resumed.row()==3 && resumed.column()==1,
                  "Did not reach the alphabet space key");
            resumed.Step(circle);
            check(resumed.se_mask()==warning && !resumed.picking() && resumed.written().empty() &&
                  resumed.reading().empty() && resumed.composition()==reading &&
                  resumed.candidate_texts()==choices && resumed.SaveHistory()==history,
                  "Space committed a full pending conversion");
            Tap(resumed,0);
            Tap(resumed,triangle);
            check(resumed.choosing_candidate() && resumed.candidate_texts()==choices,
                  "Rejected space lost the conversion choices");
            Tap(resumed,cross); // Close the list.
            Tap(resumed,cross); // Make room for one character.
            resumed.Step(circle);
            const auto spaced=reading.substr(0,reading.size()-prefix.size())+" ";
            check(resumed.se_mask()==select && resumed.composition().empty() &&
                  resumed.written()==spaced && resumed.reading()==spaced && resumed.SaveHistory()==history,
                  "Space failed to commit the eighth character after deletion");
        }
        std::cout<<"Input units "<<n<<" bytes "<<reading.size()+katakana.size()
                 <<" cancel 1 commit 1 restore 1\n";
    }
}

void Predictions(const std::filesystem::path& directory) {
    // All indexed source rows in lookup order, including the split entry.
    // The digest comes from walking the source ring byte by byte.
    const auto assets=directory.parent_path()/"post-profile";
    Bytes buffer(29855);
    std::ifstream input(assets/"room-word-lexicon.bin",std::ios::binary);
    input.seekg(-static_cast<std::streamoff>(buffer.size()),std::ios::end);
    check(input.read(reinterpret_cast<char*>(buffer.data()),buffer.size()) &&
          dokodemo::core::sha256_hex(buffer.data(),buffer.size())==
              "c05fa6d252abbafbfcce66325d074494c1caa6e52f5035080c9d6f4b45aeec2d",
          "Shipped prediction records changed");
    std::size_t at=0;
    auto word=[&]() {
        const auto value=buffer.at(at)+256u*buffer.at(at+1);
        at+=2;
        return value;
    };
    auto text=[&](unsigned length) {
        check(length>0 && at+length<=buffer.size(),"Bad prediction extent");
        std::string value(reinterpret_cast<const char*>(buffer.data()+at),length);
        at+=length;
        return value;
    };
    std::vector<RoomNjCandidate> records;
    std::set<Text> readings;
    Text split;
    while(at<buffer.size()) {
        const unsigned left=word(),right=word(),nr=word(),nw=word();
        records.push_back({text(nr),text(nw),left,right});
        readings.insert(records.back().reading);
        if(nr+nw>27) {
            check(split.empty() && nr==14 && nw==14,"Unexpected continuation");
            split=records.back().reading;
        }
    }
    check(records.size()==1530 && readings.size()==1414 && !split.empty(),"Incomplete source ring");
    Text error;
    RoomWordConversion live;
    check(live.Load(assets,error),"No conversion engine");
    unsigned matches=0,prolonged=0;
    for(const auto& query:readings) {
        const auto offered=live.Lookup(query);
        if(query.find("\x81\x5b")!=Text::npos) {
            ++prolonged;
            check(offered && !offered->empty(),"No candidates for a prolonged vowel");
        }
        check(offered && !offered->empty(),"No candidates for an indexed reading");
        std::set<Text> seen;
        for(const auto& record:records) {
            if(record.reading.compare(0,query.size(),query) || !seen.insert(record.written).second) continue;
            const auto& item=offered->at(seen.size()-1);
            check(item.written==record.written && item.reading==record.reading &&
                  item.left_pos==record.left_pos && item.right_pos==record.right_pos,
                  "Prefix order, spelling or class changed");
            ++matches;
            if(seen.size()==9) break;
        }
    }
    check(matches==2055 && prolonged==46,"Incomplete predictive prefix sweep");
    Text composition=split.substr(0,4),written,reading;
    const auto list=live.Lookup(composition);
    check(list && !list->empty() && list->front().reading==split,"Missing split prediction");
    const auto fit=live.CommitCandidate(list->front(),written,reading,composition,8);
    check(fit && *fit && written==list->front().written && reading==split && composition.empty(),
          "Could not commit the split prediction from a two-kana prefix");
    RoomWordConversion resumed;
    check(resumed.Load(assets,error) && resumed.RestoreHistory(ThroughUtility(live.SaveHistory())),
          "Could not reload the split prediction");
    const auto warm=resumed.Lookup(split);
    check(warm && !warm->empty() && warm->front().written==written && warm->front().reading==split,
          "Split prediction changed after reload");
    std::cout<<"Prediction records "<<records.size()<<" readings "<<readings.size()<<" rows "<<matches
             <<" prolonged "<<prolonged<<" continuation 1\n";
}

void KeyboardPrediction(const std::filesystem::path& directory,const char* path) {
    const auto font=dokodemo::load_test_font(path);
    TitleRenderer renderer;
    Text error;
    RoomWordEntry editor;
    check(editor.Load(directory,error) && renderer.LoadSoftkey(directory,error),"Cannot load converter UI");
    const auto draw=[&] {
        Bytes frame(512*272*4);
        check(editor.Draw(renderer,frame,0,&font),"Prediction screen failed");
        return frame;
    };
    editor.Open(0);
    Tap(editor,0);
    constexpr unsigned up=0x10,right=0x20,left=0x80,circle=0x2000,triangle=0x1000;
    for(unsigned key:{left,up,circle,right,circle,right,up,up,circle,right,right,circle}) Tap(editor,key);
    check(editor.composition()=="\x82\xa2\x82\xf1","Wrong two-kana prefix");
    const auto preview=draw();
    Tap(editor,triangle);
    check(editor.choosing_candidate() && editor.candidate_count()>1,"Cannot open predictions");
    const auto panel=draw();
    const auto word=editor.candidate_texts().front();
    Tap(editor,circle);
    const auto committed=draw();
    // Same glyphs in the proportional suggestion row and the fixed-width
    // input field. Count only the fully covered foreground, excluding the
    // neighbouring suggestion and the box edges.
    const auto ink=[](const Bytes& image,unsigned x,unsigned y,const std::array<unsigned,3>& color) {
        unsigned count=0;
        for(unsigned j=0;j<16;++j)
            for(unsigned i=0;i<112;++i) {
                const auto p=4*((y+j)*512+x+i);
                count+=image[p]==color[0] && image[p+1]==color[1] && image[p+2]==color[2];
            }
        return count;
    };
    const auto selected=ink(panel,60,12,{227,99,79});
    const auto accepted=ink(committed,28,97,{85,47,13});
    check(selected==212 && selected==accepted,"Incomplete word in prediction or input field");
    check(word.size()==14 && editor.written()==word && editor.reading().size()==14 &&
          editor.reading()==RoomWordConversion::Reading(word) &&
          editor.reading().substr(6,2)=="\x81\x5b","The keyboard lost part of the predicted word");
    check(preview!=panel && panel!=committed && preview!=committed,"Missing prediction screen change");
    Tap(editor,0x8000);
    Tap(editor,0x8000);
    check(editor.phase()==RoomWordEntry::Phase::closed_word && editor.written()==word,
          "The completed prediction was not returned to the caller");
    std::cout<<"Input preview 2 expanded 7 committed 7 frames 3 ink "<<selected<<" "<<accepted<<"\n";
}

unsigned Ink(const Bytes& image,unsigned x0,unsigned r,unsigned g,unsigned b) {
    unsigned count=0;
    for(unsigned y=12;y<28;++y)
        for(unsigned x=x0;x<x0+32;++x) {
            const auto p=(y*512+x)*4;
            count+=image[p]==r && image[p+1]==g && image[p+2]==b;
        }
    return count;
}

void Alphabet(const std::filesystem::path& directory,const char* path) {
    const auto font=dokodemo::load_test_font(path);
    TitleRenderer renderer;
    Text error;
    RoomWordEntry editor;
    check(editor.Load(directory,error) && renderer.LoadSoftkey(directory,error),"Cannot load ABC keyboard");
    const auto draw=[&] {
        Bytes frame(512*272*4);
        check(editor.Draw(renderer,frame,0,&font),"Alphabet prediction rendering failed");
        return frame;
    };
    constexpr unsigned up=0x10,right=0x20,circle=0x2000,triangle=0x1000;
    const auto start=[&] {
        editor.Open(0);
        Tap(editor,0);
        for(unsigned key:{right,right,right,up,circle,circle}) Tap(editor,key);
        check(editor.composition()=="A","Expected A on the uppercase page");
    };
    start();
    for(unsigned key:{circle,right,circle}) Tap(editor,key);
    check(editor.composition()=="AB","Missing second uppercase letter");
    const auto preview=draw();
    editor.Step(triangle);
    for(unsigned n=0;n<10;++n) editor.Step(0);
    const auto panel=draw();
    check(editor.choosing_candidate() && editor.candidate_texts()==std::vector<Text>{"AB"} &&
          editor.boundary_pc()==0 && panel!=preview,"Triangle stopped at the ABC lookup");
    check(Ink(preview,60,101,77,55)==98 && Ink(panel,60,227,99,79)==98,"Missing prediction glyphs");
    Tap(editor,0x4000);
    check(editor.composition()=="AB" && !editor.choosing_candidate() && editor.SaveHistory().empty(),
          "Cancel consumed the letters");
    Tap(editor,triangle);
    Tap(editor,circle);
    check(editor.written()=="AB" && editor.reading()=="AB","Accepted alphabet selection changed");
    Tap(editor,0x8000);
    Tap(editor,0x8000);
    check(editor.phase()==RoomWordEntry::Phase::closed_word,"Could not finish the ABC word");
    check(editor.RestoreHistory(ThroughUtility(editor.SaveHistory())),"Could not reload ABC history");
    start();
    Tap(editor,triangle);
    check(editor.candidate_texts()==std::vector<Text>{"AB","A"},"ABC prefix did not predict the learned entry");
    Tap(editor,circle);
    check(editor.written()=="AB" && editor.reading()=="AB","Lost a warm ABC selection");
    std::cout<<"Input ABC 2 cancel 1 committed 1 prefix 1 restored 1 ink 98 98\n";
}
void MixedInput(const std::filesystem::path& directory,const char* path) {
    const auto font=dokodemo::load_test_font(path);
    TitleRenderer renderer;
    Text error;
    RoomWordEntry editor;
    check(editor.Load(directory,error) && renderer.LoadSoftkey(directory,error),"Cannot load both keyboards");
    const auto draw=[&] {
        Bytes frame(512*272*4);
        check(editor.Draw(renderer,frame,0,&font),"Mixed keyboard drawing failed");
        return frame;
    };
    constexpr unsigned up=0x10,right=0x20,circle=0x2000,triangle=0x1000;
    // Erase after each choice so the frames differ only in the key labels.
    {
        constexpr unsigned down=0x40,cross=0x4000;
        editor.Open(0);
        Tap(editor,0);
        const auto hiragana=draw();
        for(unsigned key:{circle,down,circle}) Tap(editor,key);
        check(editor.composition()=="\x83\x69","Expected katakana on the second row");
        Tap(editor,cross);
        const auto katakana=draw();
        check(katakana!=hiragana,"Kana board did not switch to katakana");

        for(unsigned key:{right,right,right,up}) Tap(editor,key);
        const auto alphabet=draw();
        Tap(editor,circle);
        Tap(editor,circle);
        check(editor.composition()=="A","Katakana changed the alphabet picker");
        Tap(editor,cross);
        check(draw()==alphabet,"Katakana changed the uppercase board labels");

        for(unsigned key:{down,right,right,right}) Tap(editor,key);
        check(draw()==katakana,"Uppercase changed the katakana board labels");
        Tap(editor,circle);
        Tap(editor,circle);
        check(editor.composition()=="\x83\x69","Uppercase changed the kana picker");
        std::cout<<"Visible focus keyboard boards 2 bytes "<<editor.composition().size()<<std::endl;
    }
    const Text reading=prefix+"A",word="\x96\xbc" "A";
    editor.Open(0);
    Tap(editor,0);
    for(unsigned key:{circle,circle,right,right,right,up,circle,circle}) Tap(editor,key);
    check(editor.composition()==reading,"Lost kana while entering a letter");
    const auto preview=draw();
    editor.Step(triangle);
    for(unsigned i=0;i<10;++i) editor.Step(0);
    const auto panel=draw();
    check(Ink(preview,60,101,77,55)==107 && Ink(preview,96,101,77,55)==103 &&
          Ink(panel,60,227,99,79)==107 && Ink(panel,96,85,47,13)==103,"Missing mixed suggestions");
    check(editor.choosing_candidate() && editor.candidate_texts()==std::vector<Text>{word,reading} &&
          editor.boundary_pc()==0 && panel!=preview,"Triangle stopped on a mixed reading");
    Tap(editor,0x4000);
    check(!editor.choosing_candidate() && editor.composition()==reading && editor.SaveHistory().empty(),
          "Cancel consumed the mixed word");
    Tap(editor,triangle);
    Tap(editor,circle);
    check(editor.written()==word && editor.reading()==reading,"Lost mixed word");
    Tap(editor,0x8000);
    Tap(editor,0x8000);
    check(editor.phase()==RoomWordEntry::Phase::closed_word,"Could not finish the mixed word");
    check(editor.RestoreHistory(ThroughUtility(editor.SaveHistory())),"Could not reload mixed history");
    Enter(editor,1,prefix);
    check(editor.candidate_count() && editor.candidate_texts()[0]==word,"Mixed prediction missing");
    Tap(editor,circle);
    check(editor.written()==word && editor.reading()==reading,"Wrong mixed prediction after load");
    std::cout<<"Input mixed 2 options 2 cancel 1 committed 1 prefix 1 restored 1 ink 107 103\n";
}
void MixedHistory(const std::filesystem::path& directory) {
    Text error;
    RoomWordEntry editor;
    check(editor.Load(directory,error),"Cannot load mixed history keyboard");
    constexpr unsigned up=0x10,right=0x20,down=0x40,left=0x80,triangle=0x1000,circle=0x2000,square=0x8000;
    // Hiragana na, katakana fu and da, then lowercase a on the second page.
    const Text common=prefix+"\x83\x74",typed=common+"\x83\x5f",mapped=common+"\x82\xbe";
    const Text spelling="\x96\xbc\x83\x74\x83\x5f" "a";
    editor.Open(0);
    for(unsigned key:{0u,circle,circle,right,circle,down,down,down,right,right,circle,
                      left,left,circle,down,circle,right,right,right,right,up,circle,down,circle,triangle})
        Tap(editor,key);
    check(editor.composition()==typed+"a" && editor.choosing_candidate() && editor.candidate_count() &&
          editor.candidate_texts().front()==spelling,"Wrong mixed selection");
    Tap(editor,circle);
    // 20D3C maps da and uppercases a. Fu lies outside its first 0x2f codes.
    check(editor.written()==spelling && editor.reading()==mapped+"A","Changed pre-registration reading");
    Tap(editor,square);
    Tap(editor,square);
    // 20268 applies GAME39 after registration. Its wider range also maps fu.
    check(editor.phase()==RoomWordEntry::Phase::closed_word &&
          editor.reading()==prefix+"\x82\xd3\x82\xbe" "A","Wrong lesson reading after DONE");

    RoomWordConversion restored;
    check(restored.Load(directory.parent_path()/"post-profile",error) &&
          restored.RestoreHistory(ThroughUtility(editor.SaveHistory())),"Lost mixed history");
    const auto predict=[&](const Text& query,const Text& expected) {
        const auto rows=restored.Lookup(query);
        check(rows && !rows->empty() && rows->front().written==spelling &&
              rows->front().reading==expected,"Lost a mixed prediction key");
        check(std::count_if(rows->begin(),rows->end(),[&](const auto& row) {
            return row.written==spelling;
        })==1,"Duplicate spelling for a shared prefix");
    };
    predict(typed,typed+"a");    // 20A20 learned the unmodified candidate.
    predict(mapped,mapped+"A"); // 20260 registered the editor reading.
    predict(common,mapped+"A"); // Recency breaks the tie before deduplication.
}

void FullPage(const std::filesystem::path& directory,const char* path) {
    const auto font=dokodemo::load_test_font(path);
    TitleRenderer renderer;
    Text error;
    RoomWordEntry editor;
    check(editor.Load(directory,error) && renderer.LoadSoftkey(directory,error),"Cannot load kana keyboard");
    const auto draw=[&] {
        Bytes frame(512*272*4);
        check(editor.Draw(renderer,frame,0,&font),"Long conversion list drawing failed");
        return frame;
    };
    constexpr unsigned up=0x10,right=0x20,circle=0x2000,triangle=0x1000;
    const Text reading="\x82\xa9",word="\xe2\x97";
    const auto start=[&] {
        editor.Open(0);
        Tap(editor,0);
        for(unsigned key:{up,circle,circle}) Tap(editor,key);
        check(editor.composition()==reading,"Expected kana on the top middle key");
        Tap(editor,triangle);
    };
    start();
    check(editor.choosing_candidate() && editor.candidate_count()==100,"Incomplete kana list");
    check(editor.candidate_texts()[63]=="\x8c\x55" && editor.candidate_texts()[99]==word,
          "The last kana page changed");
    const auto first=draw();
    for(unsigned i=1;i<=99;++i) {
        Tap(editor,right);
        check(editor.candidate_index()==i,"Could not reach the last kana candidate");
    }
    const auto last=draw();
    check(first!=last,"Kana list did not advance to its last page");
    Tap(editor,right);
    check(editor.candidate_index()==99,"Cursor exceeded the last kana candidate");
    Tap(editor,circle);
    check(editor.written()==word && editor.reading()==reading,"Wrong last kana candidate");
    Tap(editor,0x8000);
    Tap(editor,0x8000);
    check(editor.phase()==RoomWordEntry::Phase::closed_word,"Did not finish a late selection");
    check(editor.RestoreHistory(ThroughUtility(editor.SaveHistory())),"Could not reload kana history");
    start();
    check(editor.candidate_count()==100 && editor.candidate_texts()[0]==word,"Lost last kana selection");
    const auto history=editor.SaveHistory();
    const auto warm=editor.candidate_texts();
    for(bool timeout:{false,true}) {
        using Phase=RoomWordEntry::Phase;
        Tap(editor,right);
        check(editor.candidate_index()==1,"Cannot leave the learned spelling");
        if(timeout) {
            for(unsigned i=0;i<9000 && editor.phase()==Phase::editing;++i) editor.Step(0);
        } else {
            Tap(editor,0x4000);
            check(!editor.choosing_candidate() && editor.composition()==reading &&
                  editor.candidate_texts()==warm,"Cross discarded the draft with the list");
            for(unsigned key:{0x8000u,0x80u,0x80u}) Tap(editor,key);
            editor.Step(circle);
        }
        for(unsigned i=0;i<9;++i) {
            check(editor.phase()==Phase::closing && editor.composition()==reading,"Draft left the closing clip early");
            editor.Step(0);
        }
        check(editor.phase()==(timeout?Phase::timed_out:Phase::closed_empty) &&
              !editor.choosing_candidate() && !editor.picking() && !editor.candidate_count() &&
              editor.composition().empty() && editor.SaveHistory()==history,
              "Dismissed conversion kept a draft or changed learned history");
        start();
        check(editor.choosing_candidate() && !editor.candidate_index() && editor.candidate_texts()==warm,
              "Reopened list inherited a cursor or lost learned order");
    }
    Tap(editor,circle);
    check(editor.written()==word && editor.reading()==reading,"Wrong learned kana candidate");
    std::cout<<"Input kana 100 moves 99 limit 1 committed 1 restored 1 first 1\n";
}
void RegisterSpelling(const std::filesystem::path& directory) {
    Text reading,written;
    for(unsigned i=0;i<8;i++) { reading+=prefix; written+="\x96\xbc"; }
    Text error;
    RoomWordConversion live,restored;
    check(live.Load(directory.parent_path()/"post-profile",error),"Cannot load registration banks");
    const auto source=reading;
    check(live.FinishWord(written,reading) && reading==source,"Registration failed for the full input");
    const auto snapshot=live.SaveHistory();
    check(!snapshot.empty() && live.FinishWord(written,reading) && live.SaveHistory()==snapshot,
          "Registered the same long word twice");
    check(restored.Load(directory.parent_path()/"post-profile",error) &&
          restored.RestoreHistory(ThroughUtility(snapshot)),"Could not restore a new spelling");
    const auto choices=restored.Lookup(reading);
    check(choices && !choices->empty() && choices->front().written==written &&
          choices->front().left_pos==198 && choices->front().right_pos==101,
          "New spelling was not predicted after loading");
    std::cout<<"Input spelling "<<written.size()<<" reading "<<reading.size()<<" user 1 duplicate 0\n";
}

Text Key(unsigned i) { return std::to_string(1000+i); }

void Saturate() {
    RoomWordHistory bank;
    for(unsigned i=0;i<100;++i) {
        const auto key=Key(i)+Text(36,'R');
        check(bank.Register(key,Text(40,'A')),"Missing 85-byte user dictionary row");
        check(!bank.Register(key,Text(40,'A')),"Duplicate was registered");
    }
    check(!bank.Register("new","a"),"Full user dictionary accepted another row");
    for(unsigned i=0;i<961;++i)
        check(bank.Learn({Key(i),Text(23,'X'),198,101}),"Short learning row failed");
    const auto full=bank.Save();
    check(full.size()==4+100*86+961*33,"Incorrect capacity at one slot per learned row");
    RoomWordHistory again;
    check(again.Restore(ThroughUtility(full)) && again.Save()==full,"Cannot restore both full banks");
    const auto user_key=Key(0)+Text(36,'R');
    const auto older=again.Compose(user_key,{},{});
    check(older.size()==1 && older[0].written==Text(40,'A'),"Registration lost when learned row retired");
    unsigned first=0;
    for(const auto& [bytes,slots]:std::array<std::pair<unsigned,unsigned>,6>{{
            {27,1},{28,2},{58,2},{59,3},{80,3},{32,2}}}) {
        const auto count=std::min(bytes/2,40u);
        check(again.Learn({Text(count,'R'),Text(bytes-count,'W'),198,101}),"Continuation rejected");
        const auto before=first;
        first+=slots;
        for(unsigned j=before;j<first;++j)
            check(again.Compose(Key(j),{},{}).empty(),"Partial eviction at the slot limit");
        check(again.Compose(Key(first),{},{}).size()==1,"Evicted an extra learning record");
        const auto saved=again.Save();
        RoomWordHistory restored;
        check(restored.Restore(saved) && restored.Save()==saved,"Multi-slot history would not reload");
        again=std::move(restored);
        std::cout<<"Learn bytes "<<bytes<<" slots "<<slots<<" retired "<<first<<"\n";
    }
    const auto good=again.Save();
    auto invalid=full;
    // A longer valid field would require another learning slot.
    invalid[7]=24;
    invalid.insert(invalid.begin()+8+27,'X');
    check(!again.Restore(invalid) && again.Save()==good,"Excess slot usage was accepted");
    check(!again.Learn({Text(41,'R'),"W",198,101}) &&
          !again.Learn({"R",Text(41,'W'),198,101}) && again.Save()==good,"Exceeded the 40-byte field");
    auto truncated=good;
    truncated.pop_back();
    check(!again.Restore(truncated) && again.Save()==good,"Truncated history changed the live banks");
    check(again.Restore({}) && again.Save().empty(),"Cannot clear both dictionaries");
    std::cout<<"Capacity learned 961 user 100 bytes "<<full.size()<<" limits 40 40\n";
}

int Run(const std::filesystem::path& directory,const char* font) {
    Alphabet(directory,font);
    MixedInput(directory,font);
    MixedHistory(directory);
    FullPage(directory,font);
    KeyboardPrediction(directory,font);
    Select(directory,font);
    RegisterSpelling(directory);
    Predictions(directory);
    Saturate();
    return 0;
}
} // namespace long_history
