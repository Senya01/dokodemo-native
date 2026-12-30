#include "room_word_conversion.h"
#include "room_word_reading.h"
#include <stdexcept>
#include <fstream>
#include <algorithm>
#include <array>
#include <cstdint>

namespace dokodemo::gameplay {
namespace {
unsigned Unit(std::string_view text, std::size_t& at) {
    const unsigned lead=static_cast<unsigned char>(text[at++]);
    if (lead<0x80) return lead;
    if (at==text.size()) throw std::runtime_error("Incomplete room keyboard character");
    return lead*256u+static_cast<unsigned char>(text[at++]);
}

std::size_t Cut(std::string& text, unsigned count) {
    std::size_t at=0;
    unsigned n=0;
    while (n<count && at<text.size()) { Unit(text,at); ++n; }
    text.resize(at);
    return n;
}
int Word(std::istream& in) {
    const int a=in.get(), b=in.get();
    return a<0 || b<0 ? -1 : a+256*b;
}
bool ReadCandidate(std::istream& in,RoomNjCandidate& item) {
    const int l=Word(in),r=Word(in),nr=Word(in),nw=Word(in);
    if(l<0 || r<0 || nr<=0 || nw<=0 || nr>40 || nw>40) return false;
    item={std::string(nr,'\0'),std::string(nw,'\0'),unsigned(l),unsigned(r)};
    if(!in.read(item.reading.data(),nr) || !in.read(item.written.data(),nw)) return false;
    for(const auto* field:{&item.reading,&item.written}) {
        for(std::size_t j=0;j<field->size();) {
            const auto lead=static_cast<unsigned char>((*field)[j]);
            if(!lead || j+(lead<128?1:2)>field->size()) return false;
            j+=lead<128?1:2;
        }
    }
    return true;
}
bool LoadCandidates(std::istream& in,unsigned count,std::vector<RoomWordConversion::Candidate>& out) {
    for(unsigned i=0;i<count;++i) {
        RoomNjCandidate item;
        if (!ReadCandidate(in,item)) return false;
        out.push_back(std::move(item));
    }
    return true;
}
bool ReadFirstSlots(std::istream& in,std::string_view query,std::vector<RoomNjFirstSlot>& slots) {
    const int count=Word(in);
    if(count<0 || count>5) return false;
    for(int i=0;i<count;++i) {
        RoomNjFirstSlot slot;
        const int eligible=Word(in);
        if(eligible==1) {
            slot.grade=Word(in);
            RoomNjCandidate candidate;
            if(slot.grade<0 || !ReadCandidate(in,candidate) || candidate.reading!=query) return false;
            slot.candidate=std::move(candidate);
        } else if(eligible!=0) return false;
        slots.push_back(std::move(slot));
    }
    return true;
}
bool ReadQuery(std::istream& input,int size,std::string& query) {
    if(size<1 || size>16) return false;
    query.resize(size);
    if(!input.read(query.data(),size)) return false;
    unsigned units=0;
    for(std::size_t at=0; at<query.size(); ++units) {
        const unsigned lead=static_cast<unsigned char>(query[at++]);
        if(!lead) return false;
        if(lead>=128 && (at==query.size() || !query[at++])) return false;
    }
    return units<=8;
}

bool ReadSuffix(std::istream& input, const std::string& query, RoomNjSuffix& suffix, bool class_pairs) {
    const int count = Word(input);
    if (!count) return true;
    if (count < 0 || count > 511 || query.size() != 4) return false;
    for (int i = 0; i < count; ++i) {
        const int pos = Word(input);
        if (pos <= 0 || pos > 511) return false;
        const int right = class_pairs ? Word(input) : 0;
        if (class_pairs && (right <= 0 || right > 511)) return false;
        if (!suffix.resulting_class.emplace(pos,right).second) return false;
    }
    if (!class_pairs) {
        const int right = Word(input);
        if (right <= 0 || right > 511) return false;
        for (auto& rule : suffix.resulting_class) rule.second = static_cast<unsigned>(right);
    }
    return true;
}
bool IsKanaReading(std::string_view text) {
    if(text.empty() || text.size()%2) return false;
    for(std::size_t at=0;at<text.size();) {
        const auto glyph=Unit(text,at);
        const bool mark=(glyph>=0x8141 && glyph<=0x8144) || glyph==0x8148 || glyph==0x8149;
        if(!mark && glyph!=0x815b && (glyph<0x829f || glyph>0x82f1)) return false;
    }
    return true;
}

std::string Katakana(std::string_view reading) {
    std::string written;
    written.reserve(reading.size());
    for(std::size_t at=0;at<reading.size();) {
        const auto glyph=Unit(reading,at);
        // 9AF04 leaves the prolonged sound mark and punctuation unchanged.
        const auto mapped=glyph<0x829f ? glyph : glyph+(glyph<0x82de?0xa1:0xa2);
        written.push_back(static_cast<char>(mapped>>8));
        written.push_back(static_cast<char>(mapped&255));
    }
    return written;
}

std::uint32_t Dword(std::istream& input) {
    const int low=Word(input),high=Word(input);
    if(low<0 || high<0) return UINT32_MAX;
    return static_cast<std::uint32_t>(low)|(static_cast<std::uint32_t>(high)<<16);
}
}

bool RoomWordConversion::Lexicon::Allows(unsigned next,unsigned previous) const {
    if(!next || next>left_count || !previous || previous>right_count) return false;
    const auto stride=(left_count+7)/8;
    const auto index=(previous-1)*stride+(next-1)/8;
    return (connections[index] & (0x80u>>((next-1)%8)))!=0;
}

bool RoomWordConversion::LoadLexicon(const std::filesystem::path& path,Lexicon& lexicon) {
    std::error_code fs_error;
    if(!std::filesystem::exists(path,fs_error)) return !fs_error;
    std::ifstream in(path,std::ios::binary);
    char tag[4]{};
    in.read(tag,4);
    const int left=Word(in),right=Word(in),initial=Word(in),terminal=Word(in),
              raw_left=Word(in),raw_right=Word(in);
    const auto stems=Dword(in),predictions=Dword(in);
    if(std::string_view(tag,4)!="NJL1" || left<1 || left>511 || right<1 || right>511 ||
       initial<1 || initial>right || terminal<1 || terminal>left ||
       raw_left<1 || raw_left>left || raw_right<1 || raw_right>right ||
       !stems || stems>300000 || predictions>16384) return false;
    lexicon.left_count=unsigned(left); lexicon.right_count=unsigned(right);
    lexicon.initial_class=unsigned(initial); lexicon.terminal_class=unsigned(terminal);
    lexicon.raw_left=unsigned(raw_left); lexicon.raw_right=unsigned(raw_right);
    lexicon.connections.resize(((left+7)/8)*right);
    if(!in.read(reinterpret_cast<char*>(lexicon.connections.data()),lexicon.connections.size())) return false;
    for(std::uint32_t i=0;i<stems;++i) {
        const int grade=Word(in);
        Candidate form;
        if(grade<0 || grade>63 || !ReadCandidate(in,form) || form.reading.size()>16 ||
           !form.left_pos || form.left_pos>lexicon.left_count ||
           !form.right_pos || form.right_pos>lexicon.right_count) return false;
        auto& alternatives=lexicon.stems[form.reading];
        alternatives.push_back({std::move(form),unsigned(grade)});
    }
    return LoadCandidates(in,predictions,lexicon.predictions) && in.peek()==EOF && !in.bad();
}

bool RoomWordConversion::Load(const std::filesystem::path& dir,std::string& error) {
    std::ifstream in(dir/"room-word-keys.bin",std::ios::binary);
    char tag[4]{};
    in.read(tag,4);
    const int n=Word(in);
    std::set<unsigned> keys;
    for (int i=0;i<n;++i) {
        const int key=Word(in);
        if (key<0 || !keys.insert(unsigned(key)).second) break;
    }
    if(std::string_view(tag,4)!="NJW1" || n<=0 || keys.size()!=std::size_t(n) || in.peek()!=EOF) {
        error="Invalid room word conversion dictionary projection";
        return false;
    }
    std::ifstream file(dir/"room-word-dictionary.bin",std::ios::binary);
    file.read(tag,4);
    const int count=Word(file);
    decltype(dictionary_) dictionary;
    const bool first_slots = std::string_view(tag,4) == "NJQ4";
    const bool class_pairs = first_slots || std::string_view(tag,4) == "NJQ3";
    const bool with_suffixes = class_pairs || std::string_view(tag,4) == "NJQ2";
    if((!with_suffixes && std::string_view(tag,4)!="NJQ1") || count<=0) {
        error="Invalid room kana dictionary header";
        return false;
    }
    for(int i=0;i<count;++i) {
        const int size=Word(file),predictions=Word(file),forms=Word(file);
        std::string query;
        Group group;
        if(predictions<0 || forms<=0 || !ReadQuery(file,size,query) ||
           !LoadCandidates(file,predictions,group.predictions) || !LoadCandidates(file,forms,group.forms) ||
           (with_suffixes && !ReadSuffix(file,query,group.suffix,class_pairs)) ||
           (first_slots && !group.suffix.resulting_class.empty() &&
            (!ReadFirstSlots(file,query,group.suffix.whole_slots) ||
             !ReadFirstSlots(file,query,group.suffix.prefix_slots))) ||
           !dictionary.emplace(std::move(query),std::move(group)).second) {
            error="Invalid room kana dictionary group";
            return false;
        }
    }
    if(file.peek()!=EOF) { error="Trailing room kana dictionary data"; return false; }
    Lexicon lexicon;
    if(!LoadLexicon(dir/"room-word-lexicon.bin",lexicon)) {
        error="Invalid room kana lexicon";
        return false;
    }
    lexicon_=std::move(lexicon);
    cold_keys_=std::move(keys);
    dictionary_=std::move(dictionary);
    history_=RoomWordHistory{};
    error.clear();
    return true;
}

std::optional<std::vector<RoomWordConversion::Candidate>> RoomWordConversion::Lookup(std::string_view s) const {
    if(s.empty()) return std::vector<Candidate>{};
    if(const auto it=dictionary_.find(s);it!=dictionary_.end())
        return history_.Compose(s,it->second.predictions,it->second.forms,it->second.suffix);
    if(auto literal=KeyboardForms(s)) return history_.Compose(s,{},*literal);
    if(auto phonetic=LookupKana(s)) return phonetic;
    return LookupMixed(s);
}

std::optional<std::vector<RoomWordConversion::Candidate>> RoomWordConversion::KeyboardForms(
        std::string_view query) const {
    // Letters, digits, katakana and symbols can share one composition.
    // 98B8C requests predictions first, then the analyses from 9FF74.
    // NJYOMI's empty-input path (9AFAC) is excluded by the 20B18 guard.
    const auto literal_key=[&](unsigned glyph) {
        if(cold_keys_.count(glyph)) return true;
        constexpr std::string_view ascii=".@/:~!?\\$%&+-= ";
        if(glyph<128) return ascii.find(char(glyph))!=std::string_view::npos;
        switch(glyph) {
        case 0x8160: case 0x8145: case 0x819c: case 0x819b: case 0x817e: case 0x8199:
            return true;
        default: return false;
        }
    };
    constexpr unsigned prolong=0x815b, question=0x8148, exclamation=0x8149;
    const unsigned raw_left=lexicon_.raw_left?lexicon_.raw_left:185;
    const unsigned raw_right=lexicon_.raw_right?lexicon_.raw_right:31;
    std::string expanded,first;
    unsigned left=raw_left,right=raw_right,units=0;
    bool initial=true,literal_run=true;
    for(std::size_t at=0;at<query.size();) {
        if(++units>8) return {};
        const auto start=at;
        const auto glyph=Unit(query,at);
        const auto key=query.substr(start,at-start);
        if(literal_key(glyph)) {
            if(!literal_run) initial=false;
            expanded+=key;
            first+=key;
            continue;
        }
        if(glyph!=prolong && glyph!=question && glyph!=exclamation) return {};
        // NJBASE offers the wave spelling at the start of a new segment.
        // NJFZK instead joins a repeated mark or terminal punctuation.
        // Only a connection within the first segment sets its end class.
        const auto forms=lexicon_.stems.find(key);
        if(forms==lexicon_.stems.end()) return {};
        const auto select=[&](unsigned previous) -> const Candidate* {
            for(const auto& stem:forms->second)
                if(lexicon_.Allows(stem.form.left_pos,previous)) return &stem.form;
            return nullptr;
        };
        const Candidate* form=initial && start ? select(right) : nullptr;
        if(!form && start) initial=false;
        if(!form) {
            // In subsequent segments a consecutive second mark is a suffix
            // of the previous one. Separate runs start a new stem.
            const bool repeated=glyph==prolong && start>=2 && query.substr(start-2,2)==key;
            if(repeated) {
                expanded+=key;
                first+=key;
                continue;
            }
            form=select(lexicon_.initial_class);
        }
        if(!form) return {};
        literal_run=false;
        expanded+=form->written;
        first+=initial?std::string_view(form->written):key;
        if(initial) {
            if(!start && glyph==prolong) left=form->left_pos;
            right=form->right_pos;
        }
    }
    const std::string raw(query);
    std::vector<Candidate> forms{{raw,expanded,left,right}};
    if(first!=expanded) forms.push_back({raw,first,left,right});
    if(raw!=first) forms.push_back({raw,raw,raw_left,raw_right});
    return forms;
}

// NJL1 stores the banks in source order. The packer checks that their
// incoming classes remain disjoint, including all 199 suffix classes.
const std::vector<RoomWordConversion::Stem>& RoomWordConversion::Lexicon::Entries(
        std::string_view key) const {
    static const std::vector<Stem> none;
    const auto row=stems.find(key);
    return row==stems.end()?none:row->second;
}

const RoomWordConversion::Candidate* RoomWordConversion::Lexicon::Suffix(
        std::string_view key,unsigned previous,bool terminal) const {
    for(const auto& item:Entries(key)) {
        const auto& form=item.form;
        if(item.IsSuffix() && Allows(form.left_pos,previous) &&
           (!terminal || Allows(terminal_class,form.right_pos))) return &form;
    }
    return nullptr;
}

const RoomWordConversion::Stem* RoomWordConversion::Lexicon::FirstBase(
        std::string_view reading) const {
    const Stem* best=nullptr;
    unsigned slots=0;
    for(const auto& item:Entries(reading)) {
        const auto& form=item.form;
        if(!item.IsBase() || !Allows(form.left_pos,initial_class)) continue;
        // The five-slot limit precedes the final connection check.
        if(++slots>5) break;
        if(!Allows(terminal_class,form.right_pos)) continue;
        if(!best || item.grade>best->grade) best=&item;
    }
    return best;
}

// BOOT A14D8 chooses the first conversion with a two-phrase lookahead.
// This pass and the later enumeration use different limits and tie rules.
struct RoomWordConversion::Lexicon::KanaSearch {
    static constexpr std::size_t limit=8;
    const Lexicon& dict;
    const std::string_view text;
    const std::size_t length;

