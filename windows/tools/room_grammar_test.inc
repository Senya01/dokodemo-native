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
    std::cout<<"Grammar boundaries "<<connected.size()<<" admitted "<<admitted.size()
             <<" complete "<<complete.size()<<" partial "<<partial.size()<<" negative "<<refused.size()<<'\n';
    Lists lists;
    for(const auto& key:keys) lists.read(cold,key);
    lists.verify("Connections","cb84fe6dfee9e2de54bfb0ba7a9226d7fd831b2f2dc1b3c0cf0b061c3776c23f");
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
