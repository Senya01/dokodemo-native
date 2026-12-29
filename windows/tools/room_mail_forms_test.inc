// Include after room_friend_request_test.inc in room_friends_tests.cpp.
// The two local controllers meet at GAME49. Only the transport and actor
// readiness are supplied here. Requests, replies and reports run in KSC.
namespace mail_forms {
using namespace gameplay;

struct Form {
    unsigned menu,choice;
    bool disclose;
    unsigned Flag() const { return menu==2?0x400u:menu==3?0x800u:0x20000u; }
    unsigned Mark() const { return menu==2?1u:menu==3?2u:0x40u; }
};
struct Note {
    unsigned flags=0;
    std::string subject,reply;
    unsigned date=0;
    Note Sent() const { auto copy=*this; if(flags) copy.flags|=1; return copy; }
    Note Received() const { auto copy=*this; if(flags) copy.flags=(flags&~3u)|4u; return copy; }
};

// Each case uses a single directed row. Check every other slot as well,
// including the text backing a cleared cell and the sender's reserved row.
void CheckFields(const Note& expected,unsigned minute,unsigned field,unsigned word,std::string_view text) {
    std::string_view label;
    if(field==3) label=expected.subject;
    if(field==4) label=expected.reply;
    unsigned tag=0;
    if(expected.flags) {
        if(field==0) tag=expected.flags;
        if(field==1) tag=0x20000259u;
        if(field==2) tag=0x30000000u|minute;
        if(field==5) tag=expected.date;
        if(!label.empty()) tag=0x50000000u;
    }
    if(word!=tag || text!=label)
        throw std::runtime_error("Wrong mail form field "+std::to_string(field)+
                                 " expected "+std::to_string(tag)+" got "+std::to_string(word));
}

struct ProfileFields {
    int gender, month, day, blood;
};

struct Side {
    const recovered::PackageView& font;
    unsigned actor,id,minute=0,marks=0,asks=0,returns=0;
    std::string expected_phone;
    RoomTalkState talk;
    RoomInventory bag;
    recovered::RngNativeOwner rng;
    std::map<unsigned,std::string> messages;

    Side(const std::filesystem::path& media,const recovered::PackageView& face,unsigned species,bool responder,
         std::optional<ProfileFields> fields=std::nullopt)
        : font(face),actor(species),id(0x08001000u+species) {
        ProfileText nickname,name,phone;
        Check(nickname.Assign("POKE") && name.Assign(responder?"MINA":"NANA") &&
              phone.Assign(responder?"000-0001":"000-0002"),"Cannot name mail profiles");
        const auto info=fields.value_or(ProfileFields{responder?2:1,1,1,1});
        const auto profile=AdoptProfile(actor,nickname,name,info.gender,responder?1980:1990,info.month,info.day,info.blood,phone,
                             {0,0,0,12,19,11,2026});
        std::string error;
        if(!talk.Load(media,profile,error) || !bag.Load(media.parent_path(),error)) throw std::runtime_error(error);
        rng.ApplyInitializerTimeT32(168,actor+1,"Card mail forms");
        talk.SetCalendarMinute(14140080);
        talk.vocabulary().StartActorScript(rng.NextC3234(),&rng);
        talk.EnterWithoutIntroduction();
        talk.SetRoomDay(1);
        talk.EnablePeerMeetings();
    }

    void Queue(const Note& expected={}) const {
        const auto& words=talk.vocabulary();
        const Note empty;
        for(unsigned row=0;row<RoomVocabulary::question_slots;++row)
            for(unsigned k=0;k<7;++k)
                CheckFields(row?empty:expected,minute,k,words.QuestionField(row,k),words.QuestionText(row,k));
    }

