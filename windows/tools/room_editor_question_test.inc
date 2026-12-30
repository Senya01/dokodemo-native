// Cancel at each editor in turn, then take the complete path. The final
// sentinel check must not execute if an earlier editor was cancelled.
struct EditorQuestion {
    unsigned species,rank,entry,check,ending;
    std::vector<std::string> input;

    auto Run(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
             const recovered::PackageView& font,ObservedProgram& seen,unsigned written,
             const Answers& menus,Answers choices,TopicProbe& visit) const {
        using Outcome=gameplay::RoomScriptVisits::Outcome;
        auto talk=base;
        const auto trace=talk_sweep::Track(talk,true);
        auto list=talk.fallback_list();
        const auto count=list.CandidateCount();
        Check(list.Consume(rank)==entry && written<=input.size() && choices.size()<=menus.size(),
              "Unexpected ordinary editor question");
        const bool finished=written==input.size();
        visit.entries.assign(input.begin(),input.begin()+written);
        if(!finished) visit.entries.emplace_back();
        choices.resize(menus.size());
        Counts totals;
        Paths path{Draws::zero,false,false};
        path.quiz_choices=menus;
        auto result=std::make_unique<ReturnedVisit>();
        RunPath(std::move(talk),actor,font,species,count,rank,entry,path,choices,totals,
                nullptr,result.get(),&visit);
        const auto& words=result->talk.vocabulary();
        Check(totals.direct==1 && totals.accepted==choices.size() &&
              result->talk.learned_word_serial()==written && !words.HasField(163+written,0),
              "A cancelled editor left a row or lost the preceding lesson");
        for(unsigned i=0;i<written;++i) {
            Check(words.FindWritten(input[i])==int(163+i) && words.FieldText(163+i,2)==input[i],
                  "Wrong lesson spelling or reading after an ordinary question");
        }
        const auto& code=trace->program;
        const auto at=std::find_if(code.begin(),code.end(),[&](const auto& step){return step.site==check;});
        if(visit.entries.size()<input.size()) {
            Check(at==code.end(),"A cancelled lesson advanced to another editor");
        } else {
            Check(at!=code.end() && at->opcode==0x11 &&
                  at->outcome==(finished?Outcome::jump:Outcome::fallthrough) &&
                  code.end()-at>1 && at[1].site==check+(finished?7:4),
                  "Unexpected branch after the last editor");
        }
        Check(visit.messages.count(ending)==unsigned(finished),"Incorrect editor ending");
        RecordProgram(seen,*trace);
        return result;
    }

    void Expect(const TopicProbe& visit,unsigned pc,unsigned index,unsigned field=1) const {
        visit.Expect(pc,input.at(index));
        const auto& values=visit.operands.at(pc);
        Check(std::count_if(values.begin(),values.end(),[&](const auto& value) {
            return value.row==int(163+index) && value.field==field;
        })==1,"Question used a different word or field");
    }
};

// Entry 1015 asks for a title, then offers ten answers. Only the first
// eight pass through the range check that precedes the contact note.
void CheckToroTitleReplies(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                           const recovered::PackageView& font,ObservedProgram& seen) {
    using Outcome=gameplay::RoomScriptVisits::Outcome;
    constexpr unsigned topic=0x18fac, rank=1015;
    const auto title=capacity_test::Word(0);
    const auto& pool=talk_sweep::ReadSpeech(base).pool;
    constexpr unsigned labels[]{0x979c,0x979f,0x97a2,0x97a5,0x97a8,0x97ab,0x97ae,0xb5da,0xa051,0xb5e1};
    Check(PlaceRank(base,topic)==rank,"Missing Toro title question");
    for(unsigned reply=0;reply<12;++reply) {
        const bool written=reply<10, saved=reply<8;
        auto talk=base;
        const auto trace=talk_sweep::Track(talk,true);
        auto after=std::make_unique<ReturnedVisit>();
        TopicProbe visit;
        // After the ten answers, cancel the editor and then decline the offer.
        if(reply!=11) visit.entries.push_back(written?title:std::string{});
        Paths path{Draws::zero,false,false};
        path.quiz_choices=written?Answers{3,5,2,10}:Answers{3};
        const Answers picks=written?Answers{0,0,0,reply}:Answers{unsigned(reply==11)};
        Counts counts;
        RunPath(std::move(talk),actor,font,0,base.fallback_list().CandidateCount(),
                rank,topic,path,picks,counts,nullptr,after.get(),&visit);
        const auto& words=after->talk.vocabulary();
        Check(counts.direct==1 && counts.accepted==picks.size() && visit.options.size()==picks.size() &&
              after->talk.learned_word_serial()==unsigned(written) && !words.HasField(163+written,0),
              "Missing direct return or incomplete title lesson");
        if(written) {
            Check(words.FindWritten(title)==163 && words.FieldInt(163,7)==2048 &&
                  words.FieldInt(163,8)==36,"The title lost its category");
            visit.Expect(0x19043,title);
            for(unsigned i=0;i<10;++i)
                Check(visit.options.back().at(i)==pool.at(labels[i]),"Unexpected title answer order");
        }
        unsigned editors=0,switched=0,guard=0,notes=0,exits=0;
        for(const auto& step:trace->program) {
            if(step.site==0x8a6e) ++editors;
            if(step.site==0x190a7) {
                Check(step.arm==(saved?reply+1:9),"Wrong title reply arm");
                ++switched;
            }
            if(step.site==0x191d2) {
                Check(step.outcome==Outcome::fallthrough,"Valid answer skipped the contact note");
                ++guard;
            }
            if(step.site==0x1920a) ++notes;
            if(step.opcode==0x31 && step.site>=topic && step.site<=0x19211) {
                Check(step.site==(!written?0x1903cu:saved?0x19211u:0x19188u),"Wrong title return");
                ++exits;
            }
        }
        Check(editors==unsigned(reply!=11) && switched==unsigned(written) && guard==unsigned(saved) &&
              notes==guard && exits==1,
              "The ten replies and early returns did not take their own paths");
        const auto history=after->talk.ContactHistoryTables();
        const auto& cells=history[0].children.at(0).children;
        Check(cells.size()==5,"Wrong title note capacity");
        for(unsigned i=0;i<cells.size();++i) {
            const auto& cell=cells[i];
            if(saved && !i) {
                // The note inserts locals 3 and 2 at byte offsets 5 and 20.
                // Each insertion replaces a three-byte reference.
                const auto& label=pool.at(labels[reply]);
                Check(cell.word==0x60000000 && cell.text.size()==44+label.size()+title.size() &&
                      cell.text.compare(5,label.size(),label)==0 &&
                      cell.text.compare(17+label.size(),title.size(),title)==0,
                      "Wrong title or answer in note");
            } else Check(cell.text.empty(),"Unexpected title note");
        }
        RecordProgram(seen,*trace);
    }
    std::cout<<"Toro title replies 10 notes 8 early 2 cancelled 1 declined 1\n";
}

