// A fresh local guest has no birthday, telephone or blood type on file.
// The script builds a five-entry list from that card. Only the public
// draw interface, editor and buttons supply inputs to the running script.
enum class Invite { expire, wait, next, lesson };
enum class GuestLesson { none, cancel_word, cancel_question, first, second, third, fourth, own, rewrite, withdraw };

struct GuestTrial {
    unsigned gender, greeting, topic, answer, trait, ask_again;
    GuestLesson lesson=GuestLesson::none;
};

struct GuestTotals {
    unsigned visits=0, answers=0, messages=0, retries=0, trait_draws=0, contacts=0;
    unsigned words=0, questions=0, canceled=0;
};

// The same 17 category filters use different keys in each actor script.
// Compute the possible rows directly from the resident's dictionary fields.
struct GuestPools {
    using RowList=std::vector<unsigned>;
    std::array<RowList,17> groups;

    explicit GuestPools(const gameplay::RoomVocabulary& words) {
        for (unsigned row=0; row<700; ++row) {
            const int flags=words.FieldInt(row,0),kind=words.FieldInt(row,7);
            if (!(flags&4)) continue;
            const auto add=[&](unsigned index) { groups[index].push_back(row); };
            if (kind==1) add(0);
            if (kind==2) add(1);
            if (kind==4 && !(flags&0x300)) add(2);
            if (kind==8) add((words.FieldInt(row,8)&4) ? 3 : 4);
            if (kind==16 || kind==32) add(5);
            for (unsigned i=6; i<=14; ++i)
                if (kind==(1<<i)) add(i);
            if (kind==65536) add(15);
            if (words.FieldInt(row,14)&words.FieldInt(row,15)&0x20000) add(16);
        }
    }

    unsigned Offset(unsigned group,unsigned span,unsigned start) const {
        for (unsigned i=0; i<span; ++i)
            if (!groups[(group+start+i)%17].empty()) return i;
        throw std::runtime_error("No guest quiz alternative in the expected range");
    }
};

// The return menu grows on visit three. Two entries in the automatic
// topic list offer a quiz, and both can decline for lack of words.
struct GuestQuiz {
    bool odd;
    unsigned order,answer;
    bool empty=false;
    using Options=std::vector<std::string>;
    Options expected;
    unsigned draws=0,lookups=0;
    bool question=false,reply=false;
    unsigned group=5,nearby=1,farther=1;
    std::vector<unsigned> selected,limits;
    std::vector<int> uses;
    bool grouped=false;
    unsigned visit=3;

    void Plan(const GuestPools& pools,const gameplay::RoomVocabulary& words,unsigned subject) {
        grouped=true;
        group=subject;
        nearby=pools.Offset(group,odd?16:8,1);
        farther=pools.Offset(group,8,9);
        const auto first=(group+1+nearby)%17;
        const auto second=(group+9+farther)%17;
        const unsigned targets[]{odd?first:group,odd?group:first,odd?group:second};
        for (auto index:targets) {
            GuestPools::RowList ready,rare;
            for (unsigned row:pools.groups[index]) {
                if (std::find(selected.begin(),selected.end(),row)!=selected.end()) continue;
                ready.push_back(row);
                if (words.FieldInt(row,4)<5) rare.push_back(row);
            }
            const auto& options=rare.empty()?ready:rare;
            if (options.empty()) break;
            limits.push_back(unsigned(options.size()));
            selected.push_back(options.front());
            uses.push_back(words.FieldInt(options.front(),4));
        }
        empty=selected.size()!=3;
        if (odd && !empty) {
            for (unsigned row:selected) {
                auto word=words.FieldText(row,13);
                if (word.empty() || row==600) word=words.FieldText(row,1);
                expected.emplace_back(word);
            }
            std::rotate(expected.begin(),expected.begin()+1,expected.begin()+order+1);
        }
    }

    unsigned Start(unsigned actor) const {
        constexpr unsigned classify[]{0xe161,0xecb3,0xe0a9,0xef26,0xeb17};
        return classify[actor]+(odd?0x194:0);
    }
    unsigned Choose(const gameplay::RoomTalkState& talk,unsigned actor,unsigned bound) {
        const auto pause=talk_sweep::Observe(talk);
        if(pause.block!=Start(actor)) return 0;
        if(pause.kind==talk_sweep::Kind::lookup) {
            Check(bound && lookups<3,"Unexpected quiz lookup");
            if (grouped) Check(lookups<limits.size() && limits[lookups]==bound,
                               "Live quiz word pool disagrees with its category");
            ++lookups;
            return 0;
        }
        Check(pause.kind==talk_sweep::Kind::draw,"Unexpected quiz draw");
        if(++draws==1) {
            Check(bound==17,"Wrong guest quiz category count");
            return grouped?group:empty?0:5;
        }
        if(draws<=(odd?2u:3u)) {
            Check(bound==(odd?16u:8u),"Wrong guest quiz alternatives");
            return draws==2?nearby:farther;
        }
        Check(bound==3 && !empty && lookups==3,"Missing quiz words");
        return order;
    }
    void Inspect(const gameplay::RoomTalkState& talk,unsigned actor) {
        const auto pause=talk_sweep::Observe(talk);
        const auto resume=Start(actor)+(odd?0x101:0x110)+0x22*order;
        const auto& labels=talk.answer_options();
        Check(!question && pause.resume==resume && labels.size()==3 &&
              !labels[0].empty() && !labels[1].empty() && !labels[2].empty() &&
              labels[0]!=labels[1] && labels[1]!=labels[2] && labels[0]!=labels[2],
              "Missing quiz alternatives");
        if(expected.empty()) expected=labels;
        else Check(labels==expected,"Quiz changed the choices when moving the answer");
        question=true;
    }
    void Response(unsigned actor,unsigned message) {
        // First line of the positive and negative responses in each script.
        constexpr unsigned category_yes[]{0xcaf7,0xd633,0xca07,0xd8ae,0xd48b};
        constexpr unsigned category_no[]{0xcb61,0xd6a4,0xca78,0xd918,0xd501};
        constexpr unsigned odd_yes[]{0xcbe0,0xd72a,0xcb04,0xd99c,0xd584};
        constexpr unsigned odd_no[]{0xcbf7,0xd744,0xcb20,0xd9b3,0xd5a0};
        const auto correct=odd?odd_yes[actor]:category_yes[actor];
        const auto wrong=odd?odd_no[actor]:category_no[actor];
        if(message!=correct && message!=wrong) return;
        Check(question && !reply && (message==correct)==(order==answer),"Wrong quiz reaction");
        reply=true;
    }
};

struct GuestBloodQuestion {
    unsigned answer;
    bool asked=false,answered=false;
    std::string option;

    void Inspect(const gameplay::RoomTalkState& talk,unsigned actor,unsigned message) {
        constexpr unsigned prompt[]{0xc122,0xcc36,0xc026,0xcd81,0xca5e};
        constexpr unsigned procedure[]{0xf0c5,0xfc17,0xf00d,0xfe8a,0xfa7b};
        const auto pause=talk_sweep::Observe(talk);
        const auto& labels=talk.answer_options();
        Check(!asked && message==prompt[actor] && pause.resume==procedure[actor]+0x4c &&
              labels.size()==6 && std::set<std::string>(labels.begin(),labels.end()).size()==6,
              "Wrong blood type prompt on the received card");
        option=labels.at(answer);
        asked=true;
    }
    void Response(unsigned actor,unsigned message) {
        constexpr unsigned replies[][3]={{0xc266,0xc146,0xc33a},{0xcd78,0xcc61,0xce60},
            {0xc165,0xc04d,0xc22f},{0xcec7,0xcdad,0xd008},{0xcb98,0xca85,0xcc78}};
        if(!asked || answered) return;
        Check(message==replies[actor][answer<4?0:answer-3],"Wrong response to guest blood type");
        answered=true;
    }
    void Verify(const gameplay::RoomVocabulary& v,bool birthday=false) const {
        // The AB button uses two full-width letters. The recorded answer
        // spells the same two letters in ASCII before the type suffix.
        constexpr std::string_view groups[]{"\x82\x60","\x82\x61","\x82\x6e","\x82\x60\x82\x61"};
        if(answer<4) Check(option==groups[answer],"Wrong blood type button");
        const auto recorded=answer<4 ? (answer==3?std::string("AB"):option)+"\x8c\x5e" : option;
        const auto card=v.FriendCard(601).children;
        // The script asks in A, B, O, AB order, then offers privacy
        // (clear) and "already told you" (leave the old answer in place).
        constexpr unsigned values[]{0x20000000,0x20000001,0x20000003,0x20000002,0,0x20000001};
        Check(asked && answered && card.size()==30 && card[1].text=="MINA" &&
              card[19].word==0x28001000 && card[20].word==0x20000002 && card[23].word==0x20800101 &&
              card[24].word==values[answer] && !card[25].word && card[29].word==(birthday?0x20000804u:0x20000004u),
              "Wrong guest card after the interview");
        const auto labels=gameplay::FormatFriendCardAnswers(card[23].word,card[24].word);
        const auto group=answer<4 ? recorded : answer==4 ? std::string{} : std::string(groups[1])+"\x8c\x5e";
        Check(labels.blood==group && labels.birthday.find("1980")==0,
              "Notebook lost the guest's blood choice or the year on the received card");
        Check(v.QuestionField(0,0)==0x20001014 && v.QuestionField(0,1)==0x20000259 &&
              !v.QuestionText(0,3).empty() && !v.QuestionText(0,4).empty() &&
              !v.QuestionField(0,5) && !v.QuestionField(0,6) && !v.QuestionField(1,0) &&
              v.QuestionText(0,4)==recorded,
              "Wrong recorded reply on the received card");
    }
};

// The report puts a hard break after the quoted answer. On the next
// visit the resident continues on the same logical line instead.
void CheckGuestReplyBalloon(const gameplay::RoomTalkState& talk,const recovered::PackageView& font,
                            const std::string& answer,bool report) {
    const auto quote="\x81\x75"+answer+"\x81\x76";
    std::string expected;
    for(char c:talk.text()) if(c!=0x16 && c!='\n') expected+=c;
    const auto& lines=talk.lines();
    Check(talk.cols()==9 && talk.rows()==4 && talk.message_revealed() && lines.size()<=4 &&
          expected.find(quote)==0,"Guest quotation or balloon size changed");
    // Earlier sentences may still be visible above the current message.
    std::string visible;
    auto first=lines.size();
    bool after_quote=false;
    while(first && visible.size()<expected.size()) {
        const auto& line=lines[--first];
        Check(!line.empty() && line.find("\x81\x76")!=0 && gameplay::MeasureUiText(line,font)<=144.f,
              "Guest reply overflowed or left a closing quote at the start of a row");
        visible=line+visible;
        if(visible.size()==expected.size()-quote.size()) after_quote=true;
    }
    Check(visible==expected && (!report || after_quote),"Guest reply lost text or its explicit newline");
    if(gameplay::MeasureUiText(quote,font)<=144.f) {
        Check(lines.at(first).find(quote)==0,"Short guest quotation split unnecessarily");
    } else {
        // The retry contains eight ordinary double-byte kana. The actor's
        // break table keeps the final kana and closing quote together.
        Check(answer.size()==16,"Unexpected long guest reply");
        auto prefix=quote.substr(0,quote.size()-4);
        while(prefix.size()>2 && gameplay::MeasureUiText(prefix,font)>144.f) prefix.resize(prefix.size()-2);
        Check(lines.at(first)==prefix,"Wrong first line of the quoted guest reply");
    }
}

// Ask the returning guest to let the companion choose a question.
// Each visit starts with the card earned in the previous one, with no row edits.
// A returning visitor hears the answer before the regular topic menu.
// The player then opens another question in the released slot and cancels.
struct GuestDelivery {
    unsigned route;
    std::string answer;
    std::vector<unsigned> replies;
    bool cleared=false, started=false, canceled=false;

    void Observe(const gameplay::RoomTalkState& talk,unsigned actor,unsigned pc,unsigned choices,
                 const recovered::PackageView& font) {
        constexpr unsigned forward[]{0xc776,0xd290,0xc662,0xd511,0xd0ff};
        const auto& words=talk.vocabulary();
        if(pc==forward[actor]) {
            Check(!cleared && choices==3 && !replies.empty(),"Unexpected return to the guest menu");
            for(unsigned i=0;i<7;++i)
                Check(!words.QuestionField(1,i) && words.QuestionText(1,i).empty(),"Delivered reply stayed in the queue");
            cleared=true;
        }
        if(!cleared && choices==3) {
            Check(words.QuestionField(1,0)==0x20200112 && words.QuestionText(1,6)==answer,
                  "Guest reply changed before delivery");
            replies.push_back(pc);
            if(replies.size()==3) {
                const auto question=std::string(words.FieldText(163,1))+"\x82\xc1\x82\xc4\x81\x63\nB\x81\x48\n";
                Check(talk.text()==question,"Returning guest heard the wrong question");
            }
            if(replies.size()==5 && route>=2) {
                Check(talk.text().find("\x81\x75"+answer+"\x81\x76")==0,"Returning guest missed the typed reply");
                if(actor) CheckGuestReplyBalloon(talk,font,answer,false);
            }
        }
        if(choices==4 && !started) {
            Check(cleared && words.QuestionField(1,0)==0x20200105 && !words.QuestionField(1,6),
                  "New question carried an old reply");
            started=true;
        }
        if(choices==6 && !canceled) {
            Check(started && !words.QuestionField(1,0),"Canceled question still pending");
            canceled=true;
        }
    }

    void Verify(const gameplay::RoomVocabulary& words,unsigned actor) const {
        constexpr unsigned intro[][4]{{0xb816,0xb560,0xb56d,0xb582},{0xc33f,0xc04f,0xc05c,0xc071},
                                      {0xb74b,0xb488,0xb495,0xb4aa},{0xc4a0,0xc1c4,0xc1d1,0xc1e6},
                                      {0xc14c,0xbe7e,0xbe8b,0xbea0}};
        constexpr unsigned pat[]{0xb604,0xc0f7,0xb538,0xc26e,0xbf28};
        constexpr unsigned flick[][2]{{0xb627,0xb647},{0xc11b,0xc140},{0xb55d,0xb57d},{0xc294,0xc2b1},{0xbf45,0xbf64}};
        constexpr unsigned custom[][2]{{0xb65e,0xb67a},{0xc158,0xc176},{0xb595,0xb5b3},{0xc2ce,0xc2ec},{0xbf7b,0xbf9c}};
        std::vector<unsigned> expected(std::begin(intro[actor]),std::end(intro[actor]));
        if(!route) expected.push_back(pat[actor]);
        else for(auto pc : (route==1 ? flick[actor] : custom[actor])) expected.push_back(pc);
        Check(cleared && started && canceled && replies==expected,"Incomplete reply on the next visit");
        const auto saved=words.WithSaveTables(words.DictionarySaveTable(),words.QuestionSaveTable());
        const auto card=saved.FriendCard(601).children;
        Check(card.size()==30 && card[1].text=="A" && card[20].word==0x20000002 && card[29].word==0x20000008 &&
              saved.FieldInt(163,16)==601 && saved.QuestionField(0,0)==0x20004014 &&
              saved.QuestionField(0,1)==0x20000259 && !saved.QuestionField(1,0) && !saved.QuestionField(2,0),
              "Guest card, word or unrelated question changed on delivery");
        std::cout<<"Guest delivery actor "<<actor<<" path "<<route+1<<" source 601 visit 2 lines "<<replies.size()
                 <<" cleared 1 reused 1 canceled 1"<<std::endl;
    }
};

