// Observe the room's real two-party route. Check the picture against the
// committed row after saving, independently of the presentation's state.
struct CardViewCheck {
    unsigned preview=0,approved=0,show=0,closing=0,closed=0,restore=0,returned=0,visits=0;
    unsigned stage=0,entry=0,placed=0,restored=0;
    int seat=-1;
    std::string owner,nickname;
    unsigned walk=0,idle=0,bow=0,greeting=0,introduction=0,home=0;
    std::array<int,3> room_actor{};
    bool asked=false,announced=false,reset=false,preview_checked=false;
    std::vector<std::uint8_t> entering,settled,background;
    dokodemo::gameplay::Cb2aScene scene;

    static auto Crop(const std::vector<std::uint8_t>& frame,std::size_t offset,
                     int left,int top,int right,int bottom) {
        std::vector<std::uint8_t> rgb;
        rgb.reserve((right-left)*(bottom-top)*3);
        for(int y=top;y<bottom;++y) for(int x=left;x<right;++x) {
            const auto at=offset+4*(y*512+x);
            rgb.insert(rgb.end(),frame.begin()+at,frame.begin()+at+3);
        }
        return rgb;
    }

    // Check the whole ink mask of each bubble on the real frame.
    // The projected anchor follows the actor. Align the first glyph
    // inside the centre window, independently of the rendering code.
    void CheckGreeting(const ResumeDayRoom& run,const std::vector<std::string>& lines,bool named) const {
        using namespace dokodemo::gameplay;
        std::string text;
        std::vector<std::uint8_t> expected(surface,255);
        int y=8;
        for(const auto& line : lines) {
            text+=line;
            DrawUiText(line,8,y,run.font,expected,0,{85,47,13});
            y+=18;
        }
        Require(!owner.empty() && !nickname.empty() && lines.size()<=4 &&
                (text.find(owner)!=std::string::npos)==named &&
                (text.find(nickname)!=std::string::npos)==named,"Greeting used the wrong local identity");
        auto ink=[](const auto& frame,std::size_t offset,int left,int top,int right,int bottom) {
            std::vector<int> points;
            for(int y=top;y<bottom;++y) for(int x=left;x<right;++x) {
                const auto p=offset+4*(512*y+x);
                if(frame[p]==85 && frame[p+1]==47 && frame[p+2]==13)
                    points.push_back(512*y+x);
            }
            return points;
        };
        const auto mask=ink(expected,0,0,0,176,88);
        const auto frame=ink(run.frame,((run.frames-1)%2)*surface,160,45,318,126);
        Require(mask.size()>=(named?300u:100u) && mask.size()==frame.size(),
                "Missing or clipped card greeting");
        for(unsigned i=0;i<mask.size();++i)
            Require(mask[i]-mask.front()==frame[i]-frame.front(),"Unreadable card greeting");
    }