void CheckToroPurchasePlans(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                            const recovered::PackageView& font,ObservedProgram& seen) {
    const EditorQuestion next{0,1047,0x1532b,0x15602,0x15662,{"\x82\xcd\x82\xa9\x82\xdc"}};
    for(unsigned written=0;written<=1;++written) {
        TopicProbe visit;
        const auto saved=next.Run(base,actor,font,seen,written,
                                  written?Answers{2,2,3,19,2,5}:Answers{2,2,3},
                                  written?Answers{1,0,0,13}:Answers{1},visit);
        Check(visit.messages.count(0x155a3),"Missing question about a planned purchase");
        if(written) {
            const auto& words=saved->talk.vocabulary();
            Check(words.FieldInt(163,7)==8192 && words.FieldInt(163,8)==8,"Wrong purchase category");
            next.Expect(visit,0x15662,0);
        }
    }
}

void CheckToroShoppingTrip(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                           const recovered::PackageView& font,ObservedProgram& seen) {
    const EditorQuestion trip{0,1046,0x1574a,0x1585b,0x158dc,
                              {"\x82\xcd\x82\xa9\x82\xdc","\x82\xdc\x82\xbf"}};
    for(unsigned written=0;written<=2;++written) {
        TopicProbe visit;
        Answers menus{3};
        if(written) menus.insert(menus.end(),{19,2,5,3});
        if(written==2) menus.insert(menus.end(),{7,2,5});
        const auto saved=trip.Run(base,actor,font,seen,written,menus,
                                  written?Answers{0,13}:Answers{},visit);
        const auto& words=saved->talk.vocabulary();
        Check(visit.messages.count(0x157f8)==unsigned(written>0),"Wrong transition to the place editor");
        if(written) {
            Check(words.FieldInt(163,7)==8192 && words.FieldInt(163,8)==8,"Missing purchase");
            trip.Expect(visit,0x157f8,0);
        }
        if(written==2) {
            Check(words.FieldInt(164,7)==64 && words.FieldInt(164,8)==32,"Missing shopping destination");
            trip.Expect(visit,0x15868,1);
            trip.Expect(visit,0x158a0,0);
        }
    }
}

// Usagi 27C7F embeds a place in two replies. Its last option surrounds
// the emphasized name with four more glyphs on each side.
void CheckUsagiPlaceReplies(const std::filesystem::path& dir,const gameplay::RoomTalkState& base,
                            const gameplay::ColdRoomActor& actor,const recovered::PackageView& font,
                            ObservedProgram& seen) {
    gameplay::RoomAnswerRenderer gui;
    std::string error;
    if(!gui.Load(dir.parent_path(),error)) throw std::runtime_error(error);
    std::vector<std::uint8_t> frame(4*512*272),expected(frame.size());
    auto person=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
    capacity_test::Lesson(person->talk,person->body,font,0,163,false,1);
    for(unsigned length:{1u,8u}) {
        auto state=std::make_unique<ReturnedVisit>(*person);
        const auto place=(capacity_test::Word(1)+capacity_test::Word(2)).substr(0,2*length);
        capacity_test::Lesson(state->talk,state->body,font,1,164,false,7,nullptr,place);
        auto& words=state->talk.vocabulary();
        words.BeginConversation();
        Check(words.MatchesPredicate(163,0x5373) && words.MatchesPredicate(164,0x538b),
              "Missing person or place for Usagi's four replies");
        for(unsigned cursor:{0u,3u}) {
            TopicProbe visit;
            Counts totals;
            Paths path{Draws::zero,false,false};
            path.quiz_choices={4,2};
            RunPath(state->talk,state->body,font,2,state->talk.fallback_list().CandidateCount(),
                    337,0x27b82,path,{cursor,0},totals,nullptr,nullptr,&visit,&seen);
            Check(totals.direct==1 && totals.accepted==2 && visit.options.size()==2 &&
                  visit.messages.count(0x27ca2),"Usagi did not accept the selected reply");
            const auto& options=visit.options.front();
            const auto marked="\x16"+place+"\x16";
            Check(options.size()==4 && options[2].find(marked)==0 && options[3].find(marked)==8 &&
                  options[3].size()==18+place.size(),"Wrong place in Usagi's replies");

            // These labels contain double-byte glyphs. Remove emphasis before
            // independently fitting the longest prefix from the right.
            auto labels=options;
            std::vector<std::vector<std::string_view>> rows(4);
            int total=0;
            for(unsigned i=0;i<4;++i) {
                auto& label=labels[i];
                label.erase(std::remove(label.begin(),label.end(),'\x16'),label.end());
                for(std::string_view rest=label;!rest.empty();) {
                    auto n=rest.size();
                    Check(n%2==0,"Unexpected single-byte place label");
                    while(n && gameplay::MeasureUiText(rest.substr(0,n),font)>160) n-=2;
                    Check(n>0,"Cannot fit a place glyph");
                    rows[i].push_back(rest.substr(0,n));
                    rest.remove_prefix(n);
                    ++total;
                }
            }
            Check(length==1 ? total==4 : (total==5 || total==6) && rows[3].size()==2,
                  "Missing short or wrapped final place reply");
            std::fill(frame.begin(),frame.end(),0);
            Check(gui.Draw(options,cursor,10,false,font,frame,0,1),"Draw Usagi's active SELECT");
            // Fully open SELECT node 34 starts at (308,52), (308,48)
            // or (308,44) for four, five or six physical lines.
            const int height=21*int(rows[cursor].size());
            const int top=68-4*total+(cursor?21*total-height:0);
            for(int y=top;y<top+height-4;++y) for(int x=308;x<468;++x) {
                auto* p=expected.data()+4*(y*512+x);
                p[0]=234; p[1]=125; p[2]=126;
            }
            int y=top;
            for(auto line:rows[cursor]) {
                gameplay::DrawUiText(line,308,y,font,expected,0,{253,253,253});
                y+=21;
            }
            for(int py=top;py<top+height-4;++py) for(int x=308;x<468;++x) {
                const auto p=4*(py*512+x);
                Check(std::equal(expected.data()+p,expected.data()+p+3,frame.data()+p),
                      "Usagi's first or last reply lost text or its selection highlight");
            }
        }
    }
}