// The guest's card has a January 1 birthday. The script compares only
// month/day and remembers that it has already congratulated this guest.
struct GuestBirthday {
    enum class Visit { outside, first, repeat };
    std::array<int32_t,5> date;
    Visit visit;
    unsigned closing;
    std::vector<unsigned> greetings,goodbyes;
    bool named=false,answered=false;

    bool marked() const { return visit!=Visit::outside; }

    void Observe(const gameplay::RoomTalkState& talk,unsigned actor,unsigned pc,unsigned choices) {
        constexpr unsigned start[]{0xc80a,0xd323,0xc6e0,0xd598,0xd184};
        constexpr unsigned end[]{0xc8c6,0xd3d3,0xc7ce,0xd641,0xd254};
        if(start[actor]<=pc && pc<end[actor]) {
            Check(choices==8 && !answered && talk.vocabulary().FieldInt(601,29)==0x804,
                  "Guest birthday flag or timing");
            greetings.push_back(pc);
            named|=talk.text().find("MINA")!=std::string::npos;
        }
        if(choices==9) {
            Check(answered,"Guest farewell before the answer");
            goodbyes.push_back(pc);
        }
    }

    void Choose(const gameplay::RoomTalkState& talk,unsigned actor) {
        constexpr unsigned resumes[]{0xff6a,0x10abc,0xfeb2,0x10d2f,0x10920};
        const auto& opts=talk.answer_options();
        Check(!answered && talk_sweep::Observe(talk).resume==resumes[actor] && opts.size()==2 &&
              opts[0]!=opts[1] && talk.answer_cursor()==closing,"Guest birthday closing choice");
        answered=true;
    }

    void Verify(const gameplay::RoomVocabulary& v,unsigned actor) const {
        static const std::vector<unsigned> lines[]{
            {0xc812,0xc819,0xc833,0xc85d,0xc870,0xc897},
            {0xd32b,0xd343,0xd36e,0xd383,0xd3a7},
            {0xc6e8,0xc6ef,0xc709,0xc733,0xc748,0xc757,0xc76c,0xc781,0xc7a9},
            {0xd5a4,0xd5cc,0xd5f1,0xd615},
            {0xd18c,0xd193,0xd1ad,0xd1df,0xd1f0,0xd201,0xd226}};
        constexpr unsigned bye[][2]={{0xc8ce,0xc8ed},{0xd3db,0xd3fa},{0xc7d6,0xc7f5},
                                     {0xd649,0xd66c},{0xd25c,0xd27b}};
        Check(visit==Visit::first ? named && greetings==lines[actor] : greetings.empty(),
              "Wrong birthday greeting or repeated birthday");
        Check(answered && goodbyes==std::vector<unsigned>{bye[actor][0],bye[actor][1]},
              "Birthday visit did not rejoin the ordinary farewell");
        const auto card=v.FriendCard(601).children;
        Check(card.size()==30 && card[1].text=="MINA" && card[23].word==0x20800101 &&
              card[20].word==(visit==Visit::repeat?0x20000003u:0x20000002u) &&
              card[29].word==(marked()?0x20000804u:0x20000004u) && card[24].word==0x20000000 &&
              v.QuestionField(0,0)==0x20001014 && v.QuestionField(0,1)==0x20000259 &&
              !v.QuestionField(1,0),"Wrong guest after birthday visit");
    }
};

// With no note on the next visit, the guest can choose one of nine
// expressions. The actor owns the table and supplies the actual wording.
struct VisitorRemark {
    unsigned index,roll,rank;
    unsigned expected{};
    bool alternate{};
    int uses{};
    unsigned procedure{},pool{},row{};
    bool preferenceDraw{};

    // The guest is in the room. Enumerate the two script predicates
    // directly from the live rows before the draw, without using Candidates.
    std::vector<unsigned> Rows(const gameplay::RoomVocabulary& v) const {
        std::vector<unsigned> primary,preferred;
        for(unsigned r=0;r<700;++r) {
            if(!(v.FieldInt(r,0)&4) || (v.FieldInt(r,11)&2)) continue;
            const auto group=v.FieldInt(r,7),likes=v.FieldInt(r,12);
            if(index==0 && group!=8192) continue;
            if((index==1 || index==7) && !(group&48)) continue;
            if(index==2 || index==3) {
                if(group!=65536) continue;
            } else if(!(likes&6)) continue;
            primary.push_back(r);
            if(index<7 ? (v.FieldInt(r,14)&v.FieldInt(r,15)&0x20000) : (likes&4))
                preferred.push_back(r);
        }
        auto& candidates=(roll>=25 && !preferred.empty())?preferred:primary;
        const auto recent=[&](unsigned r){return v.FieldInt(r,4)>=5;};
        if(!std::all_of(candidates.begin(),candidates.end(),recent))
            candidates.erase(std::remove_if(candidates.begin(),candidates.end(),recent),candidates.end());
        return candidates;
    }

    static unsigned Selector(unsigned actor) {
        constexpr unsigned sites[]{0xe95e,0xf4b0,0xe8a6,0xf723,0xf314};
        return sites[actor];
    }
    unsigned Choose(const gameplay::RoomTalkState& talk,unsigned actor,unsigned bound,unsigned normal) {
        using Kind=talk_sweep::Kind;
        const auto pause=talk_sweep::Observe(talk);
        const auto selector=Selector(actor);
        if(pause.kind==Kind::procedure && pause.resume==selector+4) {
            constexpr unsigned back[]{74,136,211,275,341,407,471,527,596};
            Check(!procedure && pause.block+5==selector && bound==std::size(back) && index<bound,
                  "Wrong guest reply list");
            procedure=talk_sweep::Procedure(talk,index);
            Check(procedure==selector-back[index],"Guest remark table changed order");
            return index;
        }
        if(!procedure || pool) return normal;
        if(!preferenceDraw) {
            Check(pause.kind==Kind::draw && pause.resume==0x129b && pause.block==0x128c &&
                  pause.caller==procedure+0x14 && bound==100,"Unexpected guest word preference");
            preferenceDraw=true;
            return roll;
        }
        Check(pause.kind==Kind::lookup && pause.resume==0x124e && pause.block==0x123d &&
              pause.caller==0x12bf && bound,"Missing vocabulary for the guest remark");
        const auto& v=talk.vocabulary();
        const auto rows=Rows(v);
        Check(rows.size()==bound && rank<bound,"Wrong guest word count");
        pool=bound;
        expected=rows[rank];
        uses=v.FieldInt(expected,4);
        return rank;
    }
    void Inspect(const gameplay::RoomTalkState& talk,unsigned pc) {
        const auto& operands=talk.message_word_operands();
        Check(pool && !row && operands.size()==1,"Expected a single word in the guest remark");
        const auto& op=operands.front();
        // Each reply passes true to 1011. A non-NIL field 13
        // replaces field 1 for the selected row.
        alternate=talk.vocabulary().HasField(expected,13);
        const unsigned field=alternate?13u:1u;
        Check(op.row>0 && op.row<600 && op.field==field && op.control_pc==pc+1 && op.local==1,
              "Wrong dictionary field in guest remark");
        row=unsigned(op.row);
        const auto& v=talk.vocabulary();
        Check(expected==row && (v.FieldInt(row,11)&2) && v.FieldInt(row,4)==uses+1,
              "Guest word did not match the selected rank or usage");
        const auto word=v.FieldText(row,field);
        Check(op.length && talk.text().substr(op.offset,op.length)==word &&
              talk.text().find(talk_sweep::Remark(talk,procedure,std::string(word)))!=std::string::npos,
              "Wrong phrase or word in guest remark");
    }
    void Verify(const gameplay::RoomScriptVisits& trace,std::size_t mark,unsigned actor) const {
        using Outcome=gameplay::RoomScriptVisits::Outcome;
        unsigned selectors=0,entries=0,branches=0,clears=0,phrases=0;
        for(auto i=mark;i<trace.program.size();++i) {
            const auto& d=trace.program[i];
            if(d.site==Selector(actor) && d.opcode==0x25) ++selectors;
            if(d.site==procedure && d.opcode==0x30 && selectors) ++entries;
            if(d.site==0x129f && entries && !phrases) {
                Check(d.outcome==(roll<25?Outcome::fallthrough:Outcome::jump),"Lost guest threshold branch");
                ++branches;
            }
            if(d.site==0x12a3 && branches && !phrases && d.opcode==0x91) ++clears;
            if(d.site==procedure+0x21 && d.opcode==0x8e && branches) ++phrases;
        }
        Check(selectors==1 && entries==1 && branches==1 && clears==(roll<25) && phrases==1 && row,
              "Guest did not execute the selected remark");
    }
};

// A returning visitor can repeat a private remark from an earlier room
// conversation. The note is selected and consumed before the first line.
struct GuestNote {
    std::string expected;
    unsigned reply{};
    std::vector<unsigned> seen;
    VisitorRemark* fallback{};

    static auto Notes(const gameplay::RoomTalkState& talk) {
        const auto tables=talk.ContactHistoryTables();
        const auto& ref=tables.front();
        Check(ref.word==0xb0000000u && ref.children.size()==1,"Missing contact notebook");
        const auto& table=ref.children.front();
        Check(table.word==0x90000005u && table.children.size()==5,"Invalid contact notebook");
        std::vector<std::string> entries;
        for(const auto& item:table.children) {
            if(!item.word) continue;
            Check(item.word==0x60000000u && !item.text.empty() && item.text.size()<=64,
                  "Guest note was not ordinary conversation text");
            entries.push_back(item.text);
        }
        return entries;
    }
    void Observe(const gameplay::RoomTalkState& talk,unsigned actor,unsigned pc) {
        constexpr unsigned private_lines[][4]={
            {0xc0fd,0xc003,0xc047,0xc0c4},{0xcc11,0xcb1b,0xcb5a,0xcbd6},
            {0xc001,0xbf04,0xbf47,0xbfc2},{0xcd5c,0xcc68,0xcc9e,0xcd1d},
            {0xca39,0xc943,0xc97d,0xc9f9}};
        constexpr unsigned standard[][4]={
            {0xe975,0xc063,0xc098,0xc0c4},{0xf4c7,0xcb77,0xcbaa,0xcbd6},
            {0xe8bd,0xbf63,0xbf95,0xbfc2},{0xf73a,0xccbc,0xccef,0xcd1d},
            {0xf32b,0xc998,0xc9ca,0xc9f9}};
        const auto* at=fallback?standard[actor]:private_lines[actor];
        for(unsigned n=0;n<4;++n) if(pc==at[n]) {
            Check(n==seen.size() && Notes(talk).empty(),"Missing or unconsumed private remark");
            if(n==2 && fallback) fallback->Inspect(talk,pc);
            if(n==2) Check((talk.text().find(expected)!=std::string::npos)==!fallback,
                           "Private remark was lost or repeated");
            seen.push_back(pc);
        }
    }
};