    void Observe(const ResumeDayRoom& run,const std::filesystem::path& install,
                 unsigned tick,bool cards,bool success,bool connected) {
        using namespace dokodemo::gameplay;
        const auto offset=((run.frames-1)%2)*surface;
        const auto status=run.room.conversation_snapshot();
        for(const auto& event:run.room.departure_events()) {
            const std::string_view name=event.name;
            if(cards && name=="meeting-stage-open") {
                Require(!stage && !connected,"Repeated card stage");
                for(unsigned n=0;n<3;++n) room_actor[n]=event.values.at(n).second;
                stage=tick;
            } else if(cards && name=="meeting-stage-command" && event.values.at(0).second==266) {
                Require(stage && stage<tick && !entry && !preview,"Wrong entry into MEISHI");
                entry=tick;
            } else if(name=="meeting-card-ready") {
                Require(entry && tick>entry+4 && !placed && event.values.at(0).second==266 &&
                        !event.values.at(1).second && !event.values.at(2).second,
                        "Card preview skipped the ASC266 wait");
                placed=tick;
            } else if(cards && name=="meeting-stage-close") {
                Require(placed && !restored && (!approved || closing),"Unbalanced card stage");
                for(unsigned n=0;n<3;++n)
                    Require(event.values.at(n).second==room_actor[n],"Card changed the room actor");
                restored=tick;
            } else if(name=="meeting-card-preview") {
                Require(cards && !connected && !preview && placed==tick && event.values.at(0).second==32,
                        "Wrong GAME61 opening or repeated preview");
                preview=tick;
            } else if(name=="meeting-card-phone") {
                Require(asked && preview_checked && !connected && tick>preview+60,
                        "Phone consent preceded the original card preview");
            } else if(name=="meeting-card-seats") {
                Require(cards && success && !approved && seat==-1,"Seat changed during card exchange");
                seat=event.values.at(0).second;
                Require((seat==0 || seat==1) && event.values.at(1).second==(seat^1),"Invalid card seat");
            } else if(cards && name=="meeting-stage-command" && approved && !show) {
                const int command=event.values.at(0).second;
                const bool centre=command==267+seat || command==41;
                Require(event.values.at(1).second==(centre ? 0 : (seat ? -600 : 600)) &&
                        !event.values.at(2).second,"Card action used the wrong point");
                if(command==267+seat) {
                    Require(!walk && tick>approved,"Repeated walk or premature handoff");
                    walk=tick;
                } else if(command==273) {
                    Require(walk && tick>walk && !idle && !bow,"Did not wait for the seat");
                    idle=tick;
                } else if(command==269+seat) {
                    Require(idle && tick>idle && !bow,"Wrong card handoff");
                    bow=tick;
                } else if(command==271) {
                    Require(bow && introduction && tick>introduction && !home,"Returned before exchanging greetings");
                    home=tick;
                } else Require(command==41 && home && tick>home,"Card announcement skipped the handoff");
            } else if(name=="meeting-card-approved") {
                Require(cards && success && connected && !approved && event.values.at(0).second==601 &&
                        event.values.at(1).second==1,"Missing mutual approval for GAME53");
                approved=tick;
            } else if(name=="meeting-card-show") {
                Require(approved && home && tick>home && !show && event.values.at(0).second==601 &&
                        event.values.at(1).second==53 && status.dialogue_motion==41,
                        "Wrong received card, animation or announcement");
                visits=unsigned(event.values.at(2).second);
                show=tick;
                std::cout<<"Card handoff seat "<<seat<<" approach "<<267+seat<<" pose 273 exchange "
                         <<269+seat<<" messages 2 return 271 show 53"<<std::endl;
            } else if(name=="meeting-card-closing") {
                Require(announced && !closing && tick>=show+60 && event.values.at(0).second==62,
                        "GAME62 preceded the received-card message or hold");
                closing=tick;
            } else if(name=="meeting-card-closed") {
                Require(closing && !closed && tick==closing+36 && tick==restored && event.values.at(0).second==33,
                        "Wrong card close event or radial cover");
                closed=tick;
            } else if(name=="meeting-card-received") {
                Require(restore && !returned && tick==restore+90,"Interview bypassed the card return");
                returned=tick;
            } else if(name=="meeting-closed") {
                connected=false; // The frame already belongs to the room on cancellation.
            }
        }

        // 41F84 branches around the preview setup, then 4205C jumps back
        // to 41FB0. Both entries must request exactly one unscaled 5/1/6.
        unsigned cues=0;
        for(const auto& cue:run.room.requested_effects()) {
            if(cue.bank!=5 || cue.group!=1 || cue.sequence!=6) continue;
            Require((tick==preview || tick==show) && ++cues==1 && !cue.scaled && cue.volume==128,
                    "Mistimed, repeated or incorrectly scaled card sound");
            Require(dokodemo::audio::Win32Player::UsesNullOutput(),"Card sound needs null output");
            TitleEffects effects(install/"assets/audio");
            effects.SetVolumeSetting(unsigned(run.room.options_snapshot().values[1]));
            Require(effects.Play(cue) && effects.Error().empty() && !effects.CharacterVoicePlaying(),
                    "Card sound was rejected or used the character voice");
        }
        Require(cues==unsigned(tick==preview || tick==show),"Missing card sound");
        if(!preview || returned) return;
        if(tick==preview+45) {
            constexpr Cb2aMedia media{
                "MEISHI.CB2A",4703,"ca66d34d6dfc328333f32f9dc63c3a7c80501f1921a8aff89982608d1f818363",
                "meishi-textures.bin",227012,"3ebde9ed17d22a421e008ec3f1e7bfe2102622002dc0f1aeaefd5ccfabb1ce36"};
            std::string error;
            background.resize(surface);
            Require(scene.Load(install/"assets/game/room-talk",media,error) &&
                    scene.Draw(3,{{3,1}},background,0) && scene.Draw(0,{{0,1}},background,0) &&
                    Crop(background,0,8,6,145,166)==Crop(run.frame,offset,8,6,145,166),
                    "Missing MEISHI title or premature card");
            preview_checked=true;
        }
        if(!show) {
            if(status.message_pc==0x8a14e && status.message_revealed && !status.displayed_lines.empty())
                asked=true;
            if(approved && status.message_revealed && !status.displayed_lines.empty()) {
                if(status.message_pc==0x8a16d && !greeting) {
                    Require(bow && tick>=bow && !home,"Greeting preceded the exchange animation");
                    CheckGreeting(run,status.displayed_lines,false);
                    greeting=tick;
                }
                if(status.message_pc==0x8a18a && !introduction) {
                    Require(greeting && tick>greeting && !home,"Missing first message of the card handoff");
                    CheckGreeting(run,status.displayed_lines,true);
                    introduction=tick;
                }
            }
            // Once both players approve, the left speaker walks across
            // this crop. Until then it must contain only the background.
            if(connected && preview_checked && !approved)
                Require(Crop(background,0,26,71,146,96)==Crop(run.frame,offset,26,71,146,96),
                        "Unapproved contact visible while waiting");
            return;
        }
        Require(!status.option_count,"Interview started before card closure");
        if(tick==show+2) entering=Crop(run.frame,offset,20,69,166,156);
        if(tick==show+7) settled=Crop(run.frame,offset,20,69,166,156);
        if(status.message_pc==0x8a1b1 && status.message_revealed && !status.displayed_lines.empty())
            announced=true;
        if(closed && status.dialogue_motion==186) {
            Require(!reset && tick>closed,"Incorrect reset after the card");
            reset=true;
        }
        if(closed && status.dialogue_motion==178) {
            Require(reset && !restore,"Incorrect room motion after the card");
            restore=tick;
        }
    }