void CheckUsagiFeatures(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                        const recovered::PackageView& font,ObservedProgram& seen) {
    // A liked feature and a disliked one answer the same two trait questions.
    const EditorQuestion face{2,169,0x3c39c,0x3c504,0x3c5b2,
                              {"\x82\xcd\x82\xc8","\x82\xad\x82\xbf"}};
    for(unsigned written=0;written<=2;++written) {
        TopicProbe visit;
        Answers menus{3};
        if(written) menus.insert(menus.end(),{2,2});
        if(written==2) menus.push_back(2);
        const auto saved=face.Run(base,actor,font,seen,written,menus,{},visit);
        Check(visit.messages.count(0x3c3d3) && visit.messages.count(0x3c488)==unsigned(written>0),
              "Missing face question or continued after cancellation");
        const auto& words=saved->talk.vocabulary();
        for(unsigned i=0;i<written;++i) {
            Check(words.FieldInt(163+i,7)==65536 && words.FieldInt(163+i,8)==0 &&
                  words.FieldInt(163+i,14)==(i?0:192) && words.FieldInt(163+i,15)==192,
                  "Usagi mixed up the liked and disliked features");
        }
        if(written) face.Expect(visit,0x7dc7,written-1);
    }

    // Reuse two starting words. The directed question applies its rating
    // before the repeat lesson marks the row. Preserve Usagi's own rating.
    auto talk=base;
    const auto trace=talk_sweep::Track(talk,true);
    TopicProbe visit;
    visit.expected_reservation=163;
    for(unsigned row:{59u,60u}) {
        const auto& words=talk.vocabulary();
        visit.entries.emplace_back(words.FieldText(row,1));
        Check(words.FindWritten(visit.entries.back())==int(row) &&
              words.FieldText(row,2)==visit.entries.back() && words.FieldInt(row,7)==65536 &&
              words.FieldInt(row,12)==2 && !(words.FieldInt(row,0)&0x3e0),
              "Wrong starting word for Usagi's feature question");
    }
    Counts totals;
    Paths path{Draws::zero,false,false};
    path.quiz_choices={3,2};
    auto result=std::make_unique<ReturnedVisit>();
    RunPath(std::move(talk),actor,font,face.species,base.fallback_list().CandidateCount(),
            face.rank,face.entry,path,{0,0},totals,nullptr,result.get(),&visit);
    const auto& words=result->talk.vocabulary();
    Check(totals.direct==1 && totals.accepted==2 && visit.observed_reservations==2 &&
          result->talk.learned_word_serial()==base.learned_word_serial() && !words.HasField(163,0) &&
          visit.messages.count(face.ending),"Usagi lost a repeated word or skipped the feature ending");
    visit.Expect(0x4011,visit.entries.back());
    Answers arms;
    for(const auto& step:trace->program)
        if(step.site==0x7677) arms.push_back(step.arm);
    Check(arms==Answers{7,10} && words.FieldInt(59,12)==0x42 && words.FieldInt(60,12)==0x202 &&
          words.FieldInt(59,14)==192 && !words.FieldInt(60,14) &&
          words.FieldInt(59,15)==192 && words.FieldInt(60,15)==192,
          "Usagi replaced a starting rating or mixed up the two features");
    RecordProgram(seen,*trace);
}

void CheckInuActionFilm(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                        const recovered::PackageView& font,ObservedProgram& seen) {
    const EditorQuestion film{3,224,0x37c85,0x37e80,0x37f26,
                              {"\x82\xdd\x82\xb3","\x82\xe4\x82\xe8"}};
    for(unsigned written=0;written<=2;++written) {
        TopicProbe visit;
        Answers menus{2};
        if(written) menus.insert(menus.end(),{8,4,2,5,5,2});
        if(written==2) menus.insert(menus.end(),{2,5});
        const auto saved=film.Run(base,actor,font,seen,written,menus,{},visit);
        const auto& words=saved->talk.vocabulary();
        Check(visit.messages.count(0x37e15)==unsigned(written>0),"Wrong transition to the film editor");
        if(written) {
            Check(words.FieldInt(163,7)==1 && words.FieldInt(163,8)==130 &&
                  words.FieldInt(163,9)==265,"Missing action star");
            film.Expect(visit,0x37da8,0,13);
            film.Expect(visit,0x37dfe,0,13);
        }
        if(written==2) {
            Check(words.FieldInt(164,7)==2048 && words.FieldInt(164,8)==2,"Missing film title");
            film.Expect(visit,0x37ea8,1);
        }
    }
}