// A returning guest can be invited to do something, go somewhere or eat
// together. Keep the question and its reply paired across both save tables.
struct GuestInvitation {
    unsigned type,answer;
    bool again=false;
    bool picked=false,called=false,lookedUp=false,alternate=false,intro=false,responded=false;
    std::string question,choice;
    unsigned row=0;
    static unsigned Start(unsigned actor) {
        constexpr unsigned sites[]{0xf665,0x101b7,0xf5ad,0x1042a,0x1001b};
        return sites[actor];
    }
    unsigned Choose(const gameplay::RoomTalkState& talk,unsigned actor,unsigned bound) {
        const auto pause=talk_sweep::Observe(talk);
        if(picked && !called && pause.kind==talk_sweep::Kind::lookup) {
            if(again && lookedUp && !alternate && pause.block==Start(actor)+0x21e &&
               pause.resume==Start(actor)+0x26e) {
                Check(bound==19,"Wrong number of alternative player traits");
                alternate=true;
                return 0;
            }
            if(lookedUp || !bound || pause.block!=0x123d || pause.resume!=0x124e)
                throw std::runtime_error("Invitation word list at "+std::to_string(pause.resume));
            lookedUp=true;
            return 0;
        }
        if(pause.block!=Start(actor)) return 0;
        if(!picked) {
            Check(pause.kind==talk_sweep::Kind::draw && bound==3,"Wrong invitation subject list");
            picked=true;
            return type;
        }
        throw std::runtime_error("Extra invitation subject");
    }
    void Observe(const gameplay::RoomTalkState& talk,unsigned actor,unsigned pc) {
        constexpr unsigned yes[]{0xc4f1,0xcfc3,0xc3c9,0xd1ef,0xce13};
        constexpr unsigned no[]{0xc518,0xcffa,0xc3f0,0xd219,0xce3f};
        if(again || !called || responded) return;
        if(!intro) {
            Check(lookedUp && pc==Start(actor)+0x1c2,"Missing invitation introduction");
            intro=true;
        } else if(question.empty()) {
            Check(pc==Start(actor)+0x1cb && !talk.text().empty(),"Missing invitation wording");
            question=talk.text();
            const auto& words=talk.vocabulary();
            constexpr int kinds[]{16,64,128};
            const auto& operands=talk.message_word_operands();
            Check(operands.size()==1,"Expected one word in the invitation");
            const auto& op=operands.front();
            Check(op.row>0 && op.row<600 && op.field==1 && op.local==5 && op.length &&
                  op.control_pc==pc+2 && words.FieldInt(op.row,7)==kinds[type] &&
                  question.substr(op.offset,op.length)==words.FieldText(op.row,1),
                  "Wrong selected word in guest invitation");
            row=unsigned(op.row);
        } else {
            Check(!choice.empty() && pc==(answer?no:yes)[actor],"Wrong guest invitation reply");
            responded=true;
        }
    }
    void Inspect(const gameplay::RoomTalkState& talk,unsigned actor,unsigned step) {
        const auto pause=talk_sweep::Observe(talk);
        const auto& labels=talk.answer_options();
        if(step==4) {
            constexpr unsigned confirm[]{0xb4bf,0xbfb2,0xb3ea,0xc121,0xbdd7};
            if(!picked || !lookedUp || called || pause.resume!=confirm[actor])
                throw std::runtime_error("Invitation preamble "+std::to_string(pause.resume)+" subject "+
                    std::to_string(picked)+" lookup "+std::to_string(lookedUp));
            called=true;
            return;
        }
        if(again) {
            Check(labels.size()==3 && pause.block!=Start(actor),"Missing alternative to an old invitation");
            return;
        }
        Check(!question.empty() && choice.empty() && pause.resume==Start(actor)+0x1dd &&
              labels.size()==2 && labels[0]!=labels[1],"Wrong invitation answer menu");
        choice=labels.at(answer);
    }
    void VerifyRoute(const gameplay::RoomScriptVisits& trace,std::size_t mark,unsigned actor) const {
        using Outcome=gameplay::RoomScriptVisits::Outcome;
        const auto start=Start(actor);
        unsigned tests=0,declines=0,offers=0,retries=0,other=0;
        for(auto i=mark;i<trace.program.size();++i) {
            const auto& d=trace.program[i];
            if(d.site==start+0x1ae) {
                Check(!tests && d.opcode==0x11 &&
                      d.outcome==(again?Outcome::fallthrough:Outcome::jump),
                      "Wrong test of a previously recorded invitation");
                ++tests;
            }
            if(d.site==start+0x1b2 && tests) ++declines;
            if(d.site==start+0x1c2 && tests) ++offers;
            if(d.site==start+0x5f0 && declines) ++retries;
            if(d.site==start+0x21e && retries) ++other;
        }
        Check(tests==1 && offers==unsigned(!again) && declines==unsigned(again) &&
              retries==unsigned(again) && other==unsigned(again),"Wrong path after invitation check");
    }
    void Verify(const gameplay::RoomVocabulary& v) const {
        const auto card=v.FriendCard(601).children;
        const unsigned topic=0x40000u<<type;
        Check((again?(called && alternate && !responded):responded) && card.size()==30 && card.at(20).word==(again?0x20000007u:0x20000006u) && card.at(29).word==0x20000018 &&
              v.QuestionField(0,0)==0x20004014 && v.QuestionField(1,0)==0x20002014 &&
              v.QuestionField(2,0)==(0x20000014u|topic) &&
              v.QuestionField(2,1)==0x20000259 && question=="\x16"+v.QuestionText(2,3)+"\x16" &&
              v.QuestionText(2,4)==choice && !v.QuestionField(2,5) && !v.QuestionField(2,6) &&
              v.QuestionField(3,0)==(again?0x20010014u:0u),"Guest invitation was not preserved");
        if(again) Check(v.QuestionField(3,1)==0x20000259 && !v.QuestionText(3,3).empty() &&
                        !v.QuestionText(3,4).empty() && !v.QuestionField(4,0),"Missing replacement question");
    }
};

void CheckGuestRevisit(gameplay::RoomTalkState& talk,const recovered::PackageView& font,unsigned actor,
                       GuestQuiz* quiz=nullptr,GuestBloodQuestion* blood=nullptr,GuestDelivery* delivery=nullptr,
                       GuestBirthday* birthday=nullptr,GuestNote* note=nullptr,
                       GuestInvitation* invitation=nullptr,Invite invite=Invite::expire) {
    const bool await_player=invite!=Invite::expire,teach=invite==Invite::lesson;
    const bool repeat=birthday && birthday->visit==GuestBirthday::Visit::repeat;
    const unsigned priorVisits=talk.vocabulary().FieldInt(601,20);
    const bool relationship=talk.vocabulary().QuestionField(0,0)==0x20020014;
    const bool knownPair=relationship && (talk.vocabulary().FieldInt(601,8)&0x20);
    Check(int(quiz!=nullptr)+int(blood!=nullptr)+int(delivery!=nullptr)+int(repeat)+int(invitation!=nullptr)<=1 &&
          (!birthday || blood || repeat) &&
          (!note || (!invitation && !birthday && !delivery && !blood && (bool(note->fallback)==(quiz!=nullptr)))),
          "Conflicting guest questions");
    constexpr unsigned entry[]{0xc7a8,0xd2c3,0xc688,0xd53d,0xd127};
    std::vector<std::pair<unsigned,unsigned>> menus{
        {3,0},{3,1},{2,1},{(quiz || invitation)?4u:3u,0}
    };
    if(teach) {
        menus.back().second=1;
        menus.insert(menus.end(),{{19,12},{4,0},{2,0},{5,0}});
    } else if(delivery || repeat) {
        menus.back()={repeat?4u:3u,2u};
        menus.insert(menus.end(),{{3,2},{7,6}});
    } else if(blood) menus.insert(menus.end(),{{2,1},{6,blood->answer}});
    else if(invitation && invitation->again) menus.insert(menus.end(),{{2,1},{3,2},{2,1}});
    else if(invitation) menus.insert(menus.end(),{{2,1},{2,invitation->answer}});
    else if(!quiz) menus.insert(menus.end(),{{2,1},{8,7}});
    else if(quiz->empty) menus.insert(menus.end(),{{2,1},{3,2},{2,1}});
    else menus.emplace_back(3,quiz->answer);
    menus.insert(menus.end(),3,{2,1});
    if(note) {
        menus.at(menus.size()-3).second=note->reply/2;
        menus.at(menus.size()-2).second=note->reply%2;
    }
    if(birthday) menus.back().second=birthday->closing;
    const auto date=birthday?birthday->date:std::array<int32_t,5>{2026,11,19,12,quiz?15:10};
    talk.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(date)));
    Check(talk.BeginFriendsIntroduction(),"Missing next guest invitation");
    unsigned questions=0,updates=0,last=0,lines=0,resumed=0;
    bool called=false,selected=false,prompt=false,picked=false,editor=false;
    for(unsigned tick=0;tick<15000 && !talk.finished();++tick) {
        if(auto bound=talk.random_requested()) {
            unsigned choice=0;
            if(!delivery && !repeat && !teach && questions==4 && !picked) {
                if(!prompt || *bound!=(invitation?6u:quiz?5u:blood?7u:knownPair?3u:4u))
                    throw std::runtime_error("Guest automatic topic list after "+std::to_string(priorVisits)+
                        " visits has "+std::to_string(*bound)+" entries, last message "+std::to_string(last));
                picked=true;
                if(quiz) choice=quiz->odd?4:3;
                if(blood || (relationship && !knownPair)) choice=1;
                if(invitation) choice=2;
            } else if(quiz) choice=quiz->Choose(talk,actor,*bound);
            else if(invitation) choice=invitation->Choose(talk,actor,*bound);
            if(note && note->fallback) choice=note->fallback->Choose(talk,actor,*bound,choice);
            talk.SupplyRandom(choice);
        }
        if(talk.TakeVisitorContact()) {
            Check(questions==std::size(menus),"Guest left before the last answer");
            ++updates;
        }
        if(updates && talk.waiting_for_introduction()) {
            if(await_player) {
                Check(teach==editor && selected && updates==1 && questions==std::size(menus) && talk.vocabulary().FieldInt(601,20)==2,
                      "Returning visitor failed to leave an invitation for the player");
                return;
            }
            ++resumed;
        }
        if(talk.visible() && talk.message_revealed() && last!=talk.message_pc()) {
            last=talk.message_pc();
            if(delivery) delivery->Observe(talk,actor,last,questions,font);
            if(quiz) quiz->Response(actor,last);
            if(blood) blood->Response(actor,last);
            if(birthday) birthday->Observe(talk,actor,last,questions);
            if(note) note->Observe(talk,actor,last);
            if(invitation) invitation->Observe(talk,actor,last);
            if(!delivery && last==entry[actor]+8) {
                Check(questions==4 && !prompt,"Guest prompt out of order");
                prompt=true;
            }
            ++lines;
        }
        if(talk.word_entry_requested()) {
            Check(teach && !editor && questions==4,"Unexpected editor on the return visit");
            const std::string spelling="\x82\xcd\x82\xc8";
            talk.FinishWordEntry(spelling,spelling);
            editor=true;
            continue;
        }
        if(talk.choosing_visitor()) {
            Check(questions==2 && !selected,"Missing visitor selection");
            talk.FinishVisitorChoice(601);
            selected=true;
            continue;
        }
        unsigned button=0;
        if(talk.answer_interactive()) {
            Check(questions<std::size(menus),"Unexpected extra guest choice");
            const auto [count,index]=menus[questions];
            if(note) {
                if(questions+3==menus.size()) Check(note->seen.size()==2,"Missing first guest remark prompt");
                if(questions+2==menus.size()) Check(note->seen.size()==4,"Missing guest promise");
            }
            Check(talk.answer_options().size()==count && !talk.answer_options().at(index).empty(),
                  "Wrong menu on the return visit");
            button=talk.answer_cursor()==index?0x2000:0x40;
            if(quiz && !quiz->empty && questions==4 && button==0x2000) quiz->Inspect(talk,actor);
            if(blood && questions==5 && button==0x2000) blood->Inspect(talk,actor,last);
            if(invitation && (questions==4 || questions==5) && button==0x2000)
                invitation->Inspect(talk,actor,questions);
            if(birthday && questions==8 && button==0x2000) birthday->Choose(talk,actor);
        }
        const auto open=talk.TakeScheduledNavigation();
        const bool request=!called && open && *open;
        talk.TakeFriendsBanner();
        talk.Step(button,true,true,&font,false,request);
        if(button==0x2000) {
            Check(talk.answer_closing() && talk.last_answer()==int(menus[questions].second+1),
                  "Missing guest answer on return");
            ++questions;
        }
        if(button) talk.Step(0,true,true,&font);
        if(request) {
            Check(talk.TakeIntroductionReturn() && talk.BeginFriendsIntroduction(),"Missing returning guest");
            called=true;
        }
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Missing operation "+std::to_string(*pc));
    }
    const auto& vocab=talk.vocabulary();
    const auto card=vocab.FriendCard(601).children;
    Check(talk.finished() && talk.ordinary_source_return() && called && selected &&
          (repeat || delivery || (prompt && picked)) &&
          updates==1 && resumed>=3600 && questions==std::size(menus) && lines>=16,
          "Incomplete guest return");
    if(delivery) return delivery->Verify(vocab,actor);
    if(birthday) birthday->Verify(vocab,actor);
    if(repeat) return;
    if(blood) return blood->Verify(vocab,birthday && birthday->marked());
    if(invitation) return invitation->Verify(vocab);
    Check(card.size()==30 && card[1].text=="A" && card[20].word==(0x20000000u+(quiz?quiz->visit:2u)) &&
          card[29].word==(relationship?0x20000050u:0x20000018u) &&
          vocab.QuestionField(0,0)==(relationship?0x20020014u:0x20004014u) && vocab.QuestionField(1,0)==0x20002014 &&
          vocab.QuestionField(1,1)==0x20000259 && !vocab.QuestionText(1,4).empty() &&
          vocab.QuestionField(2,0)==(quiz && quiz->empty?0x20010014u:0u),
          "Wrong guest or question history on return");
    if(quiz) {
        Check(quiz->draws==(quiz->odd?2u:3u)+unsigned(!quiz->empty) &&
              quiz->lookups==(quiz->grouped ? quiz->selected.size() : quiz->empty?0u:3u) &&
              quiz->question==!quiz->empty &&
              quiz->reply==quiz->question,"Missing quiz resolution");
    }
}

