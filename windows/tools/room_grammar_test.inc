// Read the packed entries separately from the native converter so that a
// lost stem or a change to the set of tested readings fails the test.
namespace grammar_test {
struct Entry {
    unsigned left,right,grade;
    Text reading,written;
};
struct Lexicon {
    unsigned incoming=0,outgoing=0;
    std::vector<unsigned char> matrix;
    std::vector<Entry> rows;

    explicit Lexicon(const std::filesystem::path& directory) {
        std::ifstream input(directory/"room-word-lexicon.bin",std::ios::binary);
        const auto word=[&] {
            const int a=input.get(),b=input.get();
            check(a>=0 && b>=0,"Truncated grammar header");
            return unsigned(a+256*b);
        };
        const auto field=[&](unsigned n) {
            check(n && n<=40,"Invalid grammar field length");
            Text value(n,0);
            check(bool(input.read(value.data(),n)),"Truncated grammar field");
            return value;
        };
        check(field(4)=="NJL1","Unknown grammar projection");
        incoming=word();
        outgoing=word();
        check(incoming==251 && outgoing==294 && word()==1 && word()==2 && word()==185 && word()==31,
              "Grammar dimensions or initial classes changed");
        const auto low=word(),high=word();
        check(low+(high<<16)==57718 && word()==1530 && word()==0,"Grammar count changed");
        matrix.resize(((incoming+7)/8)*outgoing);
        check(bool(input.read(reinterpret_cast<char*>(matrix.data()),matrix.size())),"Truncated grammar matrix");
        for(unsigned i=0;i<57718;++i) {
            const auto grade=word(),left=word(),right=word(),nr=word(),nw=word();
            check(left && left<=incoming && right && right<=outgoing && grade<=63 && nr<=16,
                  "Entry outside grammar bounds");
            rows.push_back({left,right,grade,field(nr),field(nw)});
        }
    }
};

int Stems(const std::filesystem::path& directory) {
    const Lexicon lexicon(directory);
    std::set<Text> keys;
    for(const auto& item:lexicon.rows)
        if((item.left==190 || item.left==186 || item.left==198) && item.reading.size()>=6)
            keys.insert(item.reading);
    check(keys.size()==29177,"Unexpected long stem readings");
    RoomWordConversion cold;
    Text error;
    if(!cold.Load(directory,error)) throw std::runtime_error(error);
    // Cold 98B8C results ordered by the raw CP932 key. Lists hashes the
    // count, reading, spelling and both classes in candidate order.
    Lists lists;
    for(const auto& key:keys) lists.read(cold,key);
    lists.verify("Long stems","22c4c06be661ad29f720eb1c56b2d5d1d407817559d304b3f2961ff35bf88a9a");
    return 0;
}

// Use the shortest CP932 witness for every reachable grammar boundary.
// Refresh the candidates from the retail banks on every run. Only the
// digest of ordered lookup results is kept in the source tree.
using Pair=std::pair<unsigned,unsigned>;
using Words=std::map<unsigned,Text>;

bool Shorter(const Text& a,const Text& b) {
    return a.size()!=b.size() ? a.size()<b.size() : a<b;
}
bool Offer(Words& words,unsigned pos,const Text& text) {
    const auto it=words.find(pos);
    if(it!=words.end() && !Shorter(text,it->second)) return false;
    words[pos]=text;
    return true;
}
bool Phonetic(const Text& text) {
    if(text.size()%2) return false;
    for(std::size_t i=0;i<text.size();i+=2) {
        const auto key=256u*static_cast<unsigned char>(text[i])+static_cast<unsigned char>(text[i+1]);
        if(key!=0x815b && (key<0x829f || key>0x82f1 || key==0x82ee || key==0x82ef)) return false;
    }
    return true;
}

int Connections(const std::filesystem::path& directory) {
    const Lexicon lexicon(directory);
    const auto linked=[&](unsigned next,unsigned previous) {
        const unsigned bit=next-1;
        const unsigned stride=(lexicon.incoming+7)/8;
        return bool(lexicon.matrix.at((previous-1)*stride+bit/8)&(128u>>(bit%8)));
    };
    Words bases,completion;
    std::map<Pair,Text> representatives;
    std::vector<const Entry*> endings;
    for(const auto& item:lexicon.rows) {
        if(item.left==190) Offer(bases,item.right,item.reading);
        if(item.left==190 || item.left==186 || item.left==198 || !Phonetic(item.reading)) continue;
        endings.push_back(&item);
        auto& current=representatives[{item.left,item.right}];
        if(current.empty() || Shorter(item.reading,current)) current=item.reading;
    }
    check(bases.size()==132 && representatives.size()==523 && endings.size()==627,
          "Unexpected stem or phonetic suffix inventory");
    // Literal stems have outgoing class 31. The shortest legal continuation
    // of an already terminal class is empty. Limit the search to eight keys.
    auto prefixes=bases;
    Offer(prefixes,31,"\x82\x9f");
    for(unsigned prev=1;prev<=lexicon.outgoing;++prev)
        if(linked(2,prev)) completion.emplace(prev,Text());
    for(unsigned depth=0;depth<8;++depth) {
        bool changed=false;
        for(const auto& [classes,reading]:representatives) {
            const auto [left,right]=classes;
            for(const auto& [pos,stem]:prefixes)
                if(linked(left,pos) && stem.size()+reading.size()<=16)
                    changed|=Offer(prefixes,right,stem+reading);
            const auto tail=completion.find(right);
            if(tail==completion.end() || reading.size()+tail->second.size()>=16) continue;
            const auto text=reading+tail->second;
            for(unsigned pos=1;pos<=lexicon.outgoing;++pos)
                if(linked(left,pos)) changed|=Offer(completion,pos,text);
        }
        if(!changed) break;
    }
    std::set<Text> keys,partial,complete,refused;
    std::set<Pair> connected,admitted;
    for(const auto* item:endings) {
        const auto& suffix=item->reading;
        keys.insert(suffix);
        for(const auto& [pos,stem]:prefixes) {
            if(!linked(item->left,pos) || stem.size()+suffix.size()>16) continue;
            const auto joined=stem+suffix;
            partial.insert(joined);
            const auto tail=completion.find(item->right);
            if(tail==completion.end() || joined.size()+tail->second.size()>16) continue;
            complete.insert(joined+tail->second);
            connected.emplace(pos,item->left);
            admitted.emplace(item->left,item->right);
        }
        // A disallowed join may still have another legal segmentation.
        Text rejected;
        for(const auto& [pos,stem]:bases) {
            if(!linked(2,pos) || linked(item->left,pos) || stem.size()+suffix.size()>16 ||
               stem.compare(0,2,"\x81\x5b")==0) continue;
            if(rejected.empty() || Shorter(stem+suffix,rejected)) rejected=stem+suffix;
        }
        if(!rejected.empty()) refused.insert(rejected);
    }
    check(prefixes.size()==278 && completion.size()==292 && connected.size()==6326 &&
          admitted.size()==506,"Grammar reachability changed");
    keys.insert(partial.begin(),partial.end());
    keys.insert(complete.begin(),complete.end());
    keys.insert(refused.begin(),refused.end());
    check(complete.size()==11725 && partial.size()==11662 && refused.size()==410 &&
          keys.size()==13399,"Unexpected connection witnesses");
    RoomWordConversion cold;
    Text error;
    if(!cold.Load(directory,error)) throw std::runtime_error(error);
    // Find an offered prediction whose class cannot start a phrase.
    // Its user registration can start one and promote the same spelling.
    unsigned promotions=0;
    for(unsigned trail=0x9f;trail<=0xf1;++trail) {
        const Text stem{'\x82',static_cast<char>(trail)};
        if(stem==prefix || !Phonetic(stem)) continue;
        const auto heads=cold.Lookup(stem);
        check(bool(heads),"Missing one-kana search");
        for(const auto& head:*heads) {
            if(head.reading!=stem || head.left_pos==186 || linked(head.left_pos,1)) continue;
            auto live=cold;
            Text written,reading,input=stem;
            check(live.CommitCandidate(head,written,reading,input,8)==true && reading==stem,
                  "Cannot select a prediction with a restricted initial class");
            const auto saved=live.SaveHistory();
            auto registered=live;
            check(registered.FinishWord(written,reading),"Cannot finish the predicted spelling");
            for(const auto* tail:endings) {
                if(tail->reading.size()!=2 || tail->reading[0]!='\x82' || tail->grade ||
                   tail->reading!=tail->written || !linked(2,tail->right) ||
                   !linked(tail->left,head.right_pos) || !linked(tail->left,101)) continue;
                const auto key=stem+tail->reading, spelling=written+tail->reading;
                const auto plain=cold.Lookup(key), chosen=registered.Lookup(key);
                if(!plain || plain->empty() || plain->front().written==spelling ||
                   !chosen || chosen->empty() || chosen->front().written!=spelling ||
                   chosen->front().left_pos!=198) continue;
                auto verify=[&] {
                    const auto rows=live.Lookup(key);
                    check(rows && std::equal(rows->begin(),rows->end(),plain->begin(),plain->end(),
                        [](const auto& a,const auto& b) {
                            return a.written==b.written && a.reading==b.reading &&
                                   a.left_pos==b.left_pos && a.right_pos==b.right_pos;
                        }),"An invalid initial class changed the two-kana order or grammar");
                };
                verify();
                check(live.RestoreHistory({}) && live.RestoreHistory(saved),"Cannot restore the prediction");
                verify();
                ++promotions;
            }
        }
    }
    check(promotions>0,"Missing registration that legally promotes the joined spelling");
    std::cout<<"Grammar boundaries "<<connected.size()<<" admitted "<<admitted.size()
             <<" complete "<<complete.size()<<" partial "<<partial.size()<<" negative "<<refused.size()<<'\n';
    Lists lists;
    for(const auto& key:keys) lists.read(cold,key);
    lists.verify("Connections","cb84fe6dfee9e2de54bfb0ba7a9226d7fd831b2f2dc1b3c0cf0b061c3776c23f");
    // Include every terminal alternative for a graded key, even grade zero.
    // The connection matrix must give one class per compatible predecessor.
    std::map<Text,std::map<unsigned,unsigned>> graded;
    for(const auto* row:endings)
        if(row->grade && row->reading.size()==2 && row->reading[0]=='\x82' && linked(2,row->right))
            graded.try_emplace(row->reading);
    for(const auto* row:endings) {
        if(!graded.count(row->reading) || !linked(2,row->right)) continue;
        check(row->written==row->reading,"A graded ending changes its spelling");
        for(unsigned prev=1;prev<=lexicon.outgoing;++prev) {
            if(!linked(row->left,prev)) continue;
            auto& target=graded.at(row->reading)[prev];
            check(!target || target==row->right,"Graded ending requires ranking by class");
            target=row->right;
        }
    }
    Text accepted,blocked;
    for(const auto& [key,links]:graded) (links.count(101)?accepted:blocked)=key;
    check(graded.size()==2 && !accepted.empty() && !blocked.empty(),"Missing contrasting graded endings");

    // Select a real base that cannot take either ending. Registration
    // reclassifies it and permits exactly one of the two joins.
    unsigned live_pairs=0,restored_pairs=0;
    auto witness=[&] {
        for(unsigned trail=0x9f;trail<=0xf1;++trail) {
            const Text stem{'\x82',static_cast<char>(trail)};
            if(stem==prefix || !Phonetic(stem)) continue;
            const auto heads=cold.Lookup(stem);
            if(!heads) continue;
            for(const auto& head:*heads) {
                if(head.reading!=stem || head.left_pos!=190 || head.right_pos==32 ||
                   head.written.size()!=2 || static_cast<unsigned char>(head.written[0])<0x89 ||
                   graded.at(accepted).count(head.right_pos) || graded.at(blocked).count(head.right_pos)) continue;
                auto absent=[&](const RoomWordConversion& engine,const Text& tail) {
                    const auto rows=engine.Lookup(stem+tail);
                    return rows && std::none_of(rows->begin(),rows->end(),
                        [&](const auto& item){ return item.written==head.written+tail; });
                };
                if(!absent(cold,accepted) || !absent(cold,blocked)) continue;
                auto live=cold;
                Text written,reading,input=stem;
                check(live.CommitCandidate(head,written,reading,input,8)==true &&
                      absent(live,accepted) && absent(live,blocked),"Joined an incompatible learned base");
                check(live.FinishWord(written,reading) && reading==stem,"Failed to register a base");
                const auto verify=[&](unsigned& pairs) {
                    const auto rows=live.Lookup(stem+accepted);
                    check(rows && std::any_of(rows->begin(),rows->end(),[&](const auto& item) {
                        return item.written==written+accepted && item.reading==stem+accepted &&
                               item.left_pos==198 && item.right_pos==graded.at(accepted).at(101);
                    }),"Missing the registered spelling with its graded terminal");
                    check(absent(live,blocked),"Registered spelling took a disconnected graded terminal");
                    ++pairs;
                };
                verify(live_pairs);
                const auto saved=live.SaveHistory();
                check(live.RestoreHistory({}) && live.RestoreHistory(saved),"Failed to reload the registration");
                verify(restored_pairs);
                return true;
            }
        }
        return false;
    };
    check(witness(),"No keyboard base distinguishes the graded joins");
    std::cout<<"Graded endings "<<graded.size()<<" live pairs "<<live_pairs
             <<" restored pairs "<<restored_pairs<<'\n';
    // Group direct terminal rows by reading and the class immediately
    // before them. Preserve the file order independently of LookupKana.
    std::map<std::pair<Text,unsigned>,std::vector<const Entry*>> groups;
    for(const auto* row:endings) if(linked(2,row->right))
        for(unsigned prev=1;prev<=lexicon.outgoing;++prev)
            if(linked(row->left,prev)) groups[{row->reading,prev}].push_back(row);
    unsigned scores=0,ties=0;
    std::set<Text> tied_keys;
    for(const auto& [key,rows]:groups) {
        if(rows.size()<2) continue;
        const auto* first=rows.front();
        if(std::any_of(rows.begin(),rows.end(),[&](const auto* row){return row->grade!=first->grade;})) {
            ++scores;
            check(key.first.size()==4 && std::all_of(rows.begin(),rows.end(),[&](const auto* row) {
                return row->right==first->right && row->written==first->written;
            }),"Competing terminal scores affect the spelling or outgoing class");
        }
        if(key.first.size()!=2 || key.first[0]!='\x82') continue;
        check(first->right!=rows.back()->right &&
              std::all_of(rows.begin(),rows.end(),[&](const auto* row) {
                  return !row->grade && row->written==key.first;
              }),"Expected a direct terminal tie with distinct outgoing classes");
        ++ties;
        tied_keys.insert(key.first);
    }
    check(scores==2 && ties==247 && tied_keys.size()==20,"Terminal competition inventory changed");

    // Reuse the keyboard reading from learned_particle. The selected
    // single kanji becomes a noun, then a user entry on confirmation.
    const Text single="\x82\xd0";
    const auto choices=cold.Lookup(single);
    check(bool(choices),"Missing one-kana choices for terminal ties");
    const auto selected=std::find_if(choices->begin(),choices->end(),[&](const auto& row) {
        return row.reading==single && row.left_pos==186 && row.right_pos==32;
    });
    check(selected!=choices->end(),"Missing a selectable single-kanji head");
    auto live=cold;
    Text written,reading,input=single;
    check(live.CommitCandidate(*selected,written,reading,input,8)==true,"Cannot learn the head");
    auto verify_ties=[&](unsigned left,unsigned prev) {
        unsigned count=0;
        const auto saved=live.SaveHistory();
        for(const auto& tail:tied_keys) {
            const auto group=groups.find({tail,prev});
            if(group==groups.end() || group->second.size()<2) continue;
            const auto& rows=group->second;
            const auto key=single+tail, spelling=written+tail;
            const auto list=live.Lookup(key);
            check(list && !list->empty() && list->front().written==spelling &&
                  list->front().reading==key && list->front().left_pos==left &&
                  list->front().right_pos==rows.front()->right &&
                  std::count_if(list->begin(),list->end(),[&](const auto& c){return c.written==spelling;})==1,
                  "Terminal tie lost the first compatible class or duplicated the spelling");
            auto losing=list->front();
            losing.right_pos=rows.back()->right;
            Text draft,phonetic,query=key;
            check(!live.CommitCandidate(losing,draft,phonetic,query,8).has_value() &&
                  draft.empty() && phonetic.empty() && query==key && live.SaveHistory()==saved,
                  "A discarded terminal class changed the draft or learning bank");
            ++count;
        }
        return count;
    };
    const auto learned=verify_ties(190,37);
    check(live.FinishWord(written,reading) && reading==single,"Cannot register the tie head");
    const auto registered=verify_ties(198,101);
    const auto saved=live.SaveHistory();
    check(live.RestoreHistory({}) && live.RestoreHistory(saved),"Cannot reload terminal ties");
    const auto restored=verify_ties(198,101);
    check(learned==4 && registered==3 && restored==registered,"Missing learned or registered ties");
    std::cout<<"Terminal ties "<<ties<<" keys "<<tied_keys.size()<<" score differences "<<scores
             <<" learned "<<learned<<" registered "<<registered<<" restored "<<restored<<'\n';
    return 0;
}

int Punctuation(const std::filesystem::path& directory) {
    const Lexicon lexicon(directory);
    std::set<Text> letters,heads,marks,keys;
    std::set<Pair> suffix_classes;
    std::set<unsigned> incoming,outgoing;
    Words bases;
    unsigned mark_count=0;
    for(const auto& item:lexicon.rows) {
        if(item.left==190) Offer(bases,item.right,item.reading);
        if(item.left==190 || item.left==186 || item.left==198) continue;
        suffix_classes.emplace(item.left,item.right);
        incoming.insert(item.left);
        outgoing.insert(item.right);
        if(!Phonetic(item.reading)) {
            marks.insert(item.reading);
            ++mark_count;
        }
    }
    check(mark_count==9 && marks.size()==6 && suffix_classes.size()==526 &&
          incoming.size()==199 && outgoing.size()==199,"Unexpected punctuation or suffix classes");
    for(unsigned key=0x9f;key<=0xf1;++key) {
        Text unit("\x82");
        unit.push_back(static_cast<char>(key));
        if(Phonetic(unit)) letters.insert(unit);
    }
    heads=letters;
    for(const auto& entry:bases)
        if(entry.second.compare(0,2,"\x81\x5b")!=0) heads.insert(entry.second);
    for(const auto& mark:marks) {
        keys.insert(mark);
        for(const auto& letter:letters) keys.insert(mark+letter);
        for(const auto& other:marks) keys.insert(mark+other);
        for(const auto& stem:heads) keys.insert(stem+mark);
    }
    check(letters.size()==81 && heads.size()==165 && keys.size()==1518,
          "Punctuation contexts changed");
    RoomWordConversion cold;
    Text error;
    if(!cold.Load(directory,error)) throw std::runtime_error(error);
    Lists lists;
    for(const auto& key:keys) lists.read(cold,key);
    lists.verify("Punctuation","acc494e9b6abe1c97ca1893a6e1eed1a29542d89a5cfc4273b57b37952232e32");
    return 0;
}
} // namespace grammar_test