// An empty station list opens an editor. The next eligible appearance
// uses the station in the shooting-location story without a second editor.
void CheckInuStation(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x1793a;
    constexpr unsigned reactions[]{0x17aec,0x17b26,0x17b62};
    constexpr unsigned titles[2][8]{
        {0xaa05,0xaa1d,0xaa39,0xaa5b,0xaa7d,0xaaa1,0xaabf,0xaae7},
        {0xa8f5,0xa911,0xa92d,0xa945,0xa96a,0xa98e,0xa9b0,0xa9d0}
    };
    const std::string station="\x82\xdd\x82\xb3";
    const auto mention=[&](const TopicProbe& visit,unsigned site) {
        visit.Expect(site,station);
        const auto& fields=visit.operands.at(site);
        Check(fields.size()==1 && fields[0].row==163 && fields[0].local==0 && fields[0].field==1,
              "Wrong station in Inu story");
    };
    Counts totals;
    auto state=std::make_unique<ReturnedVisit>();
    Check(!base.vocabulary().CountMatches(0x3ee4) && PlaceRank(base,topic)==483,
          "Unexpected initial station");
    for(unsigned choice=0;choice<3;++choice) {
        auto talk=base;
        const auto trace=talk_sweep::Track(talk,true);
        TopicProbe visit;
        visit.entries={station};
        visit.draws[0x17ace]={3,choice};
        Paths path{Draws::zero,false,false};
        path.quiz_choices={3,2,5};
        auto after=std::make_unique<ReturnedVisit>();
        RunPath(std::move(talk),actor,font,3,base.fallback_list().CandidateCount(),483,topic,
                path,{0,0,0},totals,nullptr,after.get(),&visit);
        const auto& words=after->talk.vocabulary();
        Check(visit.draws.at(0x17ace).used==1 && visit.messages.count(reactions[choice]) &&
              !visit.messages.count(0x17960) && after->talk.learned_word_serial()==1 &&
              words.FindWritten(station)==163 && words.FieldInt(163,7)==64 &&
              words.FieldInt(163,8)==512 && words.MatchesPredicate(163,0x3ee4),
              "Missing Inu station lesson");
        mention(visit,0x17ab7);
        RecordProgram(seen,*trace);
        if(!choice) state=std::move(after);
    }
    // The station also qualifies in the second predicate group of the
    // market conversation. Compare the same three purchases without it.
    constexpr unsigned market=0x316a8;
    const auto& learned=state->talk.vocabulary();
    Check(!learned.MatchesPredicate(163,0x5c94,0) && learned.MatchesPredicate(163,0x5c94,1),
          "Wrong market station filter");
    unsigned named=0,plain=0;
    for(bool known:{false,true}) for(unsigned choice=0;choice<3;++choice) {
        auto talk=known?state->talk:base;
        talk.vocabulary().BeginConversation();
        TopicProbe visit;
        CheckProfileTopic(talk,known?state->body:actor,font,3,PlaceRank(talk,market),market,
                          {choice},visit,{{0x317d6,choice+1}},seen);
        const unsigned lines[]{0x317f4,0x3188a,0x31936};
        Check(visit.options.size()==1 && visit.options.front().size()==3 &&
              visit.messages.count(0x31707)==unsigned(known) && visit.messages.count(0x31711) &&
              visit.messages.count(0x3199b),"Wrong station or missing purchase");
        visit.Expect(lines[choice],visit.options.front().at(choice));
        if(known) {
            visit.Expect(0x31707,station);
            const auto& use=visit.operands.at(0x31707);
            Check(use.size()==1 && use.front().local==3 && use.front().row==163 && use.front().field==1,
                  "Wrong market station");
            ++named;
        } else ++plain;
    }
    std::cout<<"Inu market anonymous "<<plain<<" named "<<named<<'\n';

    unsigned draws=0;
    const auto gap=WaitForRepeat(state,font,3,topic,draws);
    Check(gap.direct==100 && gap.runs==100 && draws==100 && state->talk.learned_word_serial()==1,
          "Unexpected Inu station repeat interval");
    const auto rank=PlaceRank(state->talk,topic);
    std::set<std::string> lines;
    for(unsigned side=0;side<2;++side) for(unsigned title=0;title<8;++title) {
        auto talk=state->talk;
        const auto trace=talk_sweep::Track(talk,true);
        TopicProbe visit;
        visit.draws[0xa8df]={2,side};
        visit.draws[side?0xa8ec:0xa9fc]={8,title};
        Paths path{Draws::zero,false,false};
        auto after=std::make_unique<ReturnedVisit>();
        RunPath(std::move(talk),state->body,font,3,state->talk.fallback_list().CandidateCount(),
                rank,topic,path,{},totals,nullptr,after.get(),&visit);
        Check(after->talk.learned_word_serial()==1 && !visit.messages.count(0x17ab7) &&
              visit.messages.count(0x179e4) && visit.messages.count(0x17a0b),"Wrong station story");
        mention(visit,0x17960);
        for(const auto& pick:visit.draws) Check(pick.second.used==1,"Missing station title draw");
        Check(std::count_if(trace->program.begin(),trace->program.end(),[&](const auto& op) {
            return op.site==titles[side][title] && op.opcode==0x8e;
        })==1 && lines.insert(visit.messages.at(0x1798e)).second,"Wrong title on the station shoot");
        RecordProgram(seen,*trace);
    }

    const Answers tv{10,1,1,0};
    const std::string show="\x82\xca\x82\xcc";
    const auto lesson=talk_sweep::Track(state->talk,true);
    const auto answers=capacity_test::Lesson(state->talk,state->body,font,1,164,false,11,&tv,show);
    Check(state->talk.vocabulary().MatchesPredicate(164,0x269e),"Missing TV program");
    RecordProgram(seen,*lesson);
    for(unsigned pick=0;pick<5;++pick) {
        auto talk=state->talk;
        const auto trace=talk_sweep::Track(talk,true);
        TopicProbe visit;
        visit.draws[0xa8b7]={5,pick};
        Paths path{Draws::zero,false,false};
        RunPath(std::move(talk),state->body,font,3,state->talk.fallback_list().CandidateCount(),
                rank,topic,path,{},totals,nullptr,nullptr,&visit);
        mention(visit,0x17960);
        const auto& line=visit.messages.at(0x1798e);
        const auto& fields=visit.operands.at(0x1798e);
        Check(visit.draws.at(0xa8b7).used==1 && fields.size()==1 && fields[0].local==2 &&
              fields[0].field==1 && fields[0].row==(pick==1?164:1) &&
              (line.find(show)!=std::string::npos)==(pick==1) &&
              lines.count(line)==unsigned(pick!=1),"Wrong show at the station");
        RecordProgram(seen,*trace);
    }
    Check(totals.direct==24 && totals.accepted==9 && answers==5,"Missing station visit");
    std::cout<<"Inu station lessons 3 gap "<<draws<<" titles "<<lines.size()
             <<" program draws 5 answers "<<totals.accepted+answers<<" returned "<<totals.direct<<std::endl;
}