// Start with two answers from the same guest. Opening the request picker
// shows one report first. Select the other question from the six choices.
void CheckRememberedReply(gameplay::RoomTalkState prior,const recovered::PackageView& font,unsigned actor,
                          unsigned initial,const gameplay::RoomScriptVisits& trace,
                          const gameplay::ColdRoomActor* usagi=nullptr) {
    CheckGuestRevisit(prior,font,actor);
    if(usagi) {
        // After the second visit Usagi mentions the guest in an ordinary
        // contact. This is what puts a tagged time in field 6. Selecting
        // the card in the notebook later bypasses another random lookup.
        auto& v=prior.vocabulary();
        v.BeginConversation();
        const auto stamp=v.FriendCard(601).children.at(6).word;
        Check(actor==2 && stamp>>28==2 && v.MatchesPredicate(601,0x78c2,1),
              "Missing local visitor before Usagi's greeting");
        TopicProbe probe;
        probe.draws[0x935c]={100,25};
        Paths paths{Draws::zero,false,false};
        Counts counts;
        auto next=std::make_unique<ReturnedVisit>();
        RunPath(std::move(prior),*usagi,font,2,490,71,0x4738d,paths,{},counts,nullptr,next.get(),&probe);
        prior=std::move(next->talk);
        Check(counts.direct==1 && probe.operands.at(0x474df).at(0).row==601 &&
              prior.vocabulary().FriendCard(601).children.at(6).word==(stamp|0x10000000u),
              "Usagi did not record the last use of the guest name");
    }
    const auto& original=prior.vocabulary();
    Check(original.QuestionField(0,0)==0x20020014 && original.QuestionField(1,0)==0x20002014,
          "Missing relationship and opinion before asking again");
    const auto saved=original.QuestionText(0,4);
    Check(!saved.empty(),"Missing guest answer for a repeat request");
    for(bool replace:{false,true}) {
        auto visit=prior;
        auto& words=visit.vocabulary();
        words.RestoreSaveTables(original.DictionarySaveTable(),original.QuestionSaveTable());
        // The same guest and saved replies are present on both sides
        // of the two-hour boundary. The replace decision comes later.
        unsigned greetings=0;
        if(usagi) {
            const auto stamp=words.FriendCard(601).children.at(6).word;
            Check(stamp>>28==3,"Guest lookup time lost on restore");
            visit.SetCalendarMinute((stamp&0x0fffffffu)+119u+unsigned(replace));
        }
        Check(visit.BeginFriendsIntroduction(),"Missing question picker for returning guest");
        constexpr unsigned recall[][3]{
            {0xc94c,0xc97a,0xc998},{0xd471,0xd49d,0xd4bb},{0xc858,0xc884,0xc8a2},
            {0xd6cf,0xd6fb,0xd722},{0xd2da,0xd308,0xd325}
        };
        constexpr unsigned decision[]{0x1042f,0x10f81,0x10377,0x111f4,0x10de5};
        constexpr unsigned accepted[]{0xc9f3,0xd520,0xc8fd,0xd78d,0xd388};
        constexpr unsigned draw[]{0xa69c,0xb17a,0xa5d8,0xb2d3,0xafa4};
        const auto mark=trace.program.size();
        // Identify the local guest, answer the preference and name questions,
        // acknowledge the opinion, then ask about the saved relationship.
        const unsigned counts[]{3,3,2,5,7,2,6,2,6,3};
        const unsigned choices[]{1,1,0,0,0,0,3,unsigned(replace),0,2};
        unsigned memory=0;
        unsigned questions=0,last=0;
        bool picked=false,reported=false,recalled=false,prepared=false;
        for(unsigned tick=0;tick<15000 && !visit.finished();++tick) {
            if(auto bound=visit.random_requested()) {
                const auto pause=talk_sweep::Observe(visit);
                if(pause.resume==draw[actor] && questions==5) {
                    Check(picked && !reported && *bound==2,"Missing the two answered questions");
                    visit.SupplyRandom(1);
                    reported=true;
                } else visit.SupplyRandom(0);
            }
            if(visit.choosing_visitor()) {
                Check(!picked && questions==2,"Unexpected guest choice");
                visit.FinishVisitorChoice(601);
                picked=true;
                continue;
            }
            if(visit.visible() && visit.message_revealed() && last!=visit.message_pc()) {
                last=visit.message_pc();
                if(usagi && (last==0xb9a6 || last==0xb9b7)) {
                    Check(picked && questions==2,"Greeting outside the selected guest report");
                    if(last==0xb9a6) {
                        const auto& pool=talk_sweep::ReadSpeech(visit).pool;
                        const auto& phrase=pool.at(replace?0x9159:0x9eb2);
                        Check(!greetings && !phrase.empty() && pool.at(0x9159)!=pool.at(0x9eb2) &&
                              visit.text().find(phrase)==0,"Wrong Usagi greeting for elapsed hours");
                    } else {
                        const auto& ops=visit.message_word_operands();
                        Check(greetings==1 && ops.size()==1 && ops.front().row==601 &&
                              visit.text().find(words.DisplayName(601))!=std::string::npos,
                              "Usagi did not identify the selected visitor after the greeting");
                    }
                    ++greetings;
                }
                if(questions==7) {
                    Check(memory<3 && last==recall[actor][memory],"Wrong order of remembered replies");
                    ++memory;
                }
                if(last==recall[actor][1]) {
                    Check(!recalled && visit.text().find(saved)!=std::string::npos,"Wrong previous answer");
                    recalled=true;
                }
                if(last==accepted[actor]) {
                    Check(questions==8 && !prepared && replace,"Unexpected repeated question");
                    prepared=true;
                }
            }
            unsigned button=0;
            if(visit.answer_interactive()) {
                const auto n=visit.answer_options().size();
                if(questions>=std::size(counts) || n!=counts[questions]) {
                    std::cout<<"Question menu "<<questions<<" actual "<<n<<" last "<<last<<" flags "
                             <<words.QuestionField(0,0)<<" "<<words.QuestionField(1,0)<<std::endl;
                    throw std::runtime_error("Wrong question history menu");
                }
                if(questions==6)
                    Check(reported && words.QuestionField(0,0)==0x20020014 && !words.QuestionField(1,0),
                          "Picker consumed the wrong saved question");
                if(questions==7)
                    Check(recalled && memory==3 && !words.QuestionField(0,0) &&
                          talk_sweep::Observe(visit).resume==decision[actor] &&
                          visit.answer_options().front()!=visit.answer_options().back(),
                          "Old reply remained or the repeat menu did not open");
                button=visit.answer_cursor()==choices[questions]?0x2000:0x40;
            }
            visit.TakeFriendsBanner();
            visit.Step(button,true,true,&font);
            if(button==0x2000) {
                Check(visit.last_answer()==int(choices[questions]+1),"Lost repeated question choice");
                ++questions;
                visit.Step(0,true,true,&font);
            }
            if(!visit.error().empty()) throw std::runtime_error(visit.error());
            if(auto pc=visit.ordinary_frontier()) throw std::runtime_error("Repeat request stopped at "+std::to_string(*pc));
        }
        Check(visit.finished() && visit.ordinary_source_return() && questions==10 && picked && reported &&
              recalled && prepared==replace,"Incomplete guest request");
        unsigned branches=0;
        for(auto i=mark;i<trace.program.size();++i) {
            const auto& d=trace.program[i];
            if(d.site!=decision[actor]+4) continue;
            using Result=gameplay::RoomScriptVisits::Outcome;
            Check(d.opcode==0x11 && d.outcome==(replace?Result::jump:Result::fallthrough),
                  "Wrong branch for asking the guest again");
            ++branches;
        }
        Check(branches==1,"Missing or repeated guest confirmation");
        const auto restored=original.WithSaveTables(words.DictionarySaveTable(),words.QuestionSaveTable());
        Check(restored.QuestionField(0,0)==(replace?0x20220002u:0u) &&
              restored.QuestionField(0,1)==(replace?0x20000259u:0u) &&
              restored.QuestionText(0,4).empty() && !restored.QuestionField(1,0) &&
              !restored.QuestionField(2,0) && restored.FieldInt(601,29)==0x50 &&
              restored.FieldInt(601,20)==2,"Unexpected pending guest request after restore");
        if(usagi) {
            using Outcome=gameplay::RoomScriptVisits::Outcome;
            auto next=mark;
            const auto expect=[&](unsigned site,unsigned op) -> const gameplay::RoomScriptVisits::Dispatch& {
                while(next<trace.program.size() && trace.program[next].site!=site) ++next;
                Check(next<trace.program.size() && trace.program[next].opcode==op,"Missing timed guest command");
                return trace.program[next++];
            };
            Check(greetings==2 && expect(0x1c8d,0x11).outcome==Outcome::jump &&
                  expect(0x1c9e,0x11).outcome==Outcome::jump,"Guest time tag check failed");
            expect(0x1cae,0xe1);
            expect(0x1cb1,0xd1);
            expect(0x1cb7,0x31);
            const auto edge=replace?Outcome::jump:Outcome::fallthrough;
            Check(expect(0x10995,0x11).outcome==edge && expect(0xb97d,0x11).outcome==edge,
                  "Wrong elapsed-hour or greeting branch");
            expect(replace?0xb990:0xb984,0x88);
            expect(0xb9cf,0x31);
            Check(next<trace.program.size() && trace.program[next].site==0x109da,
                  "Guest greeting did not return to its caller");
            continue;
        }
        std::cout<<"Known reply actor "<<actor<<" initial "<<initial<<" replace "<<replace
                 <<" recalled "<<memory<<" pending "<<unsigned(replace)<<" restored 1"<<std::endl;
    }
}

void CheckGuestInvitations(const gameplay::RoomTalkState& prior,const recovered::PackageView& font,unsigned actor,
                           const gameplay::RoomScriptVisits& trace) {
    // The automatic list gains its invitation only after five visits.
    auto guest=prior;
    Check(guest.vocabulary().FieldInt(601,20)==2,"Invitations need the guest from visit two");
    for(unsigned round=3;round<=5;++round) {
        GuestQuiz quiz{false,0,0};
        quiz.visit=round;
        CheckGuestRevisit(guest,font,actor,&quiz);
        Check(guest.vocabulary().FieldInt(601,20)==int(round),"Missed visit before invitation");
    }
    for(unsigned type=0;type<3;++type) for(unsigned answer=0;answer<2;++answer) {
        auto visit=guest;
        GuestInvitation invite{type,answer};
        const auto before=trace.program.size();
        CheckGuestRevisit(visit,font,actor,nullptr,nullptr,nullptr,nullptr,nullptr,&invite);
        invite.VerifyRoute(trace,before,actor);
        const auto& v=visit.vocabulary();
        visit.vocabulary()=prior.vocabulary().WithSaveTables(v.DictionarySaveTable(),v.QuestionSaveTable());
        invite.Verify(v);
        std::cout<<"Guest invitation actor "<<actor<<" subject "<<type<<" visit 6 word "<<invite.row
                 <<" answer "<<answer<<" return 1 restored 1"<<std::endl;
        const int earlier=v.FieldInt(invite.row,4);
        const auto next=trace.program.size();
        GuestInvitation repeat{type,answer,true};
        repeat.question=invite.question;
        repeat.choice=invite.choice;
        CheckGuestRevisit(visit,font,actor,nullptr,nullptr,nullptr,nullptr,nullptr,&repeat);
        repeat.VerifyRoute(trace,next,actor);
        Check(v.FieldInt(invite.row,4)==earlier+1,"The old invitation used a different word");
        repeat.Verify(prior.vocabulary().WithSaveTables(v.DictionarySaveTable(),v.QuestionSaveTable()));
        std::cout<<"Guest repeat actor "<<actor<<" subject "<<type<<" visit 7 word "<<invite.row
                 <<" answer "<<answer<<" offered 0 alternative 1 restored 1"<<std::endl;
    }
}

void CheckGuestNotes(const gameplay::RoomTalkState& guest,const gameplay::ColdRoomActor& body,
                     const recovered::PackageView& font,unsigned actor,const gameplay::RoomScriptVisits& trace) {
    constexpr unsigned size[]{1057,512,490,512,547};
    constexpr unsigned rank[]{239,437,156,120,439};
    constexpr unsigned topic[]{0x61f5e,0x1f007,0x3e502,0x46089,0x1f795};
    Check(GuestNote::Notes(guest).empty(),"A new guest already had a private remark");
    Paths paths{Draws::zero,false,false};
    Counts counts;
    ReturnedVisit next;
    auto room=guest;
    auto host=body;
    TopicProbe probe;
    if(actor==2) {
        const auto word=capacity_test::Word(1);
        capacity_test::Lesson(room,host,font,1,163,false,1,nullptr,word);
        probe.entries={word};
    }
    RunPath(std::move(room),std::move(host),font,actor,size[actor],rank[actor],topic[actor],
            paths,{},counts,nullptr,&next,actor==2?&probe:nullptr);
    const auto notes=GuestNote::Notes(next.talk);
    Check(counts.direct==1 && notes.size()==1,"Ordinary topic did not leave one private remark");
    const auto full=next.talk.ContactHistoryTables();
    const auto flags=next.talk.ProgressFlagWords();
    for(unsigned reply=0;reply<4;++reply) {
        auto visit=next.talk;
        // Restore from the exported contact tables. The same resident's
        // earlier empty state makes a no-op restore fail this round trip.
        visit.RestoreContactHistory(guest.ContactHistoryTables(),guest.ProgressFlagWords());
        Check(GuestNote::Notes(visit).empty(),"Wrong starting notebook for the second visit");
        visit.RestoreContactHistory(full,flags);
        Check(GuestNote::Notes(visit)==notes,"Restoring the private remark changed its contents");
        GuestNote note{notes.front(),reply};
        CheckGuestRevisit(visit,font,actor,nullptr,nullptr,nullptr,nullptr,&note);
        Check(note.seen.size()==4 && GuestNote::Notes(visit).empty(),"Private remark did not finish");
        const auto empty=visit.ContactHistoryTables();
        const auto after=visit.ProgressFlagWords();
        visit.RestoreContactHistory(full,flags);
        Check(GuestNote::Notes(visit)==notes,"Could not reload the earlier remark");
        visit.RestoreContactHistory(empty,after);
        Check(GuestNote::Notes(visit).empty(),"Consumed remark returned after restore");
        // Replay the third visit independently from the consumed notebook.
        for(unsigned option=0;option<9;++option) for(unsigned roll:{24u,25u}) {
            unsigned pool=0,entry=0,first=0,last=0,lines=0,contacts=0,names=0;
            for(unsigned rank=0;!rank || rank<pool;++rank) {
                auto third=std::make_unique<gameplay::RoomTalkState>(visit);
                GuestQuiz quiz{false,0,0};
                const auto& words=third->vocabulary();
                quiz.Plan(GuestPools(words),words,0);
                VisitorRemark remark{option,roll,rank};
                GuestNote again{notes.front(),reply,{},&remark};
                const auto start=trace.program.size();
                CheckGuestRevisit(*third,font,actor,&quiz,nullptr,nullptr,nullptr,&again);
                Check(again.seen.size()==4 && GuestNote::Notes(*third).empty(),"Missing third-visit fallback");
                remark.Verify(trace,start,actor);
                contacts=unsigned(words.FieldInt(601,20));
                lines=unsigned(again.seen.size());
                Check(contacts==3,"Guest visit counter changed");
                if(!rank) {
                    pool=remark.pool;
                    entry=remark.procedure;
                    first=remark.row;
                } else Check(remark.pool==pool && remark.procedure==entry && last<remark.row,
                             "Guest word ranks changed order");
                last=remark.row;
                if(remark.alternate) ++names;
            }
            std::cout<<"Guest phrase actor "<<actor<<" option "<<option<<" reply "<<reply+1
                     <<" roll "<<roll<<" entry "<<entry<<" pool "<<pool<<" first "<<first
                     <<" last "<<last<<" names "<<names<<" lines "<<lines<<" contact "<<contacts<<std::endl;
            if(option==0 && roll==24)
                std::cout<<"Private remark actor "<<actor<<" topic "<<topic[actor]<<" reply "<<reply+1
                         <<" messages "<<note.seen.size()<<" remaining 0 third "<<lines
                         <<" repeats 0"<<std::endl;
        }
    }
}

void CheckGuestQuizzes(const gameplay::RoomTalkState& guest,const recovered::PackageView& font,unsigned actor) {
    unsigned yes=0,no=0,skips=0;
    for(bool odd:{false,true}) {
        GuestQuiz::Options labels;
        for(unsigned order=0;order<3;++order) {
            if(order) std::swap(labels[order-1],labels[order]);
            for(unsigned answer=0;answer<3;++answer) {
                auto copy=guest;
                GuestQuiz quiz{odd,order,answer};
                quiz.expected=labels;
                CheckGuestRevisit(copy,font,actor,&quiz);
                labels=quiz.expected;
                if(answer==order) ++yes;
                else ++no;
            }
        }
        auto copy=guest;
        GuestQuiz empty{odd,0,0,true};
        CheckGuestRevisit(copy,font,actor,&empty);
        ++skips;
    }
    std::cout<<"Guest quizzes actor "<<actor<<" row 601 modes 2 correct "<<yes<<" wrong "<<no
             <<" declined "<<skips<<std::endl;
    const GuestPools pools(guest.vocabulary());
    unsigned questions=0,lookups=0;
    std::array<unsigned,4> lengths{};
    for (unsigned group=0; group<17; ++group) for (bool odd:{false,true}) {
        auto copy=guest;
        GuestQuiz quiz{odd,group%3,(group+unsigned(odd))%3};
        quiz.Plan(pools,copy.vocabulary(),group);
        try {
            CheckGuestRevisit(copy,font,actor,&quiz);
            for (unsigned i=0; i<quiz.selected.size(); ++i)
                Check(copy.vocabulary().FieldInt(quiz.selected[i],4)==quiz.uses[i]+1,
                      "Guest quiz marked a different word");
        } catch (const std::exception& e) {
            std::cerr<<"Guest quiz actor "<<actor<<" subject "<<group<<" odd "<<odd
                     <<" expected "<<quiz.selected.size()<<" draws "<<quiz.draws
                     <<" lookups "<<quiz.lookups<<" problem "<<e.what()<<std::endl;
            throw;
        }
        ++lengths.at(quiz.lookups);
        lookups+=quiz.lookups;
        questions+=quiz.question;
    }
    std::cout<<"Guest quiz categories actor "<<actor<<" groups 17 returned 34 questions "<<questions
             <<" lookups "<<lookups<<" lengths";
    for (auto length:lengths) std::cout<<' '<<length;
    std::cout<<std::endl;
}