    void Tick(unsigned buttons=0) {
        if(auto bound=talk.random_requested()) {
            Check(*bound>0,"Empty mail random draw");
            talk.SupplyRandom(rng.NextC3234()%*bound);
        }
        talk.Step(buttons,true,true,&font,false,{},&rng);
        if(!talk.error().empty()) throw std::runtime_error(talk.error());
        if(auto pc=talk.ordinary_frontier()) throw std::runtime_error("Mail source frontier "+std::to_string(*pc));
        Check(!talk.gift_requested() && !talk.inventory_requested() && !talk.word_entry_requested(),
              "Unexpected modal during card mail");
        if(talk.visible()) messages[talk.message_pc()]=std::string(talk.text());
    }

    std::string Ask(unsigned count,unsigned number) {
        for(unsigned i=0;i<8000 && !talk.answer_interactive();++i) {
            Check(!talk.finished() && !talk.meeting_request(),"Missing mail question");
            Tick();
        }
        const auto& labels=talk.answer_options();
        Check(talk.answer_interactive() && labels.size()==count && !labels.at(number-1).empty(),
              "Wrong card mail options");
        const auto selected=labels.at(number-1);
        for(unsigned i=0;i<count && talk.answer_cursor()!=number-1;++i) {
            Tick(0x40); Tick();
        }
        Check(talk.answer_cursor()==number-1,"Lost mail cursor");
        Tick(0x2000);
        Check(talk.answer_closing() && talk.last_answer()==int(number),"Lost mail choice");
        ++asks;
        Tick();
        return selected;
    }

    std::string Prepare(RoomFriendNotebook& book,const Form& form,unsigned time,unsigned reaction=0,
                        const Note& unread={}) {
        if(reaction) Queue(unread.Received());
        else Queue();
        minute=time;
        talk.SetCalendarMinute(minute);
        CustomQuestionVisit visit(talk,font);
        const auto choose=[&](unsigned count,unsigned number) {
            visit.WaitForAsk();
            const auto selected=talk.answer_options().at(number-1);
            visit.Choose(count,number-1,selected);
            Check(talk.last_answer()==int(number),"Lost form preparation choice");
            ++asks;
            return selected;
        };
        choose(3,2);
        Check(talk.TakeFriendsBanner()==true,"Missing request banner");
        choose(3,2);
        for(unsigned i=0;i<5000 && !talk.choosing_visitor();++i) {
            Check(!talk.finished() && !talk.answer_interactive(),"Missing form recipient picker");
            Tick();
        }
        Check(talk.choosing_visitor() && talk.TakeFriendsBanner()==false,"Missing form recipient handoff");
        book.Open(0,&talk.vocabulary(),RoomFriendNotebook::Purpose::choose_guest);
        book.Step(0,true,&rng);
        Check(book.ready() && book.count()==1 && book.selected_row()==601,"Wrong form recipient");
        book.Step(0x2000,true,&rng);
        Check(book.closing() && book.ChosenGuest()==601,"Lost form recipient");
        talk.FinishVisitorChoice(book.ChosenGuest());
        if(reaction) {
            messages.clear();
            Ask(2,reaction);
            visit.WaitForAsk();
            CheckReport(form,unread);
        }
        const auto topic=choose(6,form.menu);
        Check(talk.TakeFriendsBanner()==true,"Request menu did not reopen");
        choose(6,1);
        choose(3,3);
        visit.Finish();
        marks|=form.Mark();
        Check(talk.TakeFriendsBanner()==false && talk.friends_reset_contact_timer() &&
              talk.vocabulary().FriendCard(601).children.at(29).word==(0x20000000u|marks),
              "Missing directed request or card mark");
        return topic;
    }

    void Open(unsigned time) {
        minute=time;
        talk.SetCalendarMinute(minute);
        messages.clear();
        Check(!talk.TakeCardInterviewReturn() && talk.BeginFriendsExchange(7,bag),"Cannot begin card mail");
        Ask(5,1);
        for(unsigned i=0;i<8000 && !talk.meeting_request();++i) {
            Check(!talk.finished() && !talk.answer_interactive(),"Missing card handoff");
            Tick();
        }
        const auto ticket=talk.meeting_request();
        Check(ticket && ticket->mode==MeetingMode::cards && !ticket->venue,"Wrong card meeting venue");
    }