// The editor supplies the place. Only the later, queued visit may
// introduce it in the story, regardless of the greeting or the closing.
void CheckInuPlaces(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                    const recovered::PackageView& font,ObservedProgram& seen) {
    const std::string place="\x82\xdd\x82\xb3";
    const auto& pool=talk_sweep::ReadSpeech(base).pool;
    constexpr unsigned greetings[]{0x9be3,0x9c02,0x9c2b};
    constexpr unsigned phrases[]{0x968f,0x969c,0x96a9,0x96b8,0x96bf,0x96ca,0x96d3,0x96dc,0x96e5,0x96f0};
    constexpr unsigned ends[]{0x9c6b,0x9ca3,0x9cca,0x9ced,0x9d45,0x9d77,0x9da9,0x9e1f,0x9e57};
    constexpr unsigned nested[]{0x9dc8,0x9ddb,0x9dee};
    struct Topic { unsigned rank,entry,filter,line; int detail; };
    Counts totals;
    unsigned references=0;
    for(const Topic item:std::array<Topic,3>{{
        {400,0x1f720,0x4a4c,0x1f797,160},{163,0x4032b,0x69a6,0x403a0,96},
        {96,0x488de,0x7360,0x4894a,288}
    }}) {
        auto talk=base;
        const auto initial=talk_sweep::Track(talk,true);
        const bool camp=item.rank==400,shop=item.rank==163;
        Paths lesson{Draws::zero,false,false};
        lesson.quiz_choices=camp?Answers{3,2}:Answers{3,2,5};
        auto student=std::make_unique<ReturnedVisit>();
        TopicProbe entry;
        entry.entries={place};
        Check(!base.vocabulary().CountMatches(item.filter),"Expected an empty place category");
        RunPath(std::move(talk),actor,font,3,base.fallback_list().CandidateCount(),item.rank,item.entry,
                lesson,Answers(lesson.quiz_choices.size()),totals,nullptr,student.get(),&entry);
        const auto& words=student->talk.vocabulary();
        Check(student->talk.learned_word_serial()==1 && words.FindWritten(place)==163 &&
              words.FieldInt(163,7)==64 && words.FieldInt(163,8)==item.detail &&
              words.MatchesPredicate(163,item.filter) && !entry.messages.count(item.line),
              "Wrong place after the Inu lesson");
        const auto request=TakeDeferred(student->talk,item.entry,item.rank);
        RecordProgram(seen,*initial);

        // Only the camp story has a second set of endings. Endings 6 and
        // 7 contain a three-way choice and a ten-phrase list respectively.
        for(unsigned intro=0;intro<3;++intro) for(unsigned draw=0;draw<(shop?6u:2u);++draw)
        for(unsigned end=0;end<(camp?9u:1u);++end) {
            const unsigned count=end==6?3:end==7?10:1;
            for(unsigned extra=0;extra<count;++extra) {
                auto replay=student->talk;
                replay.vocabulary().BeginConversation();
                const auto trace=talk_sweep::Track(replay,true);
                TopicProbe visit;
                visit.draws[0x9bda]={3,intro};
                if(shop) visit.draws[0x2954]={6,draw};
                else visit.draws[0x984a]={2,draw};
                if(camp) visit.draws[0x9c62]={9,end};
                if(end==6) visit.draws[0x9dbf]={3,extra};
                if(end==7) visit.draws[0x9e1e]={10,extra,0,talk_sweep::Kind::phrase};
                Paths queued{Draws::zero,false,true};
                auto done=std::make_unique<ReturnedVisit>();
                RunPath(std::move(replay),student->body,font,3,0,0,item.entry,queued,{},
                        totals,&request,done.get(),&visit);
                Check(done->talk.learned_word_serial()==1 && done->talk.TakeTopicEnqueues().empty() &&
                      visit.messages.count(greetings[intro]),"Missing Inu place introduction");
                for(const auto& pick:visit.draws) Check(pick.second.used==1,"Missing Inu place draw");
                const auto mention=[&](unsigned site) {
                    visit.Expect(site,place);
                    const auto& fields=visit.operands.at(site);
                    Check(std::count_if(fields.begin(),fields.end(),[](const auto& word) {
                        return word.row==163 && word.local==1 && word.field==1;
                    })==1,"Wrong place in Inu story");
                    ++references;
                };
                mention(item.line);
                if(shop) {
                    mention(0x40499);
                    // The message adds a literal zero after the numeric local.
                    const auto value=std::to_string(10*(5+draw));
                    const auto& line=visit.messages.at(0x4044b);
                    Check(line.rfind(value,0)==0 && line.size()>value.size() &&
                          static_cast<unsigned char>(line[value.size()])>=0x80,"Wrong queue length");
                } else {
                    Check(visit.messages.count(draw?0x9852:0x9861),"Missing Inu reaction");
                }
                if(camp) Check(visit.messages.count(ends[end]),"Wrong camp closing");
                if(end==6) Check(visit.messages.count(nested[extra]),"Wrong camp follow-up");
                if(end==7) visit.Expect(0x9e1f,pool.at(phrases[extra]));
                RecordProgram(seen,*trace);
            }
        }
    }
    Check(totals.direct==147 && totals.accepted==8 && references==162,"Missing Inu place stories");
    std::cout<<"Inu places 3 greetings 3 endings 20 numbers 6 answers "<<totals.accepted
             <<" references "<<references<<" returned "<<totals.direct<<std::endl;
}