    KanaSearch(const Lexicon& lexicon,std::string_view reading)
        : dict(lexicon),text(reading),length(reading.size()/2) {}

    struct Phrase {
        Candidate form;
        int grade;
        std::size_t Size() const { return form.reading.size()/2; }
    };
    struct Path {
        std::optional<Phrase> head;
        Phrase last;
        int Score() const { return last.grade-100+(head ? head->grade-100 : 0); }
        const Phrase& First() const { return head ? *head : last; }
    };
    using Bucket=std::vector<Path>;
    std::array<Bucket,limit+1> paths;

    std::string_view Slice(std::size_t i,std::size_t j) const {
        return text.substr(2*i,2*(j-i));
    }
    Phrase Literal(std::size_t i,std::size_t j) const {
        const std::string raw(Slice(i,j));
        return {{raw,raw,dict.raw_left,dict.raw_right},-100*static_cast<int>(j-i)};
    }
    bool Terminal(const Path& path) const {
        return dict.Allows(dict.terminal_class,path.last.form.right_pos);
    }
    const Path* Leading() const {
        for(auto i=length;i>0;--i)
            if(!paths[i].empty()) return &paths[i].front();
        return nullptr;
    }
    // A2C64 keeps the best analysis per end position and outgoing class.
    // On a tied score a longer final phrase can take over the same slot.
    void Put(std::size_t end,Path entry) {
        // A2EF0 drops two-phrase analyses covering less than half of
        // the longest input span already reached by the current search.
        if(entry.head)
            for(auto j=length;j>2*end;--j)
                if(!paths[j].empty()) return;
        const auto bytes=entry.last.form.written.size()+(entry.head ? entry.head->form.written.size() : 0);
        if(bytes>RoomWordHistory::field_bytes) return;
        auto& list=paths[end];
        const auto same=std::find_if(list.begin(),list.end(),[&](const auto& prev) {
            return prev.last.form.right_pos==entry.last.form.right_pos;
        });
        if(same!=list.end()) {
            if(same->Score()==entry.Score()) {
                if(entry.last.Size()>same->last.Size()) *same=std::move(entry);
                return;
            }
            if(same->Score()>entry.Score()) return;
            list.erase(same);
        }
        const auto where=std::upper_bound(list.begin(),list.end(),entry.Score(),
            [](int score,const Path& prev){ return score>prev.Score(); });
        list.insert(where,std::move(entry));
    }
    void Bases(std::size_t start,const std::optional<Phrase>& head) {
        for(std::size_t end=start+1;end<=length;++end) {
            unsigned slots=0;
            for(const auto& item:dict.Entries(Slice(start,end))) {
                if(!item.IsBase() || !dict.Allows(item.form.left_pos,dict.initial_class)) continue;
                Put(end,{head,{item.form,static_cast<int>(item.grade)}});
                if(++slots==5) break;
            }
        }
    }
    void Suffixes() {
        for(std::size_t i=0;i<length;++i) {
            for(const auto& path:paths[i]) {
                for(std::size_t j=i+1;j<=length;++j) {
                    for(const auto& item:dict.Entries(Slice(i,j))) {
                        const auto& suffix=item.form;
                        if(!item.IsSuffix() || !dict.Allows(suffix.left_pos,path.last.form.right_pos))
                            continue;
                        auto next=path;
                        next.last.form.reading+=suffix.reading;
                        next.last.form.written+=suffix.written;
                        next.last.form.right_pos=suffix.right_pos;
                        Put(j,std::move(next));
                    }
                }
            }
        }
    }
    // At the end of each stem or unknown-word pass A3298 discards shorter
    // phrase histories when the leading analysis has filled both slots.
    void Trim() {
        if(const auto* leading=Leading(); leading && leading->head) {
            for(auto& list:paths)
                list.erase(std::remove_if(list.begin(),list.end(),
                    [](const Path& entry){ return !entry.head; }),list.end());
        }
    }
    // A2360 starts one search per boundary. A3A18 extends an unknown
    // reading by one glyph at a time when no complete path is available.
    void Extend() {
        for(std::size_t width=1;width<=length+1;++width) {
            if(const auto* leading=Leading(); leading && leading->head) return;
            if(width==1 && !paths[length].empty()) return;
            for(auto i=length-1;i>0;--i) {
                for(const auto& path:paths[i]) {
                    if(!Terminal(path)) continue;
                    if(!path.head) Bases(i,path.last);
                    break;
                }
            }
            Trim();
            Suffixes();
            if(width>length || !paths[length].empty()) return;
            if(const auto* leading=Leading(); leading && leading->head) return;
            for(auto i=length-width;i>0;--i)
                for(const auto& path:paths[i])
                    if(!path.head && path.last.grade>=0 && Terminal(path))
                        Put(i+width,{path.last,Literal(i,i+width)});
            Put(width,{{},Literal(0,width)});
            Trim();
            Suffixes();
        }
    }
    Candidate First(std::vector<Candidate>* alternatives) {
        if(!Leading()) {
            Put(0,{{},Literal(0,0)});
            Bases(0,{});
            Suffixes();
        }
        Extend();
        const auto* leading=Leading();
        if(!leading) return Literal(0,length).form;
        if(alternatives && leading->head) {
            // A0B94 retains the highest scoring head with a literal tail,
            // even if another path wins after the terminal check.
            auto form=leading->head->form;
            form.written+=text.substr(form.reading.size());
            form.reading=text;
            alternatives->push_back(std::move(form));
        }
        for(const auto& path:paths[length]) {
            if(!Terminal(path)) continue;
            auto form=path.First().form;
            if(path.head) form.written+=path.last.form.written;
            form.reading=text;
            return form;
        }
        if(!leading->head) return Literal(0,length).form;

        // A16AC consumes the head and carries the compatible leading
        // continuations forward. Each step consumes at least one glyph.
        const auto split=leading->head->Size();
        if(!split || split>=length) return Literal(0,length).form;
        KanaSearch tail(dict,text.substr(2*split));
        bool same=true;
        for(auto j=length;j>0 && same;--j) {
            for(const auto& path:paths[j]) {
                if(!path.head || path.head->Size()!=split) { same=false; break; }
                tail.Put(path.last.Size(),{{},path.last});
            }
        }
        auto form=leading->head->form;
        form.written+=tail.First(nullptr).written;
        if(form.written.size()>RoomWordHistory::field_bytes) return Literal(0,length).form;
        form.reading=text;
        return form;
    }

