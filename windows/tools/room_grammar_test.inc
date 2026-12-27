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
} // namespace grammar_test