// Field 9 of the player controls which of two lookups or lessons runs.
// A displayed string alone is ambiguous when both choose the same word.
void CheckInuProfileReplies(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                            const recovered::PackageView& font,unsigned gender,ObservedProgram& seen) {
    const std::string first="\x82\xdd\x82\xb3";
    struct Topic {
        unsigned rank,entry,site0,site1;
        Answers widths;
        int category{},detail{};
        unsigned deferred_line{};
    };
    Check(base.vocabulary().FieldInt(600,9)==(gender?1:2),"Wrong Inu player attributes");
    Counts totals;
    for(const auto& item:std::array<Topic,11>{{
        {511,0x1493c,0x149d3,0x149ec,{}},
        {452,0x1a578,0x1a5c8,0x1a5e1,{}},
        {368,0x232ef,0x23573,0x2358c,{2}},
        {267,0x310db,0x31345,0x3135b,{3}},
        {107,0x47755,0x4788f,0x478c9,{}},
        {261,0x3244e,0x324ff,0x3250b,{2,8,5,2},4,34},
        {253,0x33788,0x33856,0x33862,{3,8,7,5},4,6},
        {237,0x35cfa,0x35d96,0x35da2,{2,8,8,4,5},1,18},
        {231,0x36b49,0x36c14,0x36c20,{2,8,8,4,5},1,18},
        {318,0x2abfa,0x2ac5e,0x2ac77,{3,3,8,8,4,5},1,18,0x2ac95},
        {314,0x2b2ea,0x2b352,0x2b36b,{3,8,8,4,5},1,18,0x2b389}
    }}) {
        auto talk=base;
        const auto trace=talk_sweep::Track(talk,true);
        Paths path{Draws::zero,false,false};
        path.quiz_choices=item.widths;
        auto after=std::make_unique<ReturnedVisit>();
        TopicProbe visit;
        if(item.category) visit.entries={first};
        RunPath(std::move(talk),actor,font,3,base.fallback_list().CandidateCount(),
                item.rank,item.entry,path,Answers(item.widths.size()),totals,nullptr,after.get(),&visit);
        unsigned choices=0;
        for(const auto& op:trace->program) if(op.site==item.site0 || op.site==item.site1) {
            Check(op.opcode==0x20 && op.site==(gender?item.site1:item.site0),"Wrong Inu profile call");
            ++choices;
        }
        Check(choices==1 && after->talk.learned_word_serial()==unsigned(item.category!=0),
              "Missing Inu profile choice");
        const auto& words=after->talk.vocabulary();
        if(item.category) {
            const int expected=item.rank==253?(gender?261:262):(gender?266:265);
            Check(words.FindWritten(first)==163 && words.FieldInt(163,7)==item.category &&
                  words.FieldInt(163,8)==item.detail && words.FieldInt(163,9)==expected,
                  "Wrong Inu profile lesson");
        }
        RecordProgram(seen,*trace);
        if(!item.deferred_line) continue;
        const auto request=TakeDeferred(after->talk,item.entry,item.rank);
        Check(!visit.messages.count(item.deferred_line),"Inu skipped the deferred question");
        for(unsigned answer:{0u,1u}) {
            auto replay=after->talk;
            replay.vocabulary().BeginConversation();
            const auto follow=talk_sweep::Track(replay,true);
            TopicProbe reply;
            Paths queued{Draws::zero,false,true};
            queued.quiz_choices={2};
            auto done=std::make_unique<ReturnedVisit>();
            RunPath(std::move(replay),after->body,font,3,0,0,item.entry,queued,{answer},
                    totals,&request,done.get(),&reply);
            reply.Expect(item.deferred_line,first);
            const auto& operands=reply.operands.at(item.deferred_line);
            Check(!operands.empty() && operands.front().row==163 && operands.front().field==13 &&
                  done->talk.learned_word_serial()==1 && done->talk.TakeTopicEnqueues().empty(),
                  "Wrong name in queued Inu question");
            RecordProgram(seen,*follow);
        }
    }
    Check(totals.direct==15 && totals.accepted==35,"Incomplete Inu profile questions");
    std::cout<<"Inu profile "<<gender<<" topics 11 lessons 6 queued 4 answers "<<totals.accepted
             <<" returned "<<totals.direct<<std::endl;
}

// An accepted second offer opens a new editor. Check the first and
// second words separately, even if they share the same line of dialogue.
void CheckInuReplies(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                     const recovered::PackageView& font,ObservedProgram& seen) {
    const std::string first="\x82\xdd\x82\xb3",second="\x82\xca\x82\xcc";
    struct Topic {
        unsigned rank,entry,first_site,second_site;
        int category,detail,next_category,next_detail;
        unsigned reactions;
        bool thanks;
        Answers widths;
    };
    const Topic topics[]{
        {262,0x320d9,0x3219a,0x322b1,4096,2,1,514,1,true,{2,2,5,2,8,4,2,5}},     // Comic
        {256,0x32f7c,0x330b9,0x330b9,64,6,128,2,0,true,{2,4,2,2,8,3,4,2,5}},   // Shop
        {254,0x333bf,0x3346a,0x335ae,2048,20,1,514,0,true,{2,2,2,8,4,2,5,5}},   // Animation
        {230,0x36f2e,0x36fa8,0x37068,2048,2,1,514,1,true,{3,2,5,2,8,4,2,5,5}},  // Film
        {222,0x382d1,0x3837f,0x383f8,1024,4,1,18,1,false,{2,2,5,3,8,8,4,2,5,5}},// Song
        {215,0x3914f,0x39357,0x39357,32768,2,1,18,2,true,{2,2,2,8,8,4,2,5}}      // Joke
    };
    Counts totals;
    for(const auto& item:topics) {
        const unsigned combinations=item.reactions==2?9:item.reactions?3:1;
        for(unsigned draw=0;draw<combinations;++draw) for(unsigned ending=0;ending<(item.thanks?12u:1u);++ending) {
            auto talk=base;
            const auto trace=talk_sweep::Track(talk,true);
            Paths path{Draws::zero,false,false};
            path.quiz_choices=item.widths;
            TopicProbe visit;
            visit.entries={first,second};
            if(item.reactions) visit.draws[0x98fb]={3,draw%3};
            if(item.reactions==2) visit.draws.at(0x98fb).second=draw/3;
            if(item.thanks) visit.draws[0x9fda]={12,ending};
            auto after=std::make_unique<ReturnedVisit>();
            RunPath(std::move(talk),actor,font,3,base.fallback_list().CandidateCount(),
                    item.rank,item.entry,path,Answers(item.widths.size()),totals,nullptr,after.get(),&visit);
            const auto& words=after->talk.vocabulary();
            Check(after->talk.learned_word_serial()==2 && words.FindWritten(first)==163 &&
                  words.FindWritten(second)==164 && words.FieldInt(163,7)==item.category &&
                  words.FieldInt(163,8)==item.detail && words.FieldInt(164,7)==item.next_category &&
                  words.FieldInt(164,8)==item.next_detail && !words.HasField(165,0),
                  "Wrong Inu lesson pair");
            const auto check=[&](unsigned site,const std::string& text,int row,unsigned field) {
                visit.Expect(site,text);
                const auto& fields=visit.operands.at(site);
                Check(std::count_if(fields.begin(),fields.end(),[&](const auto& word) {
                    return word.row==row && word.field==field;
                })==1,"Inu used a different word");
            };
            check(item.first_site,first,163,1);
            check(item.second_site,second,164,item.next_category==1?13:1);
            unsigned response=0,closing=0;
            for(const auto& op:trace->program) {
                if(op.site==0x98fc) {
                    Check(op.opcode==0x13 && op.arm==1+(response?draw/3:draw%3),"Wrong Inu reaction");
                    ++response;
                } else if(op.site==0x9fdb) {
                    Check(op.opcode==0x13 && op.arm==1+ending,"Wrong Inu closing");
                    ++closing;
                }
            }
            Check(response==item.reactions && closing==unsigned(item.thanks) &&
                  visit.messages.count(0xa1e2)==closing && visit.messages.count(0xa1f3)==closing &&
                  visit.messages.count(0xa205)==closing,"Missing Inu reply");
            RecordProgram(seen,*trace);
        }
    }
    Check(totals.direct==207 && totals.accepted==1710,"Missing paired editor conversations");
    std::cout<<"Inu paired topics 6 reactions 3 closings 12 entries 414 answers "<<totals.accepted
             <<" returned "<<totals.direct<<std::endl;
}