// The first-day room has no eligible names in category zero. Start from the
// actual second visit and teach two names with the regular lesson editor.
// Each quiz below takes a fresh copy at the current lesson count.
void CheckNameQuizzes(gameplay::RoomTalkState guest,gameplay::ColdRoomActor body,
                      const recovered::PackageView& font,unsigned actor) {
    Check(GuestPools(guest.vocabulary()).groups[0].empty(),"The guest room already has names");
    unsigned lessons=0,questions=0,missing=0,uses=0,shown=0;
    for (unsigned learned=1; learned<=2; ++learned) {
        guest.SetCalendarMinute(recovered::CalendarScalar7C660(recovered::CalendarRecord689B8(
                                    {2026,11,19,12,10+int(learned)})));
        lessons+=capacity_test::Lesson(guest,body,font,learned,162+learned,false,1);
        const auto& words=guest.vocabulary();
        const GuestPools pools(words);
        Check(pools.groups[0].size()==learned && pools.groups[0].back()==162+learned &&
              guest.learned_word_serial()==learned,"Name lesson did not enter the guest quiz");
        for (bool odd:{false,true}) {
            const bool incomplete=odd && learned==1;
            GuestQuiz::Options labels;
            for (unsigned position=0; position<(incomplete?1u:3u); ++position) {
                if (position) std::swap(labels[position-1],labels[position]);
                for (unsigned answer=0; answer<(incomplete?1u:3u); ++answer) {
                    auto copy=guest;
                    GuestQuiz quiz{odd,position,answer};
                    quiz.Plan(pools,words,0);
                    Check(quiz.empty==incomplete && quiz.selected.at(odd?1:0)==163 &&
                          (!odd || incomplete || quiz.selected[2]==164),
                          "Unexpected word assignment in the guest quiz");
                    if (!odd) quiz.expected=labels;
                    CheckGuestRevisit(copy,font,actor,&quiz);
                    if (labels.empty()) labels=quiz.expected;
                    Check(labels==quiz.expected,"Changed options on a different quiz answer");
                    for (auto row:pools.groups[0]) {
                        const int count=int(std::count(quiz.selected.begin(),quiz.selected.end(),row));
                        Check(copy.vocabulary().FieldInt(row,4)==words.FieldInt(row,4)+count,
                              "Guest quiz consumed the wrong learned name");
                        uses+=count;
                    }
                    missing+=incomplete;
                    questions+=quiz.question;
                    shown+=odd && quiz.question;
                }
            }
        }
    }
    Check(questions==27 && shown==9 && missing==1 && uses==37,"Wrong number of quizzes after name lessons");
    std::cout<<"Guest quiz names actor "<<actor<<" lessons 2 answers "<<lessons<<" questions "<<questions
             <<" paired "<<shown<<" incomplete "<<missing<<" uses "<<uses<<std::endl;
}

struct VacantGuestRow {
    unsigned actor,slot;
    unsigned row() const { return 600+slot; }
    std::string occupied_name() const { return slot==99 ? "G98" : "G99"; }
};

struct KnownGuestWord { unsigned actor; bool retry; };

gameplay::RoomTalkState CheckGuestPlay(const gameplay::RoomTalkState& original,const recovered::PackageView& font,
                    const GuestTrial& test,GuestTotals& totals,const VacantGuestRow* opening=nullptr,
                    const KnownGuestWord* known=nullptr,Invite invite=Invite::expire) {
    const bool await_player=invite!=Invite::expire,second=invite==Invite::next;
    auto talk=original;
    if(second) {
        Check(await_player && talk.waiting_for_introduction(),"The invitation has already closed");
    } else {
        talk.SetOutingEnvironment(false,false,2,0);
        Check(talk.BeginFriendsIntroduction(),"Missing guest invitation");
    }
    // The invitation is already open for the second guest. Start at the identity menu.
    unsigned questions=second?1:0,editors=0,updates=0,last=0,lines=0,resumed=0;
    bool called=false,selected=false,picked_trait=false;
    const auto topic=test.topic;
    constexpr unsigned counts[]{6,8,4,4,3};
    std::vector<std::pair<unsigned,unsigned>> menus{
        {3,0},{2,0},{2,test.gender},{2,test.greeting},{counts[topic],test.ask_again?2:test.answer}
    };
    if(opening || (await_player && gameplay::CountIntroductionFriends(talk.vocabulary()))) menus.at(1).first=3;
    unsigned repeated=0;
    if(test.ask_again) menus.emplace_back(2,test.answer);
    const auto lesson=test.lesson;
    const bool accepting=lesson!=GuestLesson::none;
    const bool learned=accepting && lesson!=GuestLesson::cancel_word;
    const bool pending=learned && lesson!=GuestLesson::cancel_question && lesson!=GuestLesson::withdraw;
    const bool typed=lesson==GuestLesson::own;
    const bool revise=lesson==GuestLesson::rewrite;
    const std::string spelling=second?"\x82\xa9\x82\xbd":"\x82\xcd\x82\xc8";
    menus.emplace_back(2,accepting?0:1);
    unsigned prompted=0;
    if(known) menus.emplace_back(2,known->retry?0:1);
    if(learned) {
        menus.insert(menus.end(),{{19,12},{4,0},{2,0},{5,0}});
        unsigned ending=0;
        if(lesson==GuestLesson::cancel_question) ending=5;
        if(lesson>=GuestLesson::first && lesson<=GuestLesson::own)
            ending=unsigned(lesson)-unsigned(GuestLesson::first);
        menus.emplace_back(6,ending);
        if(ending!=5) menus.emplace_back(3,revise?1:lesson==GuestLesson::withdraw?2:0);
        if(revise) menus.insert(menus.end(),{{6,3},{3,0}});
    }
    std::string ending_text;
    menus.emplace_back(2,1); // Say goodbye.
    for(unsigned tick=0;tick<15000 && !talk.finished();++tick) {
        if(auto bound=talk.random_requested()) {
            unsigned draw=0;
            Check(*bound>0,"Empty guest draw");
            if(called && questions==3 && !selected) {
                Check(*bound==5,"Wrong eligible topic count");
                draw=topic;
                selected=true;
            } else if(called && questions==3 && topic==4 && !picked_trait) {
                Check(*bound==19,"Wrong unanswered player trait count");
                draw=test.trait;
                picked_trait=true;
            }
            talk.SupplyRandom(draw);
        }
        if(talk.TakeVisitorContact()) {
            Check(questions==menus.size(),"Visitor counted before farewell");
            ++updates;
        }
        if(updates && talk.waiting_for_introduction()) {
            if(await_player) {
                Check(updates==1 && called && selected && editors==1+unsigned(accepting) && questions==menus.size(),
                      "Guest did not reach the next visitor prompt");
                return talk;
            }
            ++resumed;
        }
        if(talk.visible() && talk.message_revealed() && last!=talk.message_pc()) {
            last=talk.message_pc();
            if(known && questions==6 && editors==2) {
                constexpr unsigned recognition[]{0x3fcf,0x3fce,0x4011,0x401b,0x3efd};
                constexpr unsigned prompt[]{0x418a,0x41c5,0x417a,0x406f,0x4052};
                if(last==recognition[known->actor]) {
                    Check(!prompted && talk.text().find(capacity_test::Word(1))!=std::string::npos,
                          "The resident did not say the previously learned word");
                    ++prompted;
                }
                if(last==prompt[known->actor]) {
                    Check(prompted==1,"Alternative requested before recognizing the duplicate");
                    ++prompted;
                }
            }
            if(opening && questions==2 && editors==1) {
                constexpr unsigned duplicate[][3]{{0xbcb3,0xbcd1,0},{0xc804,0xc824,0},{0xbbe4,0xbbf7,0xbc1e},
                                                 {0xc959,0xc977,0},{0xc60c,0xc61f,0xc649}};
                Check(repeated<3 && last==duplicate[opening->actor][repeated],"Missed a duplicate name warning");
                if(!repeated) Check(talk.text().find(opening->occupied_name())!=std::string::npos,
                                    "Wrong person in duplicate name warning");
                ++repeated;
            }
            ++lines;
        }
        unsigned button=0;
        if(talk.word_entry_requested()) {
            if(opening && !editors && questions==2) {
                const auto existing=opening->occupied_name();
                talk.FinishWordEntry(existing,existing);
            } else if(opening && editors==1 && questions==2) {
                const auto count=opening->actor==2 || opening->actor==4 ? 3u : 2u;
                Check(repeated==count && !talk.vocabulary().HasField(opening->row(),0),
                      "Duplicate filled the free row");
                talk.FinishWordEntry("A","A");
            } else if(!editors && questions==2) talk.FinishWordEntry(second?"B":"A",second?"B":"A");
            else if(editors==1 && accepting && questions==6) {
                if(known) talk.FinishWordEntry(capacity_test::Word(1),capacity_test::Word(1));
                else if(learned) talk.FinishWordEntry(spelling,spelling);
                else talk.FinishWordEntry("","");
            } else if(known && known->retry && editors==2 && questions==7) {
                Check(prompted==2,"A second editor opened before the retry prompt");
                if(learned) talk.FinishWordEntry(spelling,spelling);
                else talk.FinishWordEntry("","");
            } else if(editors==2 && typed && questions==11) talk.FinishWordEntry("B","B");
            else throw std::runtime_error("Unexpected editor in new guest topic");
            ++editors;
            continue;
        }
        if(talk.answer_interactive()) {
            Check(questions<menus.size(),"Unexpected extra guest choice");
            const auto [count,index]=menus[questions];
            Check(talk.answer_options().size()==count && !talk.answer_options().at(index).empty(),
                  "Wrong automatic question menu");
            button=talk.answer_cursor()==index?0x2000:0x40;
            if(button==0x2000 && count==6 && questions>=10 && index<4) ending_text=talk.answer_options().at(index);
        }
        const auto open=talk.TakeScheduledNavigation();
        const bool request=!called && open && *open;
        talk.TakeFriendsBanner();
        talk.Step(button,true,true,&font,false,request);
        if(button==0x2000) {
            Check(talk.answer_closing() && talk.last_answer()==int(menus[questions].second+1),
                  "Guest answer not accepted");
            ++questions;
        }
        if(button) talk.Step(0,true,true,&font);
        if(request) {
            Check(talk.TakeIntroductionReturn() && talk.BeginFriendsIntroduction(),"Missing guest return");
            called=true;
        }
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Missing operation "+std::to_string(*pc));
    }
    Check(talk.finished() && talk.ordinary_source_return() && called && selected && picked_trait==(topic==4) &&
          updates==1 && resumed>=3600 && questions==menus.size() &&
          editors==1+unsigned(accepting)+unsigned(typed)+unsigned(opening!=nullptr)+unsigned(known && known->retry) && lines>0,
          "Incomplete first visit");
    const auto& vocab=talk.vocabulary();
    const unsigned owner=opening ? opening->row() : 601u;
    const auto saved=vocab.FriendCard(owner);
    const auto& guest=saved.children;
    constexpr unsigned relation[]{4,12,16,32,1,1},status[]{256,32,64,128};
    constexpr unsigned flags[]{8,16,32,64,0},categories[]{0x4000,0x2000,0x8000,0x20000,0x10000};
    const auto link=topic==0?relation[test.answer]:topic==3 && test.answer==3?32u:0u;
    const auto rank=topic==2?status[test.answer]:0u;
    const unsigned opinion=topic==1?(test.answer+1)%8:0;
    const auto player=vocab.OwnFriendCard();
    const bool male=(player.children.at(9).word&1)!=0;
    const unsigned gender=(test.gender?1u:2u)|(male==bool(test.gender)?4u:8u);
    Check(guest.size()==30 && guest[1].text=="A" && guest[2].text=="A" &&
          guest[8].word==(0x20000002|link) && guest[9].word==(0x20000000|rank|gender) &&
          guest[20].word==0x20000001 && guest[27].word==(topic==1?0x20000000|opinion:0u) &&
          guest[29].word==(flags[topic]?0x20000000|flags[topic]:0u),"Wrong guest card");
    Check(vocab.QuestionField(0,0)==(0x20000014|categories[topic]) &&
          vocab.QuestionField(0,1)==0x20000000u+owner && !vocab.QuestionText(0,3).empty() &&
          !vocab.QuestionText(0,4).empty() &&
          (vocab.QuestionField(1,0)!=0)==pending,"Wrong guest answer");
    if(accepting) {
        const auto restored=original.vocabulary().WithSaveTables(vocab.DictionarySaveTable(),vocab.QuestionSaveTable());
        const unsigned row=known?164:163;
        if(known) {
            const auto& original_words=original.vocabulary();
            Check(prompted==2 && restored.FieldText(163,1)==original_words.FieldText(163,1) &&
                  restored.FieldText(163,2)==original_words.FieldText(163,2) && !restored.HasField(163,16) &&
                  !restored.HasField(165,1),"A guest claimed or replaced the original word");
            for(int field:{0,7,8})
                Check(restored.FieldInt(163,field)==original_words.FieldInt(163,field),"Duplicate changed the word type");
        }
        Check(talk.learned_word_serial()==original.learned_word_serial()+unsigned(learned) &&
              !restored.QuestionField(2,0) && restored.player_saying()==original.vocabulary().player_saying(),
              "Visitor wrote an extra word, question or player saying");
        if(learned) {
            Check(talk.learned_word_row()==row && restored.FieldText(row,1)==spelling &&
                  restored.FieldText(row,2)==spelling && restored.FieldInt(row,16)==601 &&
                  (restored.FieldInt(row,0)&65)==64 && restored.FieldText(601,26)==spelling &&
                  restored.FieldText(601,28)==spelling,"Lesson lost the word or the visitor who taught it");
        } else {
            Check(!restored.HasField(row,1) && !restored.HasField(601,26) && !restored.HasField(601,28),
                  "Canceled lesson changed the word or guest card");
        }
        if(pending) {
            const auto& ending=restored.QuestionText(1,5);
            Check(restored.QuestionField(1,0)==0x20200104 && restored.QuestionField(1,1)==0x20000259 &&
                  restored.QuestionText(1,3)==spelling && !restored.QuestionField(1,4) &&
                  !ending.empty() && (typed?ending=="B":
                    (ending_text.find("\x16"+spelling+"\x16")==0 &&
                     ending_text.find("\x16"+ending+"\x16")!=std::string::npos)) &&
                  !restored.QuestionField(1,6),"Visitor lost a question about the new word");
        } else Check(!restored.QuestionField(1,0),"A withdrawn question survived restoration");
        totals.words+=unsigned(learned);
        if(restored.QuestionField(1,0)) ++totals.questions;
        else ++totals.canceled;
    }
    const auto bit=topic==4?1u<<(test.trait<3?test.trait:test.trait+3):0u;
    Check(unsigned(vocab.FieldInt(600,15))==bit && unsigned(vocab.FieldInt(600,14))==(test.answer?0u:bit),
          "Wrong player trait after guest answer");
    ++totals.visits;
    totals.answers+=questions;
    totals.messages+=lines;
    totals.contacts+=updates;
    totals.retries+=test.ask_again;
    totals.trait_draws+=picked_trait;
    return talk;
}