    struct Ending {
        std::size_t end,base;
        unsigned left,right,grade;
    };
    // A4680 grows the endings in a 48-entry queue. Eviction changes
    // which boundary the next ordinal selects (A501C).
    std::vector<Ending> Endings() const {
        std::vector<Ending> queue;
        queue.reserve(49);
        for(auto i=length;i>0;--i) queue.push_back({i,i,0,0,0});
        for(std::size_t ordinal=0;ordinal+1<length;++ordinal) {
            std::size_t at=queue.size();
            for(std::size_t n=0;n<=ordinal && at;++n) {
                const auto group=queue[at-1].end;
                do { --at; } while(at && queue[at-1].end==group);
            }
            if(!at) break;
            const auto start=queue[at].end;
            for(auto end=start+1;end<=length;++end) {
                for(auto i=at;i<queue.size() && queue[i].end==start;++i) {
                    const auto path=queue[i];
                    for(const auto& part:dict.Entries(Slice(start,end))) {
                        const auto& f=part.form;
                        if(!part.IsSuffix() || (path.right && !dict.Allows(f.left_pos,path.right))) continue;
                        const Ending next{end,path.base,path.left ? path.left : f.left_pos,
                                          f.right_pos,path.grade+part.grade};
                        const auto same=std::find_if(queue.begin(),queue.end(),[&](const Ending& old) {
                            return next.end==old.end && next.base==old.base &&
                                   next.left==old.left && next.right==old.right;
                        });
                        if(same!=queue.end()) {
                            if(same->grade>=next.grade) continue;
                            queue.erase(same);
                        } else {
                            ++at;
                            ++i;
                        }
                        auto pos=std::upper_bound(queue.begin(),queue.end(),next,
                            [](const Ending& a,const Ending& b) {
                                return a.end!=b.end ? a.end>b.end : a.grade>b.grade;
                            });
                        queue.insert(pos,next);
                        if(queue.size()>48) queue.pop_back();
                        if(i>=queue.size()) break;
                    }
                }
            }
        }
        queue.erase(std::remove_if(queue.begin(),queue.end(),[&](const Ending& e) {
            return e.end!=length || (e.right && !dict.Allows(dict.terminal_class,e.right));
        }),queue.end());
        return queue;
    }
    std::vector<Candidate> Forms() {
        std::vector<Candidate> forms;
        auto initial=First(&forms);
        forms.insert(forms.begin(),std::move(initial));
        auto endings=Endings();
        std::vector<Stem> ranked;
        const std::string raw(text);
        // Keep the dictionary ordering of equal grades. Each ending is
        // tried against all compatible heads, in the order of the queue.
        for(const auto& ending:endings) {
            for(const auto& item:dict.Entries(text.substr(0,2*ending.base))) {
                if(item.IsSuffix() || !dict.Allows(item.form.left_pos,dict.initial_class)) continue;
                if(!ending.left) {
                    if(dict.Allows(dict.terminal_class,item.form.right_pos)) ranked.push_back(item);
                    continue;
                }
                if(!item.IsBase() || !dict.Allows(ending.left,item.form.right_pos)) continue;
                auto form=item.form;
                form.written+=text.substr(2*ending.base);
                if(form.written.size()>RoomWordHistory::field_bytes) continue;
                form.reading=raw;
                form.right_pos=ending.right;
                ranked.push_back({std::move(form),item.grade});
            }
        }
        std::stable_sort(ranked.begin(),ranked.end(),[](const auto& a,const auto& b) {
            return a.grade>b.grade;
        });
        for(auto& row:ranked) forms.push_back(std::move(row.form));
        std::stable_sort(endings.begin(),endings.end(),[](const auto& a,const auto& b) {
            return a.base<b.base;
        });
        for(const auto& ending:endings)
            if(ending.left && dict.Allows(ending.left,dict.raw_right))
                forms.push_back({raw,Katakana(text.substr(0,2*ending.base))+raw.substr(2*ending.base),
                                 dict.raw_left,ending.right});
        forms.push_back({raw,raw,dict.raw_left,dict.raw_right});
        forms.push_back({raw,Katakana(raw),dict.raw_left,dict.raw_right});
        return forms;
    }
};

std::optional<std::vector<RoomWordConversion::Candidate>> RoomWordConversion::LookupMixed(
        std::string_view query) const {
    if(lexicon_.stems.empty() || query.size()>16) return {};
    constexpr std::string_view prolong="\x81\x5b",wave="\x81\x60";
    const auto punctuation=[](std::string_view key) {
        return key=="\x81\x48" || key=="\x81\x49";
    };
    struct Run { std::string_view text; bool kana; };
    std::array<Run,8> runs{};
    unsigned count=0,units=0;
    for(std::size_t at=0;at<query.size();) {
        if(++units>8) return {};
        const auto start=at;
        const auto code=Unit(query,at);
        const bool kana=(code>=0x829f && code<=0x82f1) ||
                        (code==0x815b && count && runs[count-1].kana);
        if(!count || runs[count-1].kana!=kana) runs[count++]={query.substr(start,at-start),kana};
        else {
            auto& text=runs[count-1].text;
            text=query.substr(start-text.size(),text.size()+at-start);
        }
    }
    if(count<2) return {};
    const std::string raw(query);
    const auto left=lexicon_.raw_left,right=lexicon_.raw_right;
    std::vector<Candidate> forms;
    const auto put=[&](std::string written,unsigned l,unsigned r) {
        if(written.size()<=RoomWordHistory::field_bytes) forms.push_back({raw,std::move(written),l,r});
    };
    // Only the first segment supplies the classes reported to the editor.
    // Later segments can still change the spelling of the complete result.
    std::string expanded,first,katakana;
    unsigned l=left,r=right;
    bool convertible=true;
    for(unsigned i=0;i<count;++i) {
        const auto [key,kana]=runs[i];
        if(!kana) {
            const auto group=KeyboardForms(key);
            if(!group || group->empty()) return {};
            const auto& item=group->front();
            if(!i) { l=item.left_pos; r=item.right_pos; }
            expanded+=item.written;
            first+=i ? key : std::string_view(item.written);
            katakana+=key;
            if(key!=wave && key!=prolong && !punctuation(key)) convertible=false;
            continue;
        }
        katakana+=Katakana(key);
        const auto* suffix=lexicon_.Suffix(key,right);
        if(i==1 && r==right && suffix) {
            r=suffix->right_pos;
            expanded+=suffix->written;
            first+=suffix->written;
            continue;
        }
        if(const auto* best=lexicon_.FirstBase(key)) {
            const auto& item=best->form;
            if(!i) { l=item.left_pos; r=item.right_pos; }
            expanded+=item.written;
            first+=i ? key : std::string_view(item.written);
        } else {
            if(!i && suffix) r=suffix->right_pos;
            expanded+=key;
            first+=key;
        }
    }
    put(expanded,l,r);
    if(first!=expanded && (l!=left || r!=right)) put(first,l,r);
    put(raw,left,right);
    if(convertible) put(katakana,left,right);
    return history_.Compose(query,{},forms);
}

std::optional<std::vector<RoomWordConversion::Candidate>> RoomWordConversion::LookupKana(
        std::string_view query) const {
    // A leading prolonged mark starts a separate keyboard run. A closing
    // punctuation mark can follow a multi-part ending and uses the same queue.
    if(lexicon_.stems.empty() || query.size()>2*Lexicon::KanaSearch::limit ||
       query.substr(0,2)=="\x81\x5b" || !IsKanaReading(query))
        return std::nullopt;
    std::vector<Candidate> predictions;
    for(const auto& row:lexicon_.predictions)
        if(row.reading.compare(0,query.size(),query)==0) predictions.push_back(row);
    // The projected groups supply these connections only for selected
    // readings. The graded one-kana tails have one terminal class per
    // compatible predecessor, so grade cannot change the joined spelling or class.
    RoomNjSuffix suffix;
    if(!history_.empty() && query.size()==4 && query[0]=='\x82' && query[2]=='\x82') {
        const auto tail=query.substr(2);
        for(const auto& item:lexicon_.Entries(tail)) {
            const auto& form=item.form;
            if(!item.IsSuffix() || !lexicon_.Allows(lexicon_.terminal_class,form.right_pos)) continue;
            if(form.written!=tail) {
                suffix.resulting_class.clear();
                break;
            }
            // Keep the first compatible terminal in dictionary order.
            for(unsigned prev=1;prev<=lexicon_.right_count;++prev)
                if(lexicon_.Allows(form.left_pos,prev))
                    suffix.resulting_class.emplace(prev,form.right_pos);
        }
        // A selected prediction need not be allowed to open a phrase.
        // Match KanaSearch::Forms when it is reused as a learned head.
        if(!suffix.resulting_class.empty()) {
            suffix.allowed_initial.resize(lexicon_.left_count+1);
            for(unsigned left=1;left<=lexicon_.left_count;++left)
                suffix.allowed_initial[left]=lexicon_.Allows(left,lexicon_.initial_class);
        }
    }
    auto choices=history_.Compose(query,predictions,Lexicon::KanaSearch(lexicon_,query).Forms(),suffix);
    if(choices.size()>100) choices.resize(100);
    return choices;
}

bool RoomWordConversion::FinishWord(std::string_view written,std::string& reading) {
    return FinishWordReading(written,reading,[&](std::string_view r,std::string_view w){
        if(r.size()>RoomWordHistory::field_bytes || w.size()>RoomWordHistory::field_bytes) return false;
        history_.Register(r,w); // 20260 ignores the NJ status, including duplicates.
        return true;
    });
}

std::optional<bool> RoomWordConversion::CommitCandidate(const Candidate& item,std::string& written,
        std::string& reading,std::string& composition,unsigned max_units) {
    const auto choices=Lookup(composition);
    if(!choices || std::none_of(choices->begin(),choices->end(),[&](const auto& row){
        return row.reading==item.reading && row.written==item.written &&
               row.left_pos==item.left_pos && row.right_pos==item.right_pos;
    })) return std::nullopt;
    // The source learns the selected record even if the joined spelling
    // later exceeds the text-field limit (20A20 precedes 20910).
    if(!history_.Learn(item)) return std::nullopt;
    reading+=item.reading;
    Cut(reading,16);
    reading=Reading(reading);
    Cut(reading,16);
    written+=item.written;
    composition.clear();
    const auto attempted=Cut(written,max_units+1);
    Cut(written,max_units);
    return attempted<=max_units;
}

std::string RoomWordConversion::Reading(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t at=0; at<text.size();) {
        unsigned value=Unit(text,at);
        if (value>='a' && value<='z') value-=0x20;
        else if (value>=0x8340 && value<=0x836e) value-=0xa1;
        else if (value>=0x8380 && value<=0x8393) value-=0xa2;
        else if (value==0x8394) value=0x82d4;
        else if (value==0x8395) value=0x82a9;
        else if (value==0x8396) value=0x82af;
        if (value>=256) out.push_back(static_cast<char>(value>>8));
        out.push_back(static_cast<char>(value&255));
    }
    return out;
}

bool RoomWordConversion::CommitRaw(std::string& written,std::string& reading,
                                   std::string& composition,unsigned max_units) {
    reading+=composition;
    Cut(reading,16);
    reading=Reading(reading);
    written+=composition;
    composition.clear();
    const auto attempted=Cut(written,max_units+1);
    Cut(written,max_units);
    return attempted<=max_units;
}
} // namespace dokodemo::gameplay