// Busy and free time both open a lesson. Their follow-up references use
// different word types from the one supplied during this conversation.
void CheckToroFreeTime(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                       const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned topic=0x16fb9;
    const std::string action="\x82\xdd\x82\xb3";
    unsigned answers=0,lessons=0;
    for(unsigned idle=0;idle<2;++idle) for(unsigned mode=0;mode<3;++mode) {
        auto state=std::make_unique<ReturnedVisit>(ReturnedVisit{base,actor});
        const auto trace=talk_sweep::Track(state->talk,true);
        const auto& before=state->talk.vocabulary();
        unsigned prep=0;
        if(mode==2) {
            prep=capacity_test::Lesson(state->talk,state->body,font,0,163,false,idle?8:17);
            Check(before.MatchesPredicate(163,idle?0x417d:0x4159),"Wrong free time lesson");
        }
        TopicProbe visit;
        visit.entries={mode?action:std::string{}};
        auto list=state->talk.fallback_list();
        const auto count=list.CandidateCount();
        Check(list.Consume(1032)==topic,"Wrong free time rank");
        Counts result;
        Paths path{Draws::zero,false,false};
        auto after=std::make_unique<ReturnedVisit>();
        path.quiz_choices=mode?Answers{2,3,3,4,6,2,5}:Answers{2,3};
        Answers choices(path.quiz_choices.size());
        choices.front()=idle;
        RunPath(state->talk,state->body,font,0,count,1032,topic,path,choices,result,nullptr,after.get(),&visit);
        const auto& words=after->talk.vocabulary();
        Check(result.direct==1 && after->talk.learned_word_serial()==mode &&
              result.accepted==choices.size() && visit.messages.count(idle?0x170e1:0x16ff9),
              "Missing free time question or reply");
        if(mode) {
            const int row=162+mode;
            const int related=mode==2?163:idle?23:60;
            Check(words.FindWritten(action)==row && words.FieldInt(row,7)==32 && words.FieldInt(row,8)==18 &&
                  words.MatchesPredicate(row,idle?0x416e:0x414d) &&
                  words.MatchesPredicate(related,idle?0x417d:0x4159),"Wrong activity or follow-up class");
            const auto used=[&](unsigned site,int expected,unsigned local) {
                visit.Expect(site,std::string(words.FieldText(expected,1)));
                const auto& fields=visit.operands.at(site);
                Check(fields.size()==1 && fields[0].row==expected && fields[0].field==1 &&
                      fields[0].local==local,"Wrong word in Toro's reply");
            };
            used(idle?0x17161:0x17064,row,2);
            used(idle?0x17179:0x170ae,related,3);
            if(idle) used(0x171aa,row,2);
        } else {
            Check(words.FindWritten(action)==-1 && !words.HasField(163,0) &&
                  !visit.messages.count(0x17064) && !visit.messages.count(0x17161),
                  "The cancelled lesson still produced a reply");
        }
        RecordProgram(seen,*trace);
        answers+=result.accepted;
        lessons+=prep;
    }
    std::cout<<"Toro free time replies 2 prep "<<lessons<<" answers "<<answers
             <<" editor words 4 cancelled 2 returned 6"<<std::endl;
}

// An invitation to a show starts by asking for the name of a place.
// Only the queued contact gets to use that place and announce the show.
void CheckUsagiShowplace(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                         const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned phrases[]{0x920d,0x9214,0x921d,0x9226,0x922f,0x923c,0x9243};
    constexpr unsigned topic=0x41cff;
    const auto& pool=talk_sweep::ReadSpeech(base).pool;
    const std::string place="\x82\xdd\x82\xb3";
    auto first=base;
    const auto initial=talk_sweep::Track(first,true);
    auto student=std::make_unique<ReturnedVisit>();
    auto list=base.fallback_list();
    const auto count=list.CandidateCount();
    Check(list.Consume(119)==topic && !base.vocabulary().CountMatches(0x7199),"Wrong show invitation");
    Counts totals;
    Paths lesson{Draws::zero,false,false};
    TopicProbe entry;
    entry.entries={place};
    RunPath(std::move(first),actor,font,2,count,119,topic,lesson,{},totals,nullptr,student.get(),&entry);
    const auto& words=student->talk.vocabulary();
    Check(totals.direct==1 && totals.accepted==3 && !entry.messages.count(0x41d7d) &&
          student->talk.learned_word_serial()==1 && words.FindWritten(place)==163 &&
          words.FieldInt(163,7)==64 && words.FieldInt(163,8)==0x120 && words.MatchesPredicate(163,0x7199),
          "Wrong location after the lesson");
    const auto request=TakeDeferred(student->talk,topic,119);
    RecordProgram(seen,*initial);
    unsigned returned=0;
    for(unsigned phrase=0;phrase<std::size(phrases);++phrase) for(unsigned intro=0;intro<2;++intro) {
        auto talk=student->talk;
        talk.vocabulary().BeginConversation();
        const auto trace=talk_sweep::Track(talk,true);
        Counts result;
        Paths path{Draws::zero,false,true};
        TopicProbe visit;
        visit.draws[0x41d72]={7,phrase,0,talk_sweep::Kind::phrase};
        visit.draws[0x9b34]={2,intro};
        std::unique_ptr<ReturnedVisit> after;
        if(!phrase && !intro) after=std::make_unique<ReturnedVisit>();
        RunPath(std::move(talk),student->body,font,2,0,0,topic,path,{},result,&request,after.get(),&visit);
        Check(result.direct==1 && !result.accepted && visit.draws.at(0x41d72).used==1 &&
              visit.draws.at(0x9b34).used==1 && visit.messages.count(intro?0x9b5c:0x9b3d),
              "Missing show announcement");
        for(unsigned site:{0x41da0u,0x41dbbu}) {
            visit.Expect(site,place);
            const auto& fields=visit.operands.at(site);
            Check(fields.size()==1 && fields[0].row==163 && fields[0].local==1 && fields[0].field==1,
                  "Wrong place in show announcement");
        }
        visit.Expect(0x41ded,pool.at(phrases[phrase]));
        if(after) {
            // The show has occurred. The current place now satisfies the
            // first filter of a separate topic, but its second filter is empty.
            auto roster=base.fallback_list();
            constexpr unsigned followup=0x2c540;
            const auto& retained=after->talk.vocabulary();
            Check(roster.Consume(296)==followup && retained.MatchesPredicate(163,0x598c) &&
                  !retained.CountMatches(0x599b),"Unexpected words after the announcement");
            CheckUnfinishedWord(*after,font,2,PlaceRank(after->talk,followup),1,seen);
        }
        RecordProgram(seen,*trace);
        ++returned;
    }
    std::cout<<"Usagi showplace answers 3 row 163 queued 1 phrases 7 introductions 2 returned "<<returned<<std::endl;
}