static auto VisitingCard(const std::filesystem::path& media,unsigned sender,
                         const std::string& guest,std::uint32_t id) {
    gameplay::ProfileText nickname,name,phone;
    Check(nickname.Assign("POKE") && name.Assign(guest),"Invalid visiting profile");
    gameplay::RoomVocabulary peer;
    const auto profile=gameplay::AdoptProfile(sender,nickname,name,2,1980,1,1,1,phone,{0,0,0,12,19,11,2026});
    std::string error;
    if(!peer.Load(media,profile,error)) throw std::runtime_error(error);
    recovered::RngNativeOwner rng;
    rng.ApplyInitializerTimeT32(168,1,"Visiting profile");
    peer.SetCalendarMinute(14140079);
    peer.StartActorScript(rng.NextC3234(),&rng);
    return peer.OfferFriendCard(false,id);
}

static gameplay::RoomTalkState ReceivedCardFrom(const gameplay::RoomTalkState& original,
                                                 const std::filesystem::path& media,unsigned sender) {
    auto talk=original;
    Check(talk.vocabulary().ReceiveFriendCard(VisitingCard(media,sender,"MINA",0x8001000u))==601,
          "Guest card not received");
    return talk;
}

static void GuestNotebookLimit(gameplay::RoomTalkState full,const recovered::PackageView& font,
                               const std::filesystem::path& media,unsigned actor) {
    auto& book=full.vocabulary();
    for(unsigned i=1;i<=99;++i) {
        const auto card=VisitingCard(media,(actor+1)%5,"G"+std::to_string(i),0x8001000+i);
        Check(book.ReceiveFriendCard(card)==600+i,"Friend book filled out of order");
    }
    const auto extra=VisitingCard(media,(actor+1)%5,"EXTRA",0x8002000);
    Check(!book.FriendCardSlot(extra),"A full friend book offered an extra slot");
    // Each new conversation clears bit 1 in field 11, including blank
    // rows. Account for tagged zero without skipping any of the 700 rows.
    auto expected=book.DictionarySaveTable();
    auto& rows=expected.children.at(0);
    Check(rows.children.size()==700,"Wrong joined book size");
    for(auto& row:rows.children) {
        auto& flags=row.children.at(0).children.at(11).word;
        flags=0x20000000u | (flags&0x0ffffffdu);
    }
    const auto before=gameplay::EncodeKscSaveGraph(rows);
    constexpr unsigned notice[][3]{{0xbe15,0xbe46,0xbe77},{0xc931,0xc962,0xc98f},
                                   {0xbd0e,0xbd38,0xbd68},{0xca7f,0xcaac,0xcadc},{0xc759,0xc782,0xc7b2}};
    constexpr unsigned rejected[][5]{{0xbd53,0xbd69,0xbdac,0xbdc1,0xbdf6},{0xc87c,0xc88f,0xc8cc,0xc8e5,0xc8f8},
                                     {0xbc6d,0xbc83,0xbcc4,0xbcd9,0},{0xc9c7,0xc9da,0xca17,0xca36,0xca4b},
                                     {0xc69e,0xc6b7,0xc6f3,0xc70e,0xc723}};
    for(bool proceed:{false,true}) {
        auto talk=full;
        Check(talk.BeginFriendsIntroduction(),"Missing full book introduction");
        unsigned questions=0,last=0,updates=0,resumed=0;
        bool called=false;
        unsigned warned=0,blocked=0;
        for(unsigned tick=0;tick<15000 && !talk.finished();++tick) {
            if(auto bound=talk.random_requested()) {
                Check(*bound>0,"Empty full book draw");
                talk.SupplyRandom(0);
            }
            if(talk.TakeVisitorContact()) ++updates;
            if(talk.waiting_for_introduction()) ++resumed;
            if(talk.visible() && talk.message_revealed() && last!=talk.message_pc()) {
                last=talk.message_pc();
                if(!questions) {
                    Check(warned<3 && notice[actor][warned]==last,"Wrong full notebook notice");
                    ++warned;
                } else if(questions==3) {
                    Check(blocked<5 && rejected[actor][blocked]==last,"Unexpected full book response");
                    ++blocked;
                }
            }
            Check(!talk.word_entry_requested() && !talk.choosing_visitor(),"Unexpected full book editor");
            unsigned button=0;
            if(talk.answer_interactive()) {
                Check(questions<3 && talk.answer_options().size()==(questions?3u:2u),"Unexpected full book menu");
                button=talk.answer_cursor()==unsigned(!proceed) ? 0x2000 : 0x40;
            }
            const auto open=talk.TakeScheduledNavigation();
            const bool request=!called && open && *open;
            talk.TakeFriendsBanner();
            talk.Step(button,true,true,&font,false,request);
            if(button==0x2000) {
                Check(talk.answer_closing() && talk.last_answer()==(proceed?1:2),"Wrong full book choice");
                ++questions;
            }
            if(button) talk.Step(0,true,true,&font);
            if(request) {
                Check(talk.TakeIntroductionReturn() && talk.BeginFriendsIntroduction(),"Missing full book guest");
                called=true;
            }
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Missing full book response "+std::to_string(*pc));
        }
        const auto& current=talk.vocabulary();
        Check(talk.finished() && !talk.ordinary_active() && talk.ordinary_source_return() &&
              !updates && called==proceed && warned==3 && questions==(proceed?3u:1u) &&
              blocked==(proceed ? (actor==2?4u:5u) : 0u) && (proceed ? resumed>=3600 : !resumed),
              "Unfinished full book refusal or spurious guest");
        Check(!current.FriendCardSlot(extra) && before==gameplay::EncodeKscSaveGraph(current.DictionarySaveTable().children.at(0)),
              "A rejected introduction changed the dictionary");
        std::cout<<"Guest capacity actor "<<actor<<" proceed "<<proceed<<" friends 99 warnings "<<warned
                 <<" answers "<<questions<<" refusal "<<blocked<<" contacts "<<updates
                 <<" rows 700"<<std::endl;
    }
    for(const unsigned slot:{1u,50u,99u}) {
        auto available=full;
        const VacantGuestRow opening{actor,slot};
        Check(available.vocabulary().EraseFriendCard(slot) &&
              available.vocabulary().FriendCardSlot(extra)==opening.row(),"Wrong vacancy in the friend list");
        GuestTotals totals;
        auto after=CheckGuestPlay(available,font,{0,0,0,0,0,0},totals,&opening);
        const auto& current=after.vocabulary();
        Check(totals.contacts==1 && totals.visits==1 && totals.answers==7 &&
              !current.FriendCardSlot(extra),"Missing replacement visit");
        const auto restored=book.WithSaveTables(current.DictionarySaveTable(),current.QuestionSaveTable());
        Check(restored.FieldText(opening.row(),1)=="A" && !restored.HasField(opening.row(),19) &&
              restored.QuestionField(0,1)==0x20000000u+opening.row(),"Wrong owner after friend replacement");
        for(unsigned i=1;i<=99;++i) if(i!=slot) {
            const auto prior=rows.children.at(600+i).children.at(0);
            Check(gameplay::EncodeKscSaveGraph(prior)==gameplay::EncodeKscSaveGraph(restored.FriendCard(600+i)),
                  "Replacing a guest changed a neighboring card");
        }
        std::cout<<"Guest vacancy actor "<<actor<<" row "<<opening.row()<<" duplicate "<<(slot==99?698:699)
                 <<" entries 2 contacts "<<totals.contacts<<" neighbors 98"<<std::endl;
    }
}

static void CheckReceivedGuest(const gameplay::RoomTalkState& original,const recovered::PackageView& font,
                               const std::filesystem::path& media,unsigned actor) {
    auto guest=ReceivedCardFrom(original,media,(actor+1)%5);
    auto& prior=guest.vocabulary();
    Check(prior.FriendCard(601).children.at(24).word==0x20000001 && !prior.QuestionField(0,0),
          "Unexpected blood type or question on receipt");
    for(const auto [row,value]:{std::pair{600u,1}, {602u,2}, {601u,-1}, {601u,4}}) {
        const auto old=prior.FriendCard(row).children.at(24).word;
        bool rejected=false;
        try {prior.WriteNumber(row,24,value);}
        catch(const std::runtime_error&) {rejected=true;}
        Check(rejected && prior.FriendCard(row).children.at(24).word==old,
              "Blood type write changed a protected field");
    }
    for(unsigned i=0;i<6;++i) {
        auto talk=guest;
        GuestBloodQuestion question{i};
        CheckGuestRevisit(talk,font,actor,nullptr,&question);
        const auto& v=talk.vocabulary();
        const auto restored=original.vocabulary().WithSaveTables(v.DictionarySaveTable(),v.QuestionSaveTable());
        question.Verify(restored);
        const auto card=restored.FriendCard(601),source=prior.FriendCard(601);
        for(unsigned field=19;field<=29;++field) {
            if(field==20 || field==24 || field==29) continue;
            Check(card.children.at(field).word==source.children.at(field).word &&
                  card.children.at(field).text==source.children.at(field).text,
                  "Guest interview overwrote an unrelated field");
        }
    }
    std::cout<<"Guest blood actor "<<actor<<" row 601 choices 6 values 4 clear 1 retain 1 restores 6 rejected 4"<<std::endl;
    using Visit=GuestBirthday::Visit;
    unsigned total=0;
    for(GuestBirthday event: {GuestBirthday{{2026,12,31,23,59},Visit::outside,1},
                              GuestBirthday{{2027,1,1,0,0},Visit::first,0},
                              GuestBirthday{{2027,1,1,23,59},Visit::first,1},
                              GuestBirthday{{2027,1,2,0,0},Visit::outside,0}}) {
        auto talk=guest;
        GuestBloodQuestion question{0};
        CheckGuestRevisit(talk,font,actor,nullptr,&question,nullptr,&event);
        const auto& v=talk.vocabulary();
        talk.vocabulary()=original.vocabulary().WithSaveTables(v.DictionarySaveTable(),v.QuestionSaveTable());
        question.Verify(v,event.marked());
        event.Verify(v,actor);
        total+=unsigned(event.greetings.size());
        if(event.visit!=Visit::first || event.closing) continue;
        // A third visit now offers four topics. Cancel the question editor,
        // take the regular exit and verify that no new greeting played.
        GuestBirthday again{{2027,1,1,12,0},Visit::repeat,1};
        CheckGuestRevisit(talk,font,actor,nullptr,nullptr,nullptr,&again);
        again.Verify(original.vocabulary().WithSaveTables(v.DictionarySaveTable(),v.QuestionSaveTable()),actor);
    }
    std::cout<<"Guest birthday actor "<<actor<<" row 601 adjacent 2 greetings 2 lines "<<total
             <<" exits 5 repeats 1 duplicates 0 restores 5"<<std::endl;
}

// An existing word learned from a guest credits the person who taught
// it. Removing that card keeps the word and switches to the player's friend.
void GuestWordAgain(gameplay::RoomTalkState talk,gameplay::ColdRoomActor body,
                    const recovered::PackageView& font,unsigned actor,bool removed,unsigned answer) {
    constexpr unsigned named[]{0x47ee,0x47f6,0x4846,0x474b,0x470d};
    constexpr unsigned unnamed[]{0x4860,0x4865,0x48b6,0x47c3,0x4783};
    constexpr unsigned prompt[]{0x7755,0x77a0,0x77a2,0x772d,0x76ba};
    constexpr unsigned closing[]{0x7d5fa,0x5beec,0x9695,0xa60c,0x95a4};
    constexpr int opinions[]{0x84,0x42,0x21,0x108,0x210};
    auto& words=talk.vocabulary();
    const auto spelling=std::string(words.FieldText(163,1));
    const auto kind=words.FieldInt(163,7),detail=words.FieldInt(163,8);
    Check(words.FindWritten(spelling)==163 && words.FieldInt(163,16)==601 &&
          words.FieldText(601,1)=="A" && words.FieldInt(163,12)==4,"Guest lesson not recorded");
    if(removed) Check(words.EraseFriendCard(1) && !words.HasField(163,16),"Guest still owns the word");
    Check(talk.BeginTeaching() && !talk.BeginTeaching(),"Repeat guest lesson owner");
    unsigned editors=0,previous=0,answers=0,last=0,attribution=0;
    bool credit=false,friendless=false,opinion=false;
    for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
        if(!body.Advance()) throw std::runtime_error(body.error());
        if(auto bound=talk.random_requested()) {
            Check(*bound>0,"Empty guest lesson draw");
            talk.SupplyRandom(0);
        }
        if(talk.word_entry_requested()) {
            Check(++editors==1,"Unexpected second guest word editor");
            talk.FinishWordEntry(spelling,spelling);
        }
        if(talk.message_revealed() && talk.message_pc() && last!=talk.message_pc()) {
            last=talk.message_pc();
            if(last==named[actor]) {
                // Both branches end at the same line. Without the card,
                // the script substitutes "a friend of [the player]".
                Check(!credit && !opinion && (talk.text().find(words.FieldText(600,1))!=std::string::npos)==removed,
                      "Incorrect name in guest word history");
                credit=true;
            }
            if(last==unnamed[actor]+0x10) friendless=true;
            for(const auto& item:talk.message_word_operands()) {
                if(item.row==601) {
                    Check(!removed && credit && !opinion && item.field==1 && item.length==1 &&
                          talk.text().substr(item.offset,item.length)=="A","Incorrect guest attribution");
                    ++attribution;
                }
                if(last==prompt[actor] && item.row==163 && item.field==1 &&
                   talk.text().substr(item.offset,item.length)==spelling) opinion=true;
            }
        }
        unsigned button=0;
        if(talk.answer_interactive() && !previous) {
            Check(opinion && !answers && talk.answer_options().size()==5,"Missing opinion about the guest word");
            button=talk.answer_cursor()==answer ? 0x2000 : 0x40;
            answers+=button==0x2000;
        }
        talk.Step(button,true,body.command_ready(),&font);
        previous=button;
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Missing guest reply "+std::to_string(*pc));
        if(button==0x2000) Check(talk.last_answer()==int(answer+1),"Incorrect guest word answer");
        if(auto cmd=talk.actor_command()) Check(body.Request(*cmd),"Unsupported guest motion");
        body.SetMood(talk.mood());
    }
    Check(talk.finished() && !talk.ordinary_active() && talk.ordinary_source_return() &&
          editors==1 && answers==1 && credit && friendless==removed &&
          attribution==(removed?0u:2u) && last==closing[actor],"No return from the guest word");
    Check(talk.learned_word_serial()==1 && !words.HasField(164,0) && words.FindWritten(spelling)==163 &&
          words.FieldText(163,2)==spelling && words.FieldInt(163,7)==kind && words.FieldInt(163,8)==detail &&
          (removed ? !words.HasField(163,16) : words.FieldInt(163,16)==601) &&
          words.FieldInt(163,12)==opinions[answer],"The existing guest word changed unexpectedly");
}