    KscSaveValue Offer(const KscSaveValue& peer,const Note& outgoing) {
        const auto note=talk.vocabulary().OfferCardQuestion(peer,rng);
        const auto sent=outgoing.Sent();
        Queue(sent);
        Check(note.word==0x90000007u && note.children.size()==7,"Wrong card mail envelope");
        for(unsigned k=0;k<7;++k) {
            const auto& v=note.children[k];
            Check(v.children.empty(),"Nested mail field");
            CheckFields(sent,minute,k,v.word,v.text);
        }
        return note;
    }

    void Receive(const KscSaveValue& card,const KscSaveValue& note,const Note& pending,unsigned visit,
                 bool disclose,bool peer_disclosed) {
        auto& words=talk.vocabulary();
        Check(words.ReceiveFriendCard(card)==601 && words.FieldInt(601,20)==int(visit),"Card visit lost its owner");
        words.ReceiveCardQuestion(601,note);
        Queue(pending);
        const auto stored=words.FriendCard(601);
        Check(stored.children[19].word==card.children.at(19).word &&
              stored.children[25].word==(peer_disclosed?0x50000000u:0u) &&
              stored.children[25].text==card.children.at(25).text &&
              stored.children[25].text.empty()!=peer_disclosed,"Wrong phone field on the received card");
        expected_phone=card.children[25].text;
        talk.FinishPeerMeeting(true,601,disclose);
        Check(!talk.meeting_request() && !talk.TakeCardInterviewReturn(),"Premature mail return");
        const auto greeting=Ask(2,1);
        // 69964 removes the reserved outgoing row before the repeat greeting.
        Queue((pending.flags&1u)?Note{}:pending);
        if(visit==1) {
            Ask(5,1);
            Ask(7,1);
        } else if(visit<=10 || visit%10==0) {
            const auto digits=std::to_string(visit);
            Check(greeting.size()==18+digits.size() && greeting.compare(9,digits.size(),digits)==0,
                  "Wrong visit count in the mail greeting");
        } else Check(greeting.size()==14,"Wrong short mail greeting");
    }

    Note Answer(const Form& form,const std::string& topic) {
        Note answer;
        if(form.menu==3) {
            // C3F8 asks about the phone, then chooses a message using L1,
            // independently of the player's response to this second ASK.
            Ask(2,form.choice);
            answer.flags=0x20600012u;
            return answer;
        }
        Ask(2,1); // BD95 asks the player to listen to the question.
        answer.flags=0x20200012u|form.Flag();
        if(form.menu==2) {
            answer.subject=topic;
            answer.reply=Ask(3,form.choice);
            if(form.choice==1) {
                constexpr unsigned previews[]{0xc359,0xce79,0xc248,0xd025,0xcc95};
                // Reject February 29 and April 30, then submit December 31.
                // The profile is January 1. F925 takes just its year.
                for(unsigned month:{2u,4u,12u}) {
                    const unsigned days=month==2?29:month==4?30:31;
                    const auto label=Ask(12,month);
                    const auto day=Ask(days,days);
                    Check(label.find(std::to_string(month))==0 && day==std::to_string(days) && topic.size()==6,
                          "Wrong birthday month or day");
                    const auto date=label+day+topic.substr(topic.size()-2);
                    Ask(2,month==12?1:2);
                    Check(messages.at(previews[actor]).find(date)==0,"Incorrect birthday preview");
                    answer.reply=date;
                }
                answer.date=0x20801231u;
            }
        } else {
            const auto option=Ask(4,form.choice);
            answer.reply=option;
            if(form.choice==4) {
                // In 10046 the saved reply inserts a space after the particle
                // and omits the final two characters of the visible option.
                const auto name="\x16"+talk.vocabulary().DisplayName(601)+"\x16";
                Check(option.find(name)==0 && option.size()==name.size()+10,"Wrong partner in fourth option");
                answer.reply=option.substr(0,name.size()+2)+" "+option.substr(name.size()+2,4);
            }
        }
        return answer;
    }