    void Verify(const ResumeDayRoom& run,const std::filesystem::path& install,
                const std::vector<dokodemo::gameplay::KscSaveValue>& peer,unsigned side) const {
        using namespace dokodemo::gameplay;
        Require(returned && entering!=settled && peer.at(20).word==(0x20000000u|visits) &&
                peer.at(22).word==0x20000000u,"Missing visit, seal or card entrance");
        std::ifstream input(install/"assets/game/room-talk/meishi-controls.bin",std::ios::binary);
        std::array<char,105> data{};
        Require(bool(input.read(data.data(),data.size())),"Missing card label table");
        const auto pair=[](unsigned n) {
            const int decimal=int((n>>4)&15)*10+int(n&15);
            return (decimal<10 ? " " : "")+std::to_string(decimal);
        };
        const auto birth=peer.at(23).word, blood=peer.at(24).word&0x0fffffffu;
        Require(blood<5,"Unknown card blood label");
        const auto date=pair(birth>>8)+std::string(data.data()+81,2)+pair(birth)+std::string(data.data()+83,2);
        const std::string group(data.data()+85+blood*4,blood==4 ? 2 : 4);
        for(int frame:{4,9}) {
            auto expected=background;
            // Toro is seal 5. Sample the source control independently, then
            // place the expected fields at the four authored anchors.
            Require(scene.Draw(1,{{1,frame},{2,5}},expected,0),"Missing peer card control");
            const int y=frame==4 ? 139 : 133;
            const auto draw=[&](std::string_view text,int x,int top) {
                DrawUiText(text,int(x-.5f*MeasureUiText(text,run.font)),top,run.font,expected,0,{85,47,13});
            };
            draw(peer.at(21).text,122,y-54);
            draw(peer.at(1).text,122,y-26);
            draw(date,54,y+5);
            draw(group,132,y+5);
            Require(Crop(expected,0,20,69,166,156)==(frame==4 ? entering : settled),
                    "MEISHI pixels disagree with the received seal, owner, nickname, date or blood group");
        }
        std::cout<<"CComCard participant "<<side<<" row 601 visits "<<visits
                 <<" preview 1 received 1 cues 2 events 32 33 frames 4 9 fields 4"<<std::endl;
    }
};