void GuestResponse(gameplay::RoomTalkState talk,gameplay::ColdRoomActor body,
                   const recovered::PackageView& font,unsigned actor,unsigned answer) {
    // The last two paths use the third menu entry, with and without a canceled draft.
    const bool typed=answer>=2, retry=answer==3;
    constexpr unsigned first[]{0xb4e2,0xbfd5,0xb40d,0xc144,0xbdfd};
    constexpr unsigned middle[]{0xb500,0xbff2,0xb428,0xc163,0xbe1b};
    constexpr unsigned spoken[]{0xb53b,0xc029,0xb463,0xc19e,0xbe56};
    constexpr unsigned gateway[]{0x10b3d,0x1168f,0x10a85,0x11902,0x114f3};
    constexpr unsigned prompt[]{0xb4c8,0xbfbb,0xb3f3,0xc12a,0xbde0};
    constexpr unsigned gesture[][5]{{0x2b5e,0x2b46,0x2b7f,0x2b73,0x2a47},
                                    {0x2b45,0x2b31,0x2b62,0x2b5c,0x2a2e}};
    constexpr unsigned reply[][5]{{0xb59f,0xc090,0xb4c7,0xc201,0xbebb},
                                  {0xb5d2,0xc0c5,0xb4fc,0xc23a,0xbef3}};
    constexpr unsigned closing[]{0x7d5fa,0x5beec,0x9695,0xa60c,0x95a4};
    constexpr unsigned choices[]{2,5,7,2,3};
    std::string labels[]{"\x82\xc8\x82\xc5\x82\xc8\x82\xc5","\x82\xc5\x82\xb1\x83\x73\x83\x93","ABC"};
    auto& words=talk.vocabulary();
    // Keep the immediate ABC reply as a control. On retry use all eight
    // kana slots, still distinct from either of the offered gestures.
    if(actor && retry) labels[2]=labels[0]+labels[0];
    const auto incoming=words;
    const auto question=words.QuestionText(1,3)+"\x82\xc1\x82\xc4\x81\x63\nB"+
                        (actor==4?"\x83\x50\x83\x8d":"")+"\x81\x48";
    std::vector<unsigned> lines,motions;
    Check(words.QuestionField(1,0)==0x20200104 && words.QuestionText(1,5)=="B" &&
          !words.QuestionField(1,6),"Missing pending question");
    Check(talk.BeginOrdinaryTopic(gateway[actor]),"Missing guest report");
    const unsigned selected=typed ? 2 : answer;
    unsigned previous=0,last=0,answers=0,editors=0;
    for(unsigned tick=0;tick<20000 && !talk.finished();++tick) {
        if(!body.Advance()) throw std::runtime_error(body.error());
        if(auto bound=talk.random_requested()) {
            Check(*bound>0,"Empty guest reply draw");
            talk.SupplyRandom(0);
        }
        if(talk.word_entry_requested()) {
            Check(typed && answers==5+editors && editors<=unsigned(retry) &&
                  words.QuestionField(1,0)==0x20200102 && !words.QuestionField(1,6),
                  "Unexpected reply editor or premature answer");
            const std::string input=retry && !editors ? "" : labels[selected];
            ++editors;
            talk.FinishWordEntry(input,input);
            last=0;
            continue;
        }
        if(talk.message_revealed() && talk.message_pc() && last!=talk.message_pc()) {
            last=talk.message_pc();
            if(last==prompt[actor]) {
                Check(answers==4+editors && lines.size()==editors && talk.text()==question &&
                      words.QuestionField(1,0)==0x20200102 && !words.QuestionField(1,6),
                      "Guest prompt or answer phase");
            }
            if(last==prompt[actor] || !lines.empty()) {
                lines.push_back(last);
                if(typed && last==spoken[actor]) {
                    // The text argument is quoted. The saved field contains only the input.
                    const auto quote="\x16\x81\x75"+std::string(labels[selected])+"\x81\x76\x16\n";
                    Check(talk.text().find(quote)==0,
                          "Guest report did not repeat the entered text");
                    if(actor) CheckGuestReplyBalloon(talk,font,labels[selected],true);
                }
            }
        }
        unsigned button=0;
        if(talk.answer_interactive() && !previous) {
            Check(answers<5+unsigned(retry) && talk.answer_options().size()==choices[std::min(answers,4u)],
                  "Unexpected guest prompt list");
            const auto target=answers>=4 ? selected : 0u;
            button=talk.answer_cursor()==target ? 0x2000 : 0x40;
            if(button==0x2000) {
                if(answers>=4) {
                    Check(last==prompt[actor] && talk.answer_options()[0]==labels[0] &&
                          talk.answer_options()[1]==labels[1],"Guest gesture choices");
                }
                ++answers;
            }
        }
        talk.Step(button,true,body.command_ready(),&font);
        previous=button;
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Missing guest reply "+std::to_string(*pc));
        if(button==0x2000) Check(talk.last_answer()==int(answers>=5 ? selected+1 : 1),"Incorrect guest answer");
        if(auto cmd=talk.actor_command()) {
            if(answers==5+unsigned(retry) && last!=closing[actor]) motions.push_back(*cmd);
            Check(body.Request(*cmd),"Unsupported guest reply motion");
        }
        body.SetMood(talk.mood());
    }
    std::vector<unsigned> expected(1+unsigned(retry),prompt[actor]);
    if(typed) {
        expected.push_back(first[actor]);
        expected.push_back(middle[actor]);
        expected.push_back(spoken[actor]);
    } else {
        expected.push_back(gesture[answer][actor]);
        expected.push_back(reply[answer][actor]);
        if(actor==2 && answer==1) expected.push_back(0xb50e);
    }
    expected.push_back(closing[actor]);
    const auto restore=incoming.WithSaveTables(words.DictionarySaveTable(),words.QuestionSaveTable());
    // The pat script issues 74 and then 42 in the same update. Only 42
    // reaches the actor. Check the two requests before the closing motion.
    constexpr unsigned commands[][2]{{89,42},{90,51},{69,41}};
    Check(talk.finished() && !talk.ordinary_active() && talk.ordinary_source_return() &&
          answers==5+unsigned(retry) && editors==unsigned(typed)+unsigned(retry) && lines==expected,
          "Missing guest reply or ordinary return");
    Check(motions.size()>=2 && motions[0]==commands[selected][0] && motions[1]==commands[selected][1],
          "Wrong motion sequence for guest reply");
    Check(restore.QuestionField(1,0)==0x20200112 && restore.QuestionField(1,1)==0x20000259 &&
          restore.QuestionText(1,3)==restore.FieldText(163,1) && restore.QuestionText(1,5)=="B" &&
          restore.QuestionText(1,6)==labels[selected] && !restore.QuestionField(2,0) &&
          restore.FieldInt(163,16)==601 && restore.FieldText(601,1)=="A",
          "Guest reply or lesson lost across table restoration");
    for(unsigned i=0;i<7;++i) {
        Check(restore.QuestionField(0,i)==incoming.QuestionField(0,i) &&
              restore.QuestionText(0,i)==incoming.QuestionText(0,i),"Reply overwrote another question");
    }
    if(typed) std::cout<<"Guest editor actor "<<actor<<" canceled "<<retry<<" entries "<<editors;
    else std::cout<<"Guest gesture actor "<<actor<<" choice "<<answer+1;
    std::cout<<" source 601 word 163 answers "<<answers
             <<" motion "<<motions[0]<<" reply "<<motions[1]<<" lines "<<lines.size()<<" restored 1"<<std::endl;
    GuestDelivery delivery{answer,restore.QuestionText(1,6),{}};
    CheckGuestRevisit(talk,font,actor,nullptr,nullptr,&delivery);
}

void CheckKnownGuestWord(const gameplay::RoomTalkState& original,const recovered::PackageView& font,
                         unsigned actor,const gameplay::ColdRoomActor& body) {
    auto prepared=original;
    auto host=body;
    const auto word=capacity_test::Word(1);
    capacity_test::Lesson(prepared,host,font,1,163,false,17,nullptr,word);
    const auto& prior=prepared.vocabulary();
    Check(prepared.learned_word_serial()==1 && prior.FieldText(163,1)==word && prior.FieldText(163,2)==word &&
          !prior.HasField(163,16) && !prior.HasField(164,1),"Missing free word before guest visit");
    for(unsigned path=0;path<3;++path) {
        const bool retry=path!=0,insert=path==2;
        const KnownGuestWord request{actor,retry};
        const auto lesson=insert?GuestLesson::first:GuestLesson::cancel_word;
        GuestTotals totals;
        const auto after=CheckGuestPlay(prepared,font,{0,0,0,0,0,0,lesson},totals,nullptr,&request);
        const auto& v=after.vocabulary();
        Check(totals.visits==1 && totals.contacts==1 && totals.canceled==unsigned(!insert) &&
              totals.questions==unsigned(insert) && !v.HasField(165,1) && !prior.HasField(164,1),
              "A repeat changed the starting dictionary or left extra questions");
        std::cout<<"Guest duplicate actor "<<actor<<" retry "<<retry<<" replace "<<insert
                 <<" known 163 editors "<<(1+retry)<<" answers "<<totals.answers
                 <<" teacher "<<(insert?601:0)<<" restored 1"<<std::endl;
    }
}