    void Finish(unsigned visit) {
        bool returned=false;
        for(unsigned i=0;i<12000 && !talk.finished();++i) {
            Check(!talk.answer_interactive() && !talk.meeting_request(),"Extra mail choice or transport request");
            Tick();
            if(const auto row=talk.TakeCardInterviewReturn()) {
                Check(!returned && *row==601 && !talk.finished() && !talk.counted_contact() &&
                      !talk.friends_reset_contact_timer(),"Unbalanced mail interview");
                ++returns;
                returned=true;
            }
        }
        const auto& words=talk.vocabulary();
        Check(returned && returns==visit && talk.finished() && talk.ordinary_source_return() &&
              talk.counted_contact() && talk.friends_reset_contact_timer() && !talk.TakeVisitorContact() &&
              !talk.TakeCardInterviewReturn() && !talk.meeting_request() && CountIntroductionFriends(words)==1 &&
              words.HasField(601,13) && words.DisplayName(601)==words.FieldText(601,1) &&
              words.FieldInt(601,20)==int(visit) && words.FriendCard(601).children.at(25).text==expected_phone &&
              words.HasField(601,25)==!expected_phone.empty(),"Card mail failed to return to the room");
    }

    void CheckAnswer(const Form& form,const std::string& topic,Note& answer) const {
        const auto& words=talk.vocabulary();
        if(form.menu==3) {
            constexpr unsigned shared[]{0xb92d,0xc468,0xb869,0xc5b2,0xc27a};
            constexpr unsigned private_reply[]{0xb958,0xc491,0xb88f,0xc5dd,0xc2a8};
            Check(messages.count(shared[actor])==unsigned(form.disclose) &&
                  messages.count(private_reply[actor])==unsigned(!form.disclose),
                  "The phone dialog ignored the local disclosure decision");
        } else if(form.menu==4) {
            // The compact menu label and the longer question begin with
            // the same two characters. Carry the whole question to the report.
            answer.subject=words.QuestionText(0,3);
            Check(topic.size()==10 && answer.subject.size()==14 &&
                  answer.subject.compare(0,4,topic,0,4)==0,"Wrong partner question");
        }
        Check(!words.HasField(601,29) && words.FriendCard(601).children.at(23).word==0x20900101u,
              "Answering a card request wrote visitor traits or the sender's birthday");
        Queue(answer);
    }