// Keep the first word if the player leaves the second editor blank.
// A topic can quote either word, or save the first one in a contact note
// while displaying the second. Inline strings are separate from messages.
void CheckUsagiEditors(const gameplay::RoomTalkState& base,const gameplay::ColdRoomActor& actor,
                       const recovered::PackageView& font,ObservedProgram& seen) {
    constexpr unsigned star=(1<<6)|1|(1<<17)|(1<<14)|(1<<19)|(1<<21);
    struct Word { int category,kind,preference,yes,asked; };
    struct Pair { unsigned rank,entry,finish; Word first,second; };
    constexpr Pair pairs[]{
        {152,0x3edae,0x3ef66,{1,18,132,star,star},{1,18,528,0,192}},
        {151,0x3ef8a,0x3f171,{1,18,132,star,star},{1,18,528,0,192}},
        {188,0x3a007,0x3a1d9,{32768,2,66,128,128},{1,18,66,128,128}},
        {164,0x3ccaf,0x3ce95,{1024,4,132,2,2},{1,34,66,2,2}},
        {192,0x39591,0x3985b,{512,2,66,128,128},{}},
    };
    const std::string first="\x82\xdd\x82\xb3",second="\x82\xe4\x82\xe8";
    unsigned answers=0,lessons=0,notes=0,returns=0;
    for(const auto& item:pairs) {
        const bool pet=item.rank==192;
        // Two celebrity questions, a joke and a song each have two editors.
        // The pet question has one, with separate follow-ups for owners.
        for(unsigned mode=0;mode<(pet?5u:3u);++mode) {
            const bool owner=pet && mode>=2;
            const unsigned written=pet?(mode!=1 && mode!=4):2-mode;
            auto talk=base;
            const auto trace=talk_sweep::Track(talk,true);
            Counts totals;
            Paths path{Draws::zero,false,false};
            auto list=talk.fallback_list();
            const auto count=list.CandidateCount();
            Check(list.Consume(item.rank)==item.entry,"Unexpected editor question");
            auto state=std::make_unique<ReturnedVisit>();
            TopicProbe visit;
            if(written) visit.entries.push_back(first);
            if(written==2) visit.entries.push_back(second);
            if(written<(pet?1u:2u)) visit.entries.emplace_back();
            if(pet || item.rank==164) path.quiz_choices={2};
            for(unsigned editor=0;editor<visit.entries.size();++editor) {
                path.quiz_choices.push_back(3);
                if(editor>=written) break;
                if(pet || (item.rank==164 && !editor)) path.quiz_choices.push_back(2);
                else if(item.rank==188 && !editor) path.quiz_choices.push_back(2);
                else {
                    if(item.rank==188) path.quiz_choices.push_back(3);
                    if(item.rank!=164) path.quiz_choices.push_back(8);
                    path.quiz_choices.insert(path.quiz_choices.end(),{8,4,2,5});
                }
            }
            if(owner && written) path.quiz_choices.push_back(2);
            Answers choices(path.quiz_choices.size());
            if(pet && !owner) choices.front()=1;
            if(pet && mode==3) choices.back()=1;
            RunPath(std::move(talk),actor,font,2,count,item.rank,item.entry,path,choices,totals,
                    nullptr,state.get(),&visit);
            const auto& words=state->talk.vocabulary();
            Check(totals.direct==1 && totals.accepted==choices.size() &&
                  state->talk.learned_word_serial()==written && !words.HasField(163+written,0),
                  "Missing editor return or cancelled row still present");
            for(unsigned i=0;i<written;++i) {
                const auto row=163+i;
                const auto& text=visit.entries[i];
                auto expected=i?item.second:item.first;
                if(owner) expected.yes=expected.asked=130;
                Check(words.FindWritten(text)==int(row) && words.FieldText(row,2)==text &&
                      words.FieldInt(row,7)==expected.category && words.FieldInt(row,8)==expected.kind &&
                      words.FieldInt(row,12)==expected.preference && words.FieldInt(row,14)==expected.yes &&
                      words.FieldInt(row,15)==expected.asked,"Wrong word or traits after Usagi's questions");
            }
            const auto bank=state->talk.ContactHistoryTables();
            const unsigned saved=item.rank==188?unsigned(written==2):item.rank==164?unsigned(written>0):written;
            const auto& cells=bank[0].children.at(0).children;
            Check(cells.size()==5,"Wrong contact note capacity");
            for(unsigned i=0;i<cells.size();++i) {
                const auto& note=cells[i];
                if(i<saved) Check(note.word==0x60000000 && note.text.find(visit.entries[i])!=std::string::npos,
                                  "Missing taught word in a contact note");
                else Check(note.text.empty(),"A cancelled or unused word left a note");
            }
            if(written) {
                if(pet) {
                    visit.Expect(owner?0x396b3:0x3985b,first);
                    if(owner) Check(visit.messages.count(mode==3?0x39753:0x396fa),"Missing pet reply");
                } else if(item.rank==188) {
                    visit.Expect(0x3a0e0,first);
                    visit.Expect(0x3a11b,first);
                    if(written==2) visit.Expect(item.finish,second);
                }
            }
            if(!pet) Check(visit.messages.count(item.finish)==(written==2),"Wrong editor conclusion");
            RecordProgram(seen,*trace);
            answers+=totals.accepted;
            lessons+=written;
            notes+=saved;
            ++returns;
        }
    }
    std::cout<<"Usagi editors topics 5 returns "<<returns<<" answers "<<answers
             <<" learned "<<lessons<<" notes "<<notes<<std::endl;
}