// Count the guests and lessons in this invitation separately from the
// total in the notebook. Only the player can collect a new milestone.
void CheckVisitorReport(const gameplay::RoomTalkState& original,const recovered::PackageView& font,
                        unsigned actor,const std::filesystem::path& media) {
    using Lesson=GuestLesson;
    enum class Visit { first, repeat, returning_teacher, by_name, pair };
    struct Case {
        unsigned friends;
        Lesson lesson=Lesson::none;
        Visit visit=Visit::first;
        unsigned earned{};
    };
    constexpr Case cases[]{
        {1},{1,Lesson::cancel_word},{1,Lesson::first},{9},{10,Lesson::first},
        {29},{30},{49},{50,Lesson::first},{98},{99},
        {10,Lesson::none,Visit::first,0x1000},{30,Lesson::none,Visit::first,0x2000},
        {50,Lesson::none,Visit::first,0x4000},{99,Lesson::none,Visit::first,0x8000},
        {1,Lesson::none,Visit::repeat},{1,Lesson::first,Visit::repeat},
        {1,Lesson::none,Visit::returning_teacher},{1,Lesson::none,Visit::by_name},
        {2,Lesson::none,Visit::pair},{10,Lesson::none,Visit::pair},
        {2,Lesson::cancel_question,Visit::pair},{10,Lesson::cancel_question,Visit::pair}
    };
    struct Sites {
        unsigned people,also,only,lessons,prompt;
        unsigned name,total,gift;
    };
    constexpr Sites reports[]{
        {0xbea5,0xbee1,0xbf01,0xbf15,0x10c30,0xccba,0xccff,0xcd2f},
        {0xc9bf,0xc9f3,0xca17,0xca2b,0x11782,0xd812,0xd853,0xd881},
        {0xbd99,0xbdd3,0xbdf3,0xbe07,0x10b78,0xcbfd,0xcc42,0xcc70},
        {0xcb10,0xcb44,0xcb62,0xcb76,0x119f5,0xda7d,0xdac2,0xdaf4},
        {0xc7e6,0xc81c,0xc83a,0xc84e,0x115e6,0xd673,0xd6b4,0xd6e2}
    };
    const auto pc=reports[actor];
    gameplay::RoomInventory inventory;
    std::string error;
    if(!inventory.Load(media.parent_path(),error)) throw std::runtime_error(error);
    Check(inventory.AwardGift(actor,0,"POKE",2026,11,19)==0,"Missing first item");
    std::vector<gameplay::KscSaveValue> contacts;
    for(unsigned n=0;n<std::size(cases);++n) {
        const auto [count,lesson,visit,earned]=cases[n];
        const bool pair=visit==Visit::pair,typed=visit==Visit::by_name;
        const bool teacher=visit==Visit::returning_teacher,repeat=teacher || visit==Visit::repeat;
        const auto visitors=pair?2u:1u;
        const auto people=repeat?0u:visitors;
        const auto words=teacher?1u:repeat?0u:lesson==Lesson::first?1u:lesson==Lesson::cancel_question?2u:0u;
        const auto tier=count==99?0x8000u:count>=50?0x4000u:count>=30?0x2000u:count>=10?0x1000u:0u;
        const bool award=tier && !(earned&tier);
        auto initial=original;
        auto bag=inventory;
        for(unsigned j=1;j<=count-visitors;++j) {
            if(contacts.size()<j) contacts.push_back(VisitingCard(media,(actor+1)%5,"G"+std::to_string(j),0x8001000+j));
            Check(initial.vocabulary().ReceiveFriendCard(contacts[j-1])==600+j,"Wrong guest setup");
        }
        if(earned) initial.vocabulary().WriteNumber(600,29,earned);
        GuestTotals totals;
        const GuestTrial choices{0,0,0,0,0,0,lesson};
        const auto start=repeat?Invite::expire:Invite::wait;
        auto talk=CheckGuestPlay(initial,font,choices,totals,nullptr,nullptr,start);
        if(repeat) CheckGuestRevisit(talk,font,actor,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,
                                     teacher?Invite::lesson:Invite::wait);
        if(pair) talk=CheckGuestPlay(talk,font,choices,totals,nullptr,nullptr,Invite::next);
        // 1106B keeps the first unreported new visitor in CT2877 even
        // when a second guest takes the notebook across a milestone.
        const auto row=601+count-visitors;
        const auto& v=talk.vocabulary();
        Check(talk.waiting_for_introduction() && !talk.counted_contact() &&
              gameplay::CountIntroductionFriends(v)==count && v.FieldText(row,1)=="A" &&
              v.FieldInt(row,20)==(repeat?2:1) && v.FieldInt(row,0)==0xd24 &&
              (!pair || (v.FieldText(row+1,1)=="B" && v.FieldInt(row+1,0)==0xd24)),
              "Guest identities or counts changed before the player came back");
        const auto player=std::string(v.FieldText(600,1));
        const bool pending=lesson==Lesson::first;
        const bool suffix=pair && award;
        const std::string alias=suffix?"A\x82\xb3\x82\xf1":"A";
        unsigned questions=0,last=0;
        bool called=false,editor=false,summary=false,link=false,learned=false;
        bool named=false,total=false,item=false,opened=false;
        const auto observed=[](std::string_view text,unsigned expected) {
            const auto start=text.find_first_of("0123456789");
            return start!=text.npos && text.substr(start,text.find_first_not_of("0123456789",start)-start)
                   ==std::to_string(expected);
        };
        std::vector<unsigned> widths{3,2,5,7,2};
        if(pending) widths.push_back(3);
        const auto first=unsigned(widths.size());
        if(people) widths.push_back(2);
        if(words) widths.push_back(2);
        if(award) widths.push_back(2);
        for(unsigned tick=0;tick<8000 && !talk.finished();++tick) {
            if(auto bound=talk.random_requested()) {
                Check(*bound>0,"Empty introduction draw");
                talk.SupplyRandom(0);
            }
            Check(!talk.TakeVisitorContact(),"The player was counted as a guest");
            if(talk.word_entry_requested()) {
                Check(typed && !editor && questions==1 && !player.empty(),"Wrong player name editor");
                talk.FinishWordEntry(player,player);
                editor=true;
                continue;
            }
            if(talk.visible() && talk.message_revealed() && last!=talk.message_pc()) {
                last=talk.message_pc();
                const auto& text=talk.text();
                if(last==pc.people) {
                    Check(people && !summary && !link && observed(text,people),"Wrong new guest count");
                    summary=true;
                }
                if(last==pc.only || last==pc.also) {
                    Check(words && !link && summary==bool(people) && (last==pc.also)==summary,
                          "Wrong transition into the lesson count");
                    link=true;
                }
                if(last==pc.lessons) {
                    Check(link && !learned && observed(text,words),"Wrong new word count");
                    learned=true;
                }
                if(last==pc.name) {
                    const auto& op=talk.message_word_operands();
                    Check(award && !named && op.size()==1 && op[0].row==int(row) && op[0].field==13 &&
                          v.FieldText(row,13)==alias && text.find(alias)!=text.npos,"Reward named the wrong guest");
                    named=true;
                }
                if(last==pc.total) {
                    Check(named && !total && observed(text,count==99?100:count) &&
                          (count!=99 || text.find(player)!=text.npos),"Wrong notebook total");
                    total=true;
                }
                if(last==pc.gift) {
                    const auto* gift=bag.slot_item(1);
                    Check(total && !item && gift && text.find(gift->name)!=text.npos,"Reward name changed");
                    item=true;
                }
            }
            if(auto slot=talk.inventory_requested()) {
                const auto* gift=bag.slot_item(*slot);
                Check(item && !opened && *slot==1 && gift && gift->id==49 && v.FieldInt(600,29)==int(tier),
                      "Unexpected notebook reward");
                bag.Open(*slot,0); bag.Step(0);
                Check(bag.list_ready() && bag.selected_item()==gift,"Missing reward in the inventory");
                bag.Step(0x4000); bag.Step(0);
                Check(bag.closed(),"Could not leave the inventory");
                talk.FinishInventory(false);
                opened=true;
            }
            unsigned button=0,choice=0;
            if(talk.answer_interactive()) {
                const auto& menu=talk.answer_options();
                if(questions==0 && !typed) choice=2;
                if(suffix && questions==3) choice=1;
                if(pair && words && award && questions>=first) choice=1;
                Check(questions<widths.size() && menu.size()==widths[questions] && !menu[choice].empty(),
                      "Wrong player reply menu");
                if(questions>=first) {
                    const auto resume=talk_sweep::Observe(talk).resume;
                    if(questions==first && people) {
                        Check(summary && resume==pc.prompt &&
                              menu[1].find(std::to_string(people)+"\x90\x6c")==0,
                              "Wrong guest count in the reply label");
                    } else if(words && questions==first+bool(people)) {
                        Check(learned && resume==pc.prompt+0x3c &&
                              menu[1].find(std::to_string(words)+"\x8c\xc2")==0,
                              "Wrong lesson count in the reply label");
                    } else Check(award && resume==pc.name-6,"Missing reward prompt");
                }
                button=talk.answer_cursor()==choice?0x2000:0x40;
            }
            const auto open=talk.TakeScheduledNavigation();
            const bool request=!called && open && *open;
            talk.TakeFriendsBanner();
            talk.Step(button,true,true,&font,false,request);
            if(button==0x2000) {
                Check(talk.answer_closing() && talk.last_answer()==int(choice+1),"Player reply not accepted");
                ++questions;
            }
            if(button) talk.Step(0,true,true,&font);
            if(request) {
                Check(talk.TakeIntroductionReturn() && talk.BeginFriendsIntroduction(&bag),"Missing player return");
                called=true;
            }
            if(!talk.error().empty()) throw std::runtime_error(talk.error());
            if(auto site=talk.ordinary_frontier()) throw std::runtime_error("Missing player operation "+std::to_string(*site));
        }
        Check(talk.finished() && talk.ordinary_source_return() && called && editor==typed &&
              questions==widths.size() && summary==bool(people) && learned==bool(words) &&
              opened==award && bag.count()==1+unsigned(award) && v.FieldInt(600,29)==int(tier) &&
              talk.counted_contact() && talk.friends_reset_contact_timer() && !talk.TakeVisitorContact() &&
              v.FieldInt(row,0)==0x124 && (!pair || v.FieldInt(row+1,0)==0xd24) &&
              gameplay::CountIntroductionFriends(v)==count,"Incomplete return to the player");
        std::cout<<"Visitor report actor "<<actor<<" case "<<n<<" friends "<<gameplay::CountIntroductionFriends(v)
                 <<" row "<<row<<" people "<<(summary?people:0)<<" words "<<(learned?words:0)
                 <<" name "<<editor<<" answers "<<questions<<" previous "<<earned<<" marker "<<v.FieldInt(600,29)
                 <<" alias "<<v.FieldText(row,13).size()<<" inventory "<<bag.count()<<" return "<<talk.ordinary_source_return()<<std::endl;
    }
}

// These contacts start after the real local introduction. Only the second
// group of CT78C2 can select this guest. CT7466 accepts the opposite answer.
// Usagi's 10D8C sets bit 0x20, satisfying CT746C and bypassing the roll at 9192.
void UsagiGuestNames(const gameplay::RoomTalkState& guest,const gameplay::ColdRoomActor& body,
                     const recovered::PackageView& font,unsigned gender,const gameplay::RoomScriptVisits& trace) {
    using Outcome=gameplay::RoomScriptVisits::Outcome;
    for(unsigned rank:{71u,99u}) {
        const bool first=rank==71;
        const bool named=first ? !gender : bool(gender);
        // Only rank 99 supplies a secondary filter. Compare primary-only
        // selection with the preferred lookup on either side of 9360.
        for(unsigned preference=first?25u:24u;preference<=25;++preference) {
            auto room=std::make_unique<gameplay::RoomTalkState>(guest);
            auto& words=room->vocabulary();
            words.BeginConversation();
            Check(words.FieldText(601,1)=="A" && !words.HasField(601,19) &&
                  !words.MatchesPredicate(601,0x78c2,0) && words.MatchesPredicate(601,0x746c) &&
                  words.MatchesPredicate(601,0x78c2,1)==!gender &&
                  words.MatchesPredicate(601,0x7466)==bool(gender),"Wrong local Usagi guest filters");
            const auto name=words.DisplayName(601);
            const int uses=words.FieldInt(601,4);
            TopicProbe probe;
            probe.draws[0x935c]={100,preference};
            probe.draws[0x9195]={3,0}; // A completed local introduction must skip this draw.
            if(!named) { probe.expected_reservation=163; probe.entries={""}; }
            auto next=std::make_unique<ReturnedVisit>();
            Paths paths{Draws::zero,false,false};
            Counts totals;
            const auto mark=trace.program.size();
            RunPath(std::move(*room),body,font,2,490,rank,first?0x4738d:0x4392d,paths,{},totals,
                    nullptr,next.get(),&probe);
            const auto& after=next->talk.vocabulary();
            Check(totals.direct==1 && probe.draws.at(0x935c).used==1 &&
                  !probe.draws.at(0x9195).used &&
                  after.FieldInt(601,4)==uses+int(named) && after.DisplayName(601)==name &&
                  probe.observed_reservations==unsigned(!named) && !after.HasField(163,0),
                  "Usagi lost a guest lookup or kept a canceled word");
            unsigned gates=0;
            for(auto i=mark;i<trace.program.size();++i) {
                const auto& step=trace.program[i];
                if(step.site==0x9360)
                    Check(step.outcome==(preference<25?Outcome::fallthrough:Outcome::jump),
                          "Usagi ignored the secondary lookup threshold");
                if(step.site!=(first?0x473f9u:0x4399eu)) continue;
                Check(step.opcode==0x11 && step.outcome==(named?Outcome::jump:Outcome::fallthrough),
                      "Unexpected Usagi word-status result");
                ++gates;
            }
            const unsigned site=first?0x474df:0x439c6;
            Check(gates==1 && probe.messages.count(site)==unsigned(named),"Wrong Usagi guest reply");
            if(named) {
                const auto& op=probe.operands.at(site).at(0);
                Check(op.control_pc==site+2 && op.local==1 && op.row==601 && op.field==1 &&
                      probe.messages.at(site).substr(op.offset,op.length)=="A" &&
                      probe.messages.at(site).compare(op.offset,name.size(),name)==0,
                      "Usagi did not expand the selected local guest's name");
            }
        }
    }
}

void CheckGuestTopics(const gameplay::RoomTalkState& original,const recovered::PackageView& font,unsigned actor,
                      const std::filesystem::path& media,const gameplay::ColdRoomActor& body,
                      const gameplay::RoomScriptVisits& trace) {
    CheckVisitorReport(original,font,actor,media);
    CheckReceivedGuest(original,font,media,actor);
    GuestNotebookLimit(original,font,media,actor);
    CheckKnownGuestWord(original,font,actor,body);
    GuestTotals lessons;
    for(auto decision:{GuestLesson::cancel_word, GuestLesson::cancel_question, GuestLesson::first,
                       GuestLesson::second, GuestLesson::third, GuestLesson::fourth, GuestLesson::own,
                       GuestLesson::rewrite, GuestLesson::withdraw}) {
        try {
            auto guest=CheckGuestPlay(original,font,{0,0,0,0,0,0,decision},lessons);
            if(decision==GuestLesson::own) {
                for(unsigned answer=0;answer<4;++answer)
                    GuestResponse(guest,body,font,actor,answer);
            }
            if(decision==GuestLesson::first) {
                for(bool removed:{false,true}) for(unsigned answer=0;answer<5;++answer)
                    GuestWordAgain(guest,body,font,actor,removed,answer);
                std::cout<<"Guest teacher actor "<<actor<<" row 163 from 601 named 5 anonymous 5 answers 10"
                         <<" duplicates 0"<<std::endl;
            }
        } catch(const std::exception& e) {
            std::cout<<"Guest lesson failed actor "<<actor<<" scenario "<<int(decision)<<" "<<e.what()<<std::endl;
            throw;
        }
    }
    Check(lessons.visits==9 && lessons.contacts==9 && lessons.words==8 &&
          lessons.questions==6 && lessons.canceled==3,"Missing guest lesson outcomes");
    std::cout<<"Guest lessons actor "<<actor<<" entries "<<lessons.visits<<" answers "<<lessons.answers
             <<" contacts "<<lessons.contacts<<" words "<<lessons.words
             <<" questions "<<lessons.questions<<" canceled "<<lessons.canceled<<std::endl;
    constexpr unsigned answers[]{6,8,4,4,2};
    for(unsigned topic=0;topic<5;++topic) {
        GuestTotals totals;
        for(unsigned gender=0;gender<2;++gender) for(unsigned greeting=0;greeting<2;++greeting)
        for(unsigned answer=0;answer<answers[topic];++answer) for(unsigned trait=0;trait<(topic==4?19u:1u);++trait)
        for(unsigned retry=0;retry<=(topic==4?1u:0u);++retry) {
            try {
                auto guest=CheckGuestPlay(original,font,{gender,greeting,topic,answer,trait,retry},totals);
                if(actor==2 && !topic && !greeting && !answer && !retry)
                    UsagiGuestNames(guest,body,font,gender,trace);
                if(topic==3 && !gender && !greeting) CheckRememberedReply(guest,font,actor,answer,trace);
                if(actor==2 && topic==3 && !gender && !greeting && !answer)
                    CheckRememberedReply(guest,font,actor,answer,trace,&body);
                if(!topic && !gender && !greeting && !answer && !retry) {
                    CheckGuestNotes(guest,body,font,actor,trace);
                    CheckGuestRevisit(guest,font,actor);
                    CheckGuestInvitations(guest,font,actor,trace);
                    std::cout<<"Guest return actor "<<actor<<" row 601 visits 2 answers 9 flags 24 contacts 1"<<std::endl;
                    CheckGuestQuizzes(guest,font,actor);
                    CheckNameQuizzes(guest,body,font,actor);
                }
            } catch(const std::exception& e) {
                std::cout<<"Guest case actor "<<actor<<" topic "<<topic<<" gender "<<gender<<" prompt "<<greeting
                         <<" answer "<<answer<<" trait "<<trait<<" retry "<<retry<<" error "<<e.what()<<std::endl;
                throw;
            }
        }
        std::cout<<"Guest topic actor "<<actor<<" topic "<<topic<<" visits "<<totals.visits<<" answers "<<totals.answers
                 <<" messages "<<totals.messages<<" trait draws "<<totals.trait_draws<<" retries "<<totals.retries
                 <<" contacts "<<totals.contacts<<std::endl;
    }
}