    void CheckReport(const Form& form,const Note& answer) const {
        constexpr unsigned phone[]{0xb99b,0xc4d7,0xb8df,0xc62b,0xc2e9};
        constexpr unsigned friend_name[]{0xb829,0xc352,0xb75e,0xc4b3,0xc15f};
        constexpr unsigned subject[]{0xb837,0xc35c,0xb76c,0xc4bf,0xc16b};
        constexpr unsigned reply[]{0xb853,0xc37c,0xb788,0xc4db,0xc18b};
        const auto& words=talk.vocabulary();
        const auto name=words.DisplayName(601);
        if(form.menu==3) {
            Check(messages.at(phone[actor]).find(name)!=std::string::npos && !messages.count(reply[actor]),
                  "Wrong phone acknowledgment");
        } else {
            Check(messages.at(friend_name[actor]).find(name)!=std::string::npos &&
                  messages.at(subject[actor]).find(answer.subject)!=std::string::npos &&
                  messages.at(reply[actor]).find(answer.reply)!=std::string::npos,
                  "Wrong mail report name, subject or answer");
        }
        const auto card=words.FriendCard(601);
        const unsigned birthday=form.menu!=2 || form.choice==3 ? 0x20800101u : form.choice==1 ? answer.date : 0;
        Check(card.children.at(23).word==birthday && card.children.at(29).word==(marks?(0x20000000u|marks):0u),
              "Report lost the birthday decision or changed request marks");
        Queue();
    }
};

// Offer both records before either notebook is updated. On the third
// meeting the reply goes back with a fresh, independent card decision.
void Transfer(Side& from,Side& to,unsigned time,unsigned source_visit,unsigned target_visit,
              const Note& outgoing,bool from_shares=false,bool to_shares=false) {
    from.Queue(outgoing);
    to.Queue();
    from.Open(time);
    to.Open(time+1);
    const auto source=from.talk.vocabulary().OfferFriendCard(from_shares,from.id);
    const auto target=to.talk.vocabulary().OfferFriendCard(to_shares,to.id);
    const auto sent=from.Offer(target,outgoing);
    const auto empty=to.Offer(source,{});
    from.Receive(target,empty,outgoing.Sent(),source_visit,from_shares,to_shares);
    to.Receive(source,sent,outgoing.Received(),target_visit,to_shares,from_shares);
}

void Exchange(Side& from,Side& to,unsigned visit,const Note& outgoing,bool from_shares,bool to_shares) {
    Transfer(from,to,14140080+4*visit,visit,visit,outgoing,from_shares,to_shares);
}

// The sender loses this card after sending a request. The answer still
// arrives with the next card. Its first interview leaves the row unread.
void RepeatedForm(const std::filesystem::path& media,const recovered::PackageView& font,
                  unsigned actor,const Form& form,ObservedProgram& requests,ObservedProgram& replies) {
    auto from=std::make_unique<Side>(media,font,(actor+1)%5,false);
    auto to=std::make_unique<Side>(media,font,actor,true);
    RoomFriendNotebook book;
    std::string error;
    if(!book.Load(media.parent_path()/"notebook",error)) throw std::runtime_error(error);
    Exchange(*from,*to,1,{},false,false);
    from->Finish(1);
    to->Finish(1);
    const auto sent=from->talk.TraceProgram();
    const auto received=to->talk.TraceProgram();
    const auto topic=from->Prepare(book,form,14140086);
    const Note request{0x20200002u|form.Flag(),{},{},0};
    Exchange(*from,*to,2,request,false,false);
    from->Finish(2);
    from->Queue();
    auto answer=to->Answer(form,topic);
    to->Finish(2);
    to->CheckAnswer(form,topic,answer);
    Check(from->talk.ForgetFriend(1) && !from->talk.vocabulary().HasField(601,1) &&
          to->talk.vocabulary().HasField(601,1),"Failed to remove just the sender's card");
    from->marks=from->returns=0;
    Transfer(*to,*from,14140092,3,1,answer);
    to->Finish(3);
    from->Finish(1);
    to->Queue();
    from->Queue(answer.Received());

    // Each reaction starts at the same actual unread row. Do not mix
    // either fork into the observers of the first three visits.
    RecordProgram(requests,*sent);
    RecordProgram(replies,*received);
    for(unsigned choice:{1u,2u}) {
        auto check=std::make_unique<Side>(*from);
        auto peer=std::make_unique<Side>(*to);
        const auto retry=talk_sweep::Track(check->talk,true);
        const auto inbox=talk_sweep::Track(peer->talk,true);
        const auto label=check->Prepare(book,form,14140094,choice,answer);
        Check(label==topic,"Reopened a different form");
        Transfer(*check,*peer,14140096,2,4,request);
        check->Finish(2);
        check->Queue();
        // Change the answer so a stale report cannot satisfy this check.
        const Form other{form.menu,(form.menu==2?3u:5u)-form.choice,false};
        auto fresh=peer->Answer(other,label);
        peer->Finish(4);
        peer->CheckAnswer(other,label,fresh);
        Check(fresh.subject==answer.subject && fresh.reply!=answer.reply,"Repeated the old card answer");
        Transfer(*peer,*check,14140100,5,3,fresh);
        peer->Finish(5);
        peer->Queue();
        check->Ask(2,3-choice);
        check->Finish(3);
        check->CheckReport(other,fresh);
        std::cout<<"card-retry sender="<<check->actor<<" recipient="<<peer->actor
                 <<" form="<<form.menu<<" previous="<<form.choice<<" first_reaction="<<choice
                 <<" replacement="<<other.choice<<" next_reaction="<<3-choice
                 <<" visits="<<check->returns<<','<<peer->returns<<" queues=0,0\n";
        RecordProgram(requests,*retry);
        RecordProgram(replies,*inbox);
    }
    from->Queue(answer.Received());
    to->Queue();
}

} // namespace mail_forms

