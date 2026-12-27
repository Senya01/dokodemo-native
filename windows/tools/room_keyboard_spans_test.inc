// Compare complete lookup lists, in order, against digests measured
// independently with the original conversion entry point.
namespace keyboard_spans {
Text Encoded(unsigned glyph) {
    Text text;
    if(glyph>=256) text.push_back(char(glyph>>8));
    text.push_back(char(glyph&255));
    return text;
}

void Pattern(const RoomWordConversion& engine,Lists& lists,const Text& typed,unsigned remaining) {
    if(!remaining) return lists.read(engine,typed);
    for(const unsigned code:{0x41,0x815b,0x8149})
        Pattern(engine,lists,typed+Encoded(code),remaining-1);
}

int Run(const std::filesystem::path& directory) {
    RoomWordConversion cold;
    Text error;
    if(!cold.Load(directory,error)) throw std::runtime_error(error);
    std::vector<Text> keys;
    for(const auto& [first,last]:std::array<std::pair<unsigned,unsigned>,5>{{
            {48,57},{65,90},{97,122},{0x8340,0x837e},{0x8380,0x8394}}})
        for(unsigned k=first;k<=last;++k) keys.push_back(Encoded(k));
    // Both keyboards' symbol pages. Include the two historical katakana
    // positions in the loaded key bank even though the UI omits them.
    for(const unsigned k:{0x8149,0x8148,0x815b,0x8160,0x8145,0x819c,0x819b,0x817e,0x8199,0x2e,
                          0x40,0x2f,0x3a,0x7e,0x21,0x3f,0x5c,0x24,0x25,0x26,0x2b,0x2d,0x3d,0x20})
        keys.push_back(Encoded(k));
    check(keys.size()==170,"Unexpected alphabet size");
    Lists singles,pairs,repeats,examples,patterns;
    for(const auto& a:keys) singles.read(cold,a);
    singles.verify("Key singles","aa422951b7111b994c07ccdd35855fbeafdbf49ccf1b2a9aacd62797dd4fddbf");
    for(const auto& a:keys) for(const auto& b:keys) pairs.read(cold,a+b);
    pairs.verify("Key pairs","483b75441ebeb808a0303c0fe5825df36271e661930b4852869ee36cc9e21d53");
    for(const auto& a:keys) {
        Text reading=a+a;
        for(unsigned n=3;n<=8;++n) { reading+=a; repeats.read(cold,reading); }
    }
    repeats.verify("Key repeats","fb940b57380698c55dc87de0b37bebcfe6e5d91488fc5153352a17b1071b355a");
    for(const auto* query:{"Hello","A   I2","AKI-12","\x83\x67\x83\x8d","\x83\x67\x83\x8d" "2",
                           "\x83\x58\x81\x5b\x83\x70\x81\x5b","AB\x81\x5b"})
        examples.read(cold,query);
    examples.verify("Key samples","b153d20635b6682df76100c06309d68e7718a613599193c788d5d9809afa5c0f");
    for(unsigned n=1;n<=8;++n) Pattern(cold,patterns,{},n);
    patterns.verify("Key patterns","0d5aa5fed4d8c03455c977e57273cee36beb324192969f9d6b560709a3d129f8");
    check(!cold.Lookup("ABCDEFGHI") && !cold.Lookup(Text(9,'0')),"Accepted more than eight units");
    check(!cold.Lookup("A\x01"),"Accepted a control unit");
    return 0;
}
} // namespace keyboard_spans