void CheckMailForms(const std::filesystem::path& media,const recovered::PackageView& font,unsigned actor) {
    using namespace mail_forms;
    Check(actor<5,"Unknown mail form actor");
    const auto sender=std::make_unique<Side>(media,font,(actor+1)%5,false);
    const auto receiver=std::make_unique<Side>(media,font,actor,true);
    gameplay::RoomFriendNotebook book;
    std::string error;
    if(!book.Load(media.parent_path()/"notebook",error)) throw std::runtime_error(error);
    unsigned visit=1,delivered=0;
    Exchange(*sender,*receiver,visit,{},false,false);
    sender->Finish(visit);
    receiver->Finish(visit);
    const auto sent=sender->talk.TraceProgram();
    const auto received=receiver->talk.TraceProgram();
    constexpr Form forms[]{
        {2,1,false},{2,2,false},{2,3,false},
        {3,1,false},{3,2,false},{3,1,true},{3,2,true},
        {4,1,false},{4,2,false},{4,3,false},{4,4,false}
    };
    for(const auto& form:forms) {
        try {
            const auto topic=sender->Prepare(book,form,14140080+4*visit+2);
            const Note request{0x20200002u|form.Flag(),{},{},0};
            const bool opposite=form.menu==3 && !form.disclose;
            Exchange(*sender,*receiver,++visit,request,opposite,form.disclose);
            sender->Finish(visit);
            sender->Queue();
            auto answer=receiver->Answer(form,topic);
            receiver->Finish(visit);
            receiver->CheckAnswer(form,topic,answer);

            Exchange(*receiver,*sender,++visit,answer,opposite,form.disclose);
            receiver->Finish(visit);
            receiver->Queue();
            // The general report asks for a reaction. C4AC does not.
            if(form.menu!=3) sender->Ask(2,form.choice%2?1:2);
            sender->Finish(visit);
            sender->CheckReport(form,answer);
            ++delivered;
        } catch(const std::exception& e) {
            throw std::runtime_error("Mail actor "+std::to_string(actor)+" form "+std::to_string(form.menu)+
                " answer "+std::to_string(form.choice)+" share "+std::to_string(form.disclose)+
                " visit "+std::to_string(visit)+" "+e.what());
        }
    }
    Check(visit==23 && delivered==11 && sender->asks==110 && receiver->asks==75 &&
          sender->returns==23 && receiver->returns==23,"Incomplete card mail forms");
    // The question and report live in the sender's script. The other
    // resident receives the request and owns the reply across the same visits.
    ObservedProgram requests,replies;
    RecordProgram(requests,*sent);
    RecordProgram(replies,*received);
    for(const Form form: {Form{2,1,false},Form{2,2,false},Form{4,1,false},Form{4,4,false}}) {
        try {
            RepeatedForm(media,font,actor,form,requests,replies);
        } catch(const std::exception& e) {
            throw std::runtime_error("Repeated form actor "+std::to_string(actor)+" menu "+
                                     std::to_string(form.menu)+" "+e.what());
        }
    }
    roster_sweep::WriteCommands(requests,sender->actor,roster_sweep::Profile::form_sender);
    roster_sweep::WriteCommands(replies,receiver->actor,roster_sweep::Profile::form_recipient);
    std::cout<<"Actor "<<actor<<" mail forms birthday 3 previews 3 phone 4 relationship 4 reports "<<delivered
             <<" visits "<<visit<<" asks "<<sender->asks+receiver->asks
             <<" returns "<<sender->returns+receiver->returns<<std::endl;
}
