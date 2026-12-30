// Test matching independently from playing the command. A row can have the
// same command as its neighbour but a different predecessor or weight.
namespace scene_jobs {
using namespace dokodemo::gameplay;
using Engine=dokodemo::recovered::RngNativeOwner;
using Row=std::array<std::uint16_t,7>;
using Roster=std::vector<Row>;
using State=std::tuple<unsigned,unsigned,bool>;

Roster ReadRows(const std::filesystem::path& directory,unsigned species) {
    constexpr const char* names[]{"toro","robo","usagi","inu","kaeru"};
    std::ifstream file(directory/(std::string(names[species])+"-room-activities.bin"),std::ios::binary);
    file.seekg(4);
    const auto word=[&] {
        const auto lo=file.get(),hi=file.get();
        Check(lo>=0 && hi>=0,"Missing selector input");
        return std::uint16_t(lo+256*hi);
    };
    Roster roster(word());
    Check(word()>0,"Invalid selector capacity");
    for(auto& row:roster) for(auto& cell:row) cell=word();
    Check(file.peek()==std::char_traits<char>::eof(),"Trailing selector bytes");
    return roster;
}

int FirstBit(unsigned bits) {
    Check(bits!=0,"Empty activity mask");
    int n=0;
    while(!(bits&(1u<<n))) ++n;
    return n;
}
bool Eligible(const Row& r,unsigned scene,unsigned prev,unsigned posture,unsigned period,unsigned mood,bool flag) {
    Check(posture<16 && period<6 && mood<6,"Invalid filter bit");
    return r[0]==scene && r[2]==prev && (r[3]&(1u<<posture)) && (r[4]&(1u<<period)) &&
           (r[5]&(1u<<mood)) && (r[6]&(1u<<flag));
}

void SelectRows(const Roster& roster,const RoomActivitySelector& selector,Engine& rng) {
    std::set<unsigned> drawn;
    Engine draws=rng;
    for(unsigned index=0;index<roster.size();++index) {
        if(drawn.count(index)) continue;
        const auto& row=roster[index];
        const int scene=row[0],prev=row[2],posture=FirstBit(row[3]);
        const int period=FirstBit(row[4]),mood=FirstBit(row[5]),flag=FirstBit(row[6]);
        Check(scene<20 && posture<8 && period<6 && mood<6 && flag<2,"Unrecognized selector input");
        std::vector<std::uint16_t> expected;
        for(unsigned j=0;j<roster.size();++j)
            if(Eligible(roster[j],scene,prev,posture,period,mood,flag!=0))
                expected.push_back(std::uint16_t(j));
        const RoomActivityInputs input{true,scene,prev,posture,period,mood,flag!=0};
        unsigned remaining=0;
        for(const auto id:expected) remaining+=!drawn.count(id);
        for(unsigned attempt=0;attempt<4096 && remaining;++attempt) {
            draws.NextC3234(); // 134CE draws even on the first selection after cleanup.
            Check(!expected.empty(),"Source row did not pass its own predicates");
            const auto selected=expected.at(draws.NextC3234()%expected.size());
            auto next=selector.Select(input,rng);
            Check(next.rows==expected && next.selected_row==selected && next.effective_field58==prev &&
                  next.command==roster[selected][1],"Changed selector order, draw or command");
            if(drawn.insert(selected).second) --remaining;
        }
        Check(!remaining,"Missed a matching activity row");
    }
    Check(drawn.size()==roster.size(),"The selector skipped a row");
    // A non-existent scene consumes only the precondition roll. Do this
    // on a copy so the follow-up walk keeps its independent draw history.
    Engine empty=rng;
    auto nil=selector.Select({true,20,0,1,2,0,false},empty);
    draws.NextC3234();
    Check(nil.rows.empty() && !nil.selected_row && !nil.command &&
          draws.Snapshot().seed==empty.Snapshot().seed,"Empty activity selection consumed a choice");
}

// Compare every ordered candidate list over the scene's distinct prior values
// and one representative of all other values. The empty list has no choice draw.
void CheckFilters(const Roster& rows,const RoomActivitySelector& selector,Engine rng) {
    Engine draws=rng;
    using List=std::vector<std::uint16_t>;
    for(int scene=0;scene<20;++scene) {
        std::set<int> prior{0};
        std::vector<unsigned> entries;
        for(unsigned n=0;n<rows.size();++n) if(rows[n][0]==scene) {
            prior.insert(rows[n][2]);
            entries.push_back(n);
        }
        int other=0;
        while(prior.count(other)) ++other;
        prior.insert(other);
        unsigned inputs=0,nonempty=0,hits=0,longest=0,changes=0;
        for(int pose=0;pose<8;++pose) for(int period=0;period<6;++period)
        for(int mood=0;mood<6;++mood) for(int flag=0;flag<2;++flag) {
            List reset;
            for(int prev:prior) {
                List keep;
                for(auto n:entries)
                    if(Eligible(rows[n],scene,prev,pose,period,mood,flag!=0))
                        keep.push_back(std::uint16_t(n));
                if(prev==0) reset=keep;
                RoomActivityInputs input{true,scene,prev,pose,period,mood,flag!=0};
                unsigned outcomes=0;
                for(int trial=0;outcomes!=3 && trial<256;++trial) {
                    const bool clear=draws.NextC3234()%2==0;
                    const bool drop=!input.first_after_cleanup && clear;
                    const auto& expected=drop ? reset:keep;
                    auto actual=selector.Select(input,rng);
                    Check(actual.effective_field58==(drop ? 0:prev) && actual.rows==expected,
                          "Activity mask or candidate order mismatch");
                    if(expected.empty()) {
                        Check(!actual.selected_row && !actual.command,"Choice from empty activity list");
                    } else {
                        const auto index=expected.at(draws.NextC3234()%expected.size());
                        Check(actual.selected_row==index && actual.command==rows[index][1],
                              "Activity weights or choice differed");
                    }
                    if(!input.first_after_cleanup) outcomes|=drop ? 1u:2u;
                    input.first_after_cleanup=false;
                }
                Check(outcomes==3,"Missing activity reset or retain draw");
                ++inputs;
                nonempty+=!keep.empty();
                changes+=keep!=reset;
                hits+=unsigned(keep.size());
                longest=std::max(longest,unsigned(keep.size()));
            }
        }
        Check(draws.Snapshot().seed==rng.Snapshot().seed,"Activity draw state diverged");
        std::cout<<"Activity filters "<<scene<<' '<<prior.size()<<' '<<inputs<<' '<<nonempty<<' '
                 <<hits<<' '<<longest<<' '<<changes<<'\n';
    }
}

struct Node {
    ColdRoomActor actor;
    bool tv;
    State key() const { return {actor.source_field58(),actor.source_field50(),tv}; }
    unsigned first_resource=0;
    const std::vector<RoomMesh>* backgrounds=nullptr;
    void CheckStop() const {
        if(!backgrounds || !actor.ConversationApproachDone()) return;
        for(unsigned j=0;j<backgrounds->size();++j)
            if((*backgrounds)[j].InsideRectangularObstacle(actor.position()))
                throw std::runtime_error("Actor stopped inside a rectangle in resource "+
                                         std::to_string(first_resource+j)+" ASC "+std::to_string(actor.command()));
    }
};
// The depth keys are continuous even immediately below 3000. Use a
// separate expression on the original input to catch premature rounding
// of the interval index, especially at the last segment.
float ExpectedLens(float y,bool paired) {
    if(paired) return 28.f-std::clamp(y,0.f,1200.f)*.005f;
    if(y<=-1000.f) return 23.f;
    if(y<0.f) return 18.f-y*.005f;
    if(y<2000.f) return 18.f-y*.0025f;
    if(y<3000.f) return 13.f-(y-2000.f)*.002f;
    return 11.f;
}
void CheckFollowEdges() {
    // At the last festival stall and at the shop, a stationary walker can
    // be farther away than the source follow limit. The limit still applies
    // to the tracker, independently of the visible Windows projection.
    for (const auto& destination:std::array<std::array<float,2>,2>{{{4450.f,500.f},{4100.f,-200.f}}}) {
        for (const float side:{-1.f,1.f}) {
            RoomCameraState camera;
            camera.SetFollow(true);
            const std::array<float,2> goal{side*destination[0],destination[1]};
            for (int tick=0;tick<400;++tick) {
                const float advance=std::min(1.f,float(tick)/320.f);
                const std::array<float,2> point{goal[0]*advance,goal[1]};
                camera.Move(point,false,false,false,true);
                const auto eye=camera.ViewX();
                const auto half_width=(4400.f+goal[1])*std::tan(9.f*3.14159265359f/180.f)*240.f/136.f;
                const auto distance=std::abs(point[0]-camera.x);
                Check(std::abs(point[0]-eye)+480.f<=half_width+.001f,"Companion left follow frame");
                if (distance+480.f<=half_width-.001f)
                    Check(eye==camera.x,"Visible walk needlessly moved the camera");
            }
            Check(side*(camera.ViewX()-camera.x)>200.f,"Follow edge never reached");
            const float wide_span=(4400.f+goal[1])*std::tan(3.14159265359f/12.f)*240.f/136.f;
            const float edge=side*(destination[0]-wide_span+544.f);
            const auto eye=camera.ViewX();
            for (bool pair:{false,true}) {
                auto talk=camera;
                talk.Move(goal,!pair,false,pair,true);
                Check(talk.ViewX()==eye,"Dialogue jumped back to the hidden track");
                for(unsigned n=0;n<40;++n) talk.Move(goal,false,false,false,true);
                Check(talk.ViewX()==talk.x,"Dialogue still using the follow correction");
                talk.Move(goal,false,true,false,true);
                for(unsigned n=0;n<40;++n) talk.Move(goal,false,false,false,true);
                Check(talk.mode==RoomCameraState::Mode::wide && std::abs(talk.ViewX()-edge)<.002f,
                      "Camera dropped the walker at the end of the return");
            }
            camera.SetFollow(false);
            camera.Move(goal,false,false,false,true);
            Check(camera.x==side*2500.f && std::abs(camera.ViewX()-edge)<.002f,
                  "Wide framing diverged from the tracked point");
            camera.Move(goal,true,false,false,true);
            Check(std::abs(camera.ViewX()-edge)<.002f,"Talk started outside the wide frame");
        }
    }
}

void CheckLensEdges() {
    for(bool paired:{false,true}) for(float key:{-1000.f,0.f,1200.f,2000.f,3000.f}) {
        for(float depth:{key-.125f,key-.049f,std::nextafter(key,-5000.f),
                         key,std::nextafter(key,5000.f),key+.049f,key+.125f}) {
            RoomCameraState camera;
            camera.Move({0.f,depth},!paired,false,paired,false);
            if(std::abs(camera.target_fov-ExpectedLens(depth,paired))>.00001f) {
                std::cout<<"Conversation depth "<<depth<<" returned "<<camera.target_fov
                         <<" instead of "<<ExpectedLens(depth,paired)<<std::endl;
                Check(false,"Conversation lens discontinuity");
            }
        }
    }
}
void Update(Node& v) {
    const bool travelling=!v.actor.ConversationApproachDone();
    if(!v.actor.Advance()) throw std::runtime_error("Activity failed: "+v.actor.error());
    // An ASC may contain several legs. Check the arrival update before
    // the next opcode starts another leg, without rejecting a crossing.
    if(travelling && !v.actor.started_activity()) v.CheckStop();
    if(auto flag=v.actor.game28_write()) v.tv=*flag!=0;
}
// Feed the same actor positions to both real gameplay views. The actor,
// selector and random stream remain untouched. This exercises the lens and
// tracking math, not a simultaneous pair of player inputs.
// Count actor pixels on both sides of the top and bottom edges without
// moving the camera. Two 136 pixel shifts cover rows -136 through 407.
// Reset the colour AND the depth plane before each half of a sample.
struct ActorRows {
    int first=408,last=-137;
    unsigned pixels=0,outside=0;
};
ActorRows MeasureRows(const ColdRoomActor& actor,const RoomCameraState& shot,bool framed) {
    const auto camera=RoomCamera(shot.ViewX(),framed?shot.ViewZ():shot.z,framed?shot.ViewFov():shot.fov);
    static thread_local std::vector<std::uint8_t> vram(2*1024*1024);
    ActorRows rows;
    for(int half:{-136,136}) {
        auto shifted=camera;
        shifted[5]+=half/136.f;
        shifted[13]+=half/136.f*shifted[15];
        std::fill(vram.begin(),vram.end(),0);
        Check(actor.Draw(shifted,vram,0),"Missing walking pose");
        for(int y=0;y<272;++y)for(int x=0;x<480;++x) {
            const auto* p=vram.data()+4*(x+y*512);
            if(!p[0]&&!p[1]&&!p[2]&&!p[3]) continue;
            const int row=y+half;
            rows.first=std::min(rows.first,row);
            rows.last=std::max(rows.last,row);
            rows.outside+=row<0||row>=272;
            ++rows.pixels;
        }
    }
    Check(rows.pixels>0,"No occupied pixels in walking view");
    return rows;
}

struct NearestWalk {
    std::optional<ColdRoomActor> pose;
    RoomCameraState wide,follow;
    float depth=0;
    unsigned tick=0,command=0;

    void Observe(const ColdRoomActor& actor,const RoomCameraState& full,const RoomCameraState& close,
                 unsigned update,unsigned action) {
        const auto y=actor.draw_position()[1];
        if(pose && y>=depth) return;
        pose=actor;
        depth=y;
        tick=update;
        command=action;
        wide=full;
        follow=close;
    }

    void Report(unsigned scene) const {
        Check(bool(pose),"Missing near pose");
        for(auto camera:{wide,follow}) {
            const auto before=MeasureRows(*pose,camera,false);
            Check(pose->FrameCamera(camera),"Could not measure the walking pose");
            const auto after=MeasureRows(*pose,camera,true);
            Check(!after.outside && after.first>=0 && after.last<272,"Actor crossed a vertical edge");
            std::cout<<"Near pose "<<scene<<' '<<(camera.follow?"follow":"wide")<<' '<<command<<' '
                     <<tick<<' '<<int(std::floor(depth))<<' '<<before.first<<' '<<before.last<<' '
                     <<before.pixels<<' '<<before.outside<<' '<<after.first<<' '<<after.last<<' '
                     <<after.pixels<<' '<<after.outside<<'\n';
        }
    }
};

// Translate clip X by one W in both directions. The two 480-column
// strips cover [-240,239] and [240,719] at the game's pixel scale.
struct ActorColumns {
    int first=720,last=-241;
    unsigned outside=0;
};
ActorColumns MeasureColumns(const ColdRoomActor& actor,const RoomCameraState& shot) {
    const auto projection=RoomCamera(shot.ViewX(),shot.ViewZ(),shot.ViewFov());
    static thread_local std::vector<std::uint8_t> vram(2*1024*1024);
    ActorColumns columns;
    for(int half:{-240,240}) {
        auto shifted=projection;
        shifted[4]-=half/240.f;
        shifted[12]-=half/240.f*shifted[15];
        std::fill(vram.begin(),vram.end(),0);
        Check(actor.Draw(shifted,vram,0),"Missing horizontal pose layer");
        for(int y=0;y<272;++y)for(int x=0;x<480;++x) {
            const auto* p=vram.data()+4*(x+y*512);
            if(!p[0]&&!p[1]&&!p[2]&&!p[3])continue;
            const int column=x+half;
            columns.first=std::min(columns.first,column);
            columns.last=std::max(columns.last,column);
            columns.outside+=column<0 || column>=480;
        }
    }
    Check(columns.first<=columns.last,"Empty horizontal pose layer");
    return columns;
}

std::vector<std::uint8_t> WalkingLayer(const OutingScene& source,const ColdRoomActor& actor,
                                       const std::array<float,16>& matrix,bool with_actor) {
    auto scene=source;
    RoomLighting light;
    RoomDrawQueue layers;
    std::vector<std::uint8_t> v(2*1024*1024);
    Check(scene.PrepareFrame(1,11*216000,light),"Missing frame lighting");
    light.queue=&layers;
    Check(scene.Draw(matrix,v,0,light),"Missing frame scene");
    if(with_actor) Check(actor.Draw(matrix,v,0,&light),"Missing frame actor");
    Check(layers.Draw(v,0,nullptr),"Unfinished layers");
    return v;
}

// Replay the largest earlier loss in this walk group with the destination
// lighting and draw queue. An actor layer by itself cannot show occlusion.
struct SideReplay {
    unsigned outside=0,command=0,tick=0;
    RoomCameraState camera;
    std::optional<ColdRoomActor> pose;
    struct Extent {
        int left=624,right=-145;
        unsigned pixels=0,cut=0;
    };
    Extent Render(const OutingScene& model,RoomCameraState shot,int offset) const {
        auto matrix=RoomCamera(shot.ViewX(),shot.ViewZ(),shot.ViewFov());
        matrix[4]-=float(offset)/240.f;
        matrix[12]-=float(offset)/240.f*matrix[15];
        const auto street=WalkingLayer(model,*pose,matrix,false);
        const auto walk=WalkingLayer(model,*pose,matrix,true);
        Extent visible;
        for(int y=0;y<272;++y)for(int x=0;x<480;++x) {
            const unsigned p=4*(x+y*512);
            if(std::equal(street.data()+p,street.data()+p+3,walk.data()+p)) continue;
            const int column=x+offset;
            ++visible.pixels;
            visible.cut+=column<0 || column>=480;
            visible.left=std::min(visible.left,column);
            visible.right=std::max(visible.right,column);
        }
        Check(visible.pixels>1000 && visible.left>offset && visible.right<offset+479,
              "Translated frame did not contain the whole visible actor");
        return visible;
    }
    void Report(const OutingScene* model,unsigned scene,const char* lens) const {
        if(!pose)return;
        Check(model && camera.lateral!=0.f,"Missing scene for side replay");
        // Project towards the side of the actual cut. An animation can
        // move to the opposite side of the screen from its logical root.
        const int offset=camera.lateral<0.f?-144:144;
        auto baseline=camera;
        baseline.lateral=0.f;
        const auto old=Render(*model,baseline,offset),now=Render(*model,camera,offset);
        Check(old.cut && !now.cut && now.left>0 && now.right<479,"Side replay diverged");
        std::cout<<"Walk replay "<<scene<<' '<<lens<<' '<<command<<' '<<tick<<' '
                 <<old.pixels<<' '<<old.left<<' '<<old.right<<' '<<old.cut<<' '
                 <<now.pixels<<' '<<now.left<<' '<<now.right<<' '<<now.cut<<'\n';
    }
};

struct WalkSides {
    SideReplay replay;
    unsigned samples=0,clipped=0,lost=0,adjusted=0;
    int first=720,last=-241;
    float previous=0.f,peak=0.f;
    void Sample(const ColdRoomActor& actor,const RoomCameraState& shot,bool start,unsigned tick,
                unsigned command) {
        const auto where=actor.position();
        const float span=(4400.f+where[1])*std::tan(shot.ViewFov()*3.14159265359f/360.f);
        if(!start)peak=std::max(peak,136.f*std::abs(shot.lateral-previous)/span);
        previous=shot.lateral;
        adjusted+=shot.lateral!=0.f;
        auto baseline=shot;
        baseline.lateral=0.f;
        // Check the cadence used for vertical coverage, plus every
        // position near a side and every update with a pose correction.
        const float room=span*240.f/136.f-std::abs(baseline.ViewX()-where[0]);
        if(!start && tick%47!=0 && room>=660.f && shot.lateral==0.f)return;
        const auto rendered=MeasureColumns(actor,shot);
        Check(!rendered.outside,"Walking actor crossed a side edge");
        const auto before=shot.lateral!=0.f?MeasureColumns(actor,baseline):rendered;
        ++samples;
        if(before.outside>replay.outside) replay={before.outside,command,tick,shot,actor};
        clipped+=before.outside>0;
        lost+=before.outside;
        first=std::min(first,rendered.first);
        last=std::max(last,rendered.last);
    }
    void Report(unsigned scene,const char* lens) const {
        Check(samples && first>0 && last<479,"Missing walk clearance");
        std::cout<<"Walk sides "<<scene<<' '<<lens<<' '<<samples<<' '<<clipped<<' '<<lost<<' '
                 <<first<<' '<<last<<' '<<adjusted<<' '<<int(std::ceil(peak*10.f))<<'\n';
    }
};

// Keep a separate continuous run for the first occurrence of each
// command in this scene. The nearest pose check above has no history.
// Replay one five-column panel beside the actor from the ready
// signal through the thirty following updates, once per activity.
// A panel without text keeps glyph colour out of the comparison.
struct GreetingMotion {
    RoomGreetingLayout memory;
    unsigned runs=0,frames=0,overlap=0,hidden=0,adjusted=0,flips=0,lifted=0;
    unsigned previous=0,previous_raw=0;

    void Sample(const ColdRoomActor& actor,const RoomCameraState& shot,bool first,bool away,
                const RoomTalkRenderer& gui) {
        const auto matrix=RoomCamera(shot.ViewX(),shot.ViewZ(),shot.ViewFov());
        const auto xy=actor.draw_position();
        std::array<float,3> body{};
        RoomSpeechPlacement speech;
        Check(actor.SpeechAnchor(body) && RoomTalkRenderer::Project(matrix,shot.ViewFov(),body,
              {xy[0],xy[1],0.f},speech,2,away && shot.framing>0.f),"Missing greeting anchor");
        const auto old=speech;
        auto band=RoomGreetingLayout::Band(speech);
        static thread_local std::vector<std::uint8_t> player(2*1024*1024),overlay(2*1024*1024);
        std::fill(player.begin(),player.end(),0);
        Check(actor.Draw(matrix,player,0,nullptr,&band),"Missing greeting speaker");
        auto discrete=speech;
        RoomGreetingLayout{}.Place(band,discrete);
        if(first){memory={};++runs;}
        memory.Place(band,speech);
        if(!first){
            flips+=discrete.style!=previous_raw;
            Check(speech.style==previous,"Attention panel switched sides during a gesture");
        }
        previous=speech.style;
        previous_raw=discrete.style;
        ++frames;
        auto center=[](const auto& p){
            return std::clamp(p.center_x-(p.style==3?280.f:0.f),40.f,408.f);
        };
        auto covered=[&](const RoomSpeechPlacement& p) {
            std::copy_n(player.begin(),512*272*4,overlay.begin());
            Check(gui.DrawMessage(p,1.f,{},overlay,0,{},5,2),"Missing projected panel");
            unsigned ink=0,lost=0;
            // Include the separate tail and add a safety margin on all sides.
            int x0=int(center(p)),y0=int(std::clamp(p.center_y,18.f,254.f));
            for(int y=std::max(0,y0-22);y<=std::min(271,y0+60);++y)
                for(int x=std::max(0,x0-48);x<=std::min(479,x0+75);++x) {
                    const auto k=4*(x+y*512);
                    auto a=player.data()+k;
                    if(std::equal(a,a+3,overlay.data()+k)) continue;
                    ++ink;
                    lost+=a[0]||a[1]||a[2]||a[3];
                }
            Check(ink>5000,"Missing greeting during motion");
            return lost;
        };
        Check(!covered(speech),"Attention panel covered moving actor");
        if(speech.style!=old.style || center(old)!=center(speech) || speech.center_y!=old.center_y) {
            ++adjusted;
            lifted+=speech.center_y!=old.center_y;
            const auto prior=covered(old);
            hidden+=prior;
            overlap+=prior!=0;
        }
    }

    void Report(unsigned scene,const char* lens,unsigned commands) const {
        Check(commands==runs && frames==31*runs,"Incomplete attention replay");
        std::cout<<"Walk speech "<<scene<<' '<<lens<<' '<<runs<<' '<<frames<<' '<<overlap<<' '
                 <<hidden<<' '<<adjusted<<' '<<flips<<' '<<lifted<<'\n';
    }
};
// Hold each distinct action at the first ready sample. Compare the
// unshifted close view with the Windows placement using real actor
// silhouettes and the empty four-line panel, including its tail.
struct ConversationView {
    unsigned samples=0, overlap=0, hidden=0, clipped=0, edges=0, panned=0, lifted=0;
    struct Mask { unsigned hidden=0, edge=0; };
    static Mask Inspect(const ColdRoomActor& actor,const RoomCameraState& shot,
                        const RoomTalkRenderer& gui,bool place) {
        const auto matrix=RoomCamera(shot.ViewX(),shot.ViewZ(),shot.ViewFov());
        const auto root=actor.draw_position();
        std::array<float,3> body{};
        RoomSpeechPlacement speech;
        Check(actor.SpeechAnchor(body) && RoomTalkRenderer::Project(matrix,shot.ViewFov(),body,
              {root[0],root[1],0.f},speech,4),"Missing dialogue anchor");
        if (place) speech.center_x=WalkerBounds::panel_center;
        static thread_local std::vector<std::uint8_t> player(2*1024*1024),overlay(2*1024*1024);
        std::fill(player.begin(),player.end(),0);
        std::fill(overlay.begin(),overlay.end(),0);
        Check(actor.Draw(matrix,player,0) && gui.DrawMessage(speech,1.f,{},overlay,0,{},9,4),
              "Missing dialogue layers");
        Mask result;
        unsigned subject=0,panel=0;
        for(unsigned y=0;y<272;++y) for(unsigned x=0;x<480;++x) {
            const unsigned k=4*(y*512+x);
            const bool c=player[k]||player[k+1]||player[k+2]||player[k+3];
            const bool p=overlay[k]||overlay[k+1]||overlay[k+2]||overlay[k+3];
            subject+=c;
            panel+=p;
            result.hidden+=c && p;
            if(!x || !y || x==479 || y==271) result.edge+=c;
        }
        Check(subject && panel,"Empty dialogue layer");
        return result;
    }

    void Sample(const ColdRoomActor& actor,RoomCameraState shot,bool away,const RoomTalkRenderer& gui) {
        const auto point=actor.position();
        auto raw=shot;
        float prior_x=0.f, prior_z=0.f;
        const auto update=[&](bool begin,bool retreat) {
            raw.Move(point,begin,retreat,false,away);
            shot.Move(point,begin,retreat,false,away);
            Check(actor.FrameCamera(shot,true),"Missing dialogue pose");
            // Compare the added motion on the subject plane. The raw
            // GAME44 pan itself can move faster at distant endpoints.
            const float scale=136.f/((4400.f+point[1])*std::tan(shot.ViewFov()*WalkerBounds::radians));
            Check(scale*std::abs(shot.speaker_x-prior_x)<=7.f && scale*std::abs(shot.speaker_z-prior_z)<=5.f,
                  "Abrupt dialogue framing correction");
            prior_x=shot.speaker_x;
            prior_z=shot.speaker_z;
            Check(shot.x==raw.x && shot.z==raw.z && shot.fov==raw.fov &&
                  shot.mode==raw.mode && shot.ratio==raw.ratio,"Altered dialogue tracking");
        };
        for(unsigned i=0;i<32;++i) update(i==0,false);
        Check(shot.mode==RoomCameraState::Mode::close,"Dialogue view did not settle");
        const auto before=Inspect(actor,raw,gui,false);
        const auto after=Inspect(actor,shot,gui,true);
        Check(!after.hidden && !after.edge,"Speaker clipped or covered by dialogue");
        ++samples;
        overlap+=before.hidden!=0;
        hidden+=before.hidden;
        clipped+=before.edge!=0;
        edges+=before.edge;
        panned+=shot.ViewX()!=raw.ViewX();
        lifted+=shot.ViewZ()!=raw.ViewZ();
        auto inactive=shot, pair=shot;
        Check(actor.FrameCamera(inactive) && inactive.ViewX()==raw.ViewX() && inactive.ViewZ()==raw.ViewZ(),
              "Inactive dialogue changed the close camera");
        auto tracking=raw;
        for(unsigned sample=0;sample<26;++sample) {
            pair.Move(point,false,false,sample==0,away);
            tracking.Move(point,false,false,sample==0,away);
            if(!sample) {
                Check(actor.FrameCamera(pair,true) && pair.paired && !pair.speaker_x && !pair.speaker_z &&
                      pair.ViewX()==shot.ViewX() && pair.ViewZ()==shot.ViewZ(),"Discontinuous pair handoff");
            }
            Check(pair.x==tracking.x && pair.z==tracking.z && pair.fov==tracking.fov &&
                  pair.ratio==tracking.ratio && pair.mode==tracking.mode,
                  "Solo framing affected shared tracking");
            const auto time=std::min(1.f,sample/20.f);
            const auto remain=1.f-time*time*(3.f-2.f*time);
            Check(std::abs(pair.ViewX()-tracking.ViewX()-remain*shot.speaker_x)<.005f &&
                  std::abs(pair.ViewZ()-tracking.ViewZ()-remain*shot.speaker_z)<.005f,
                  "Paired approach lost the Windows view offset");
            if(sample>=20)
                Check(pair.ViewX()==tracking.ViewX() && pair.ViewZ()==tracking.ViewZ(),
                      "Solo framing outlived the shared approach");
        }
        for(unsigned i=0;i<28;++i) update(false,i==0);
        Check(shot.mode==RoomCameraState::Mode::wide && !shot.speaker_x && !shot.speaker_z &&
              !shot.reserve && !shot.shot_lift,"Dialogue framing leaked into wide view");
    }

    void Report(unsigned scene,unsigned commands) const {
        Check(samples==commands && samples,"Missing held dialogue pose");
        std::cout<<"Walk dialogue "<<scene<<' '<<samples<<' '<<overlap<<' '<<hidden<<' '<<clipped<<' '
                 <<edges<<' '<<panned<<' '<<lifted<<'\n';
    }
};

struct WalkSequence {
    GreetingMotion talk[2];
    ConversationView dialogue;
    std::set<unsigned> commands;
    RoomCameraState wide,follow;
    bool active=false;
    unsigned updates=0,frames=0,wide_pan=0,wide_zoom=0,follow_pan=0,follow_zoom=0,rapid=0;
    float previous_z=0,previous_tangent=0,peak=0;
    WalkSides wide_sides,follow_sides;

    void Sample(const ColdRoomActor& actor,bool first,bool away,unsigned command,unsigned tick,
                const RoomCameraState& normal,const RoomCameraState& close) {
        if(first) {
            active=commands.insert(command).second;
            wide=normal;
            follow=close;
        }
        if(!active)return;
        const auto where=actor.position();
        if(!first) {
            wide.Move(where,false,false,false,away);
            follow.Move(where,false,false,false,away);
        }
        Check(actor.FrameCamera(wide) && actor.FrameCamera(follow),"Missing moving pose");
        Check(wide.x==normal.x && follow.x==close.x && wide.fov==30.f && follow.fov==18.f,
              "Vertical framing changed the source track");
        ++updates;
        wide_pan+=wide.ViewZ()!=wide.z;
        wide_zoom+=wide.ViewFov()!=wide.fov;
        follow_pan+=follow.ViewZ()!=follow.z;
        follow_zoom+=follow.ViewFov()!=follow.fov;
        // Project the vertical change and the lens change at the actor
        // origin. Do not compare the endpoints of two unrelated walks.
        const auto tangent=std::tan(follow.ViewFov()*3.14159265359f/360.f);
        if(!first) {
            const float movement=136.f*(std::abs(follow.ViewZ()-previous_z)/(4400.f+where[1])+
                                          std::abs(tangent-previous_tangent))/tangent;
            Check(std::isfinite(movement),"Invalid follow camera motion");
            rapid+=movement>4.f;
            peak=std::max(peak,movement);
        }
        previous_z=follow.ViewZ();
        previous_tangent=tangent;
        wide_sides.Sample(actor,wide,first,tick,command);
        follow_sides.Sample(actor,follow,first,tick,command);
        if(first || tick%47==0) {
            for(const auto& camera:{wide,follow}) {
                const auto rows=MeasureRows(actor,camera,true);
                Check(!rows.outside,"Moving pose crossed the viewport");
                ++frames;
            }
        }
    }

    void Report(unsigned scene,const OutingScene* model) const {
        wide_sides.replay.Report(model,scene,"wide");
        follow_sides.replay.Report(model,scene,"follow");
        talk[0].Report(scene,"wide",unsigned(commands.size()));
        talk[1].Report(scene,"follow",unsigned(commands.size()));
        dialogue.Report(scene,unsigned(commands.size()));
        Check(!commands.empty() && frames>=commands.size()*2 && frames<=2*updates,"Missing motion samples");
        wide_sides.Report(scene,"wide");
        follow_sides.Report(scene,"follow");
        std::cout<<"Walk sequence "<<scene<<' '<<commands.size()<<' '<<updates<<' '<<frames<<' '
                 <<wide_pan<<' '<<wide_zoom<<' '<<follow_pan<<' '<<follow_zoom<<' '
                 <<rapid<<' '<<int(std::ceil(peak*10.f))<<'\n';
    }
};

struct ActivityCameras {
    NearestWalk nearest;
    WalkSequence sequence;
    RoomCameraState wide,follow;
    bool away=false;
    unsigned plays=0,updates=0,west=0,east=0,far_west=0,far_east=0;
    unsigned framed_wide=0, framed=0, outside_frame=0;
    float low=10000.f,high=-10000.f;
    const OutingScene* model=nullptr;
    unsigned command=0, endpoint=0;
    std::filesystem::path game;
    bool inspected=false;

    void CheckEndpoint(const ColdRoomActor& actor,RoomCameraState shot,const char* name) const {
        Check(actor.FrameCamera(shot),"No vertical framing at the end of the walk");
        // Inspect pixels beyond the actual right edge. Translating clip X by
        // -0.6 W moves the same projection 144 pixels left on a 480 px screen.
        auto matrix=RoomCamera(shot.ViewX(),shot.ViewZ(),shot.ViewFov());
        matrix[4]-=.6f;
        matrix[12]-=.6f*matrix[15];
        auto draw=[&](bool with_actor) {return WalkingLayer(*model,actor,matrix,with_actor);};
        const auto scene=draw(false);
        const auto pixels=draw(true);
        unsigned count=0,left=624,right=0,top=272,bottom=0;
        for(unsigned v=0;v<272;++v)for(unsigned u=0;u<480;++u) {
            const unsigned p=4*(u+512*v);
            if(std::equal(scene.data()+p,scene.data()+p+3,pixels.data()+p)) continue;
            ++count;
            left=std::min(left,u+144);
            right=std::max(right,u+144);
            top=std::min(top,v);
            bottom=std::max(bottom,v);
        }
        Check(count>1000 && left>144 && right<479 && top>0 && bottom<271,
              "Actor reached the edge of the destination view");
        std::cout<<"Walk extent "<<endpoint<<' '<<command<<' '<<name<<' '<<count<<' '
                 <<left<<' '<<right<<' '<<top<<' '<<bottom<<'\n';
        // Use the ordinary in-game projection. Compare layers before and
        // after adding the five-column attention panel, including its tail.
        matrix=RoomCamera(shot.ViewX(),shot.ViewZ(),shot.ViewFov());
        const auto street=draw(false);
        const auto walk=draw(true);
        RoomTalkRenderer gui;
        std::string error;
        if(!gui.Load(game/"assets/game",error)) throw std::runtime_error(error);
        const auto xy=actor.draw_position();
        std::array<float,3> body{};
        RoomSpeechPlacement speech;
        Check(actor.SpeechAnchor(body) &&
              RoomTalkRenderer::Project(matrix,shot.ViewFov(),body,{xy[0],xy[1],0.f},speech,2),"Missing projected speech");
        struct Panel { unsigned pixels=0,cover=0,x0=480,x1=0,y0=272,y1=0; };
        auto panel=[&] {
            auto speech_frame=walk;
            Check(gui.DrawMessage(speech,1.f,{},speech_frame,0,{},5,2),"Missing greeting panel");
            Panel result;
            for(unsigned y=0;y<272;++y)for(unsigned x=0;x<480;++x) {
                const auto p=4*(x+512*y);
                if(std::equal(walk.data()+p,walk.data()+p+3,speech_frame.data()+p)) continue;
                ++result.pixels;
                if(!std::equal(walk.data()+p,walk.data()+p+3,street.data()+p)) ++result.cover;
                result.x0=std::min(result.x0,x);
                result.x1=std::max(result.x1,x);
                result.y0=std::min(result.y0,y);
                result.y1=std::max(result.y1,y);
            }
            return result;
        };
        const auto original=panel();
        Check(RoomTalkRenderer::Project(matrix,shot.ViewFov(),body,{xy[0],xy[1],0.f},speech,2,shot.framing>0.f),
              "Missing framed greeting");
        const auto shown=panel();
        Check(speech.style==3 && shown.pixels>5000 && shown.cover==0 && shown.x1<left &&
              shown.x0>0 && shown.y0>0 && shown.y1<271,"Greeting covered the actor or left the screen");
        std::cout<<"Walk greeting "<<endpoint<<' '<<name<<' '<<original.pixels<<' '<<original.cover<<' '
                 <<shown.pixels<<' '<<shown.cover<<' '<<shown.x0<<' '<<shown.x1<<' '
                 <<shown.y0<<' '<<shown.y1<<'\n';
    }

    void Begin(bool outside) {
        ++plays;
        away=outside;
        wide.SetFollow(true);
        wide.SetFollow(false);
        follow.SetFollow(false);
        follow.SetFollow(true);
    }
    void Sample(const ColdRoomActor& actor,bool first) {
        const auto position=actor.position();
        const float x=position[0], y=position[1];
        Check(std::isfinite(x) && std::isfinite(y) && (away || x<3700.f),"Unexpected walking area");
        // BOOT 8650..8740 gives 507.4 extra units on both sides at 18 degrees.
        const float limit=away?2500.f:950.f;
        const float expanded=limit+507.4f;
        const auto expected=[=](float previous,float bound) {
            const float target=std::min(bound,std::max(-bound,x));
            return std::floor(first?target:previous*.95f+target*.05f);
        };
        const float normal=expected(wide.x,limit), zoom=expected(follow.x,expanded);
        wide.Move(position,false,false,false,away);
        follow.Move(position,false,false,false,away);
        Check(wide.x==normal && wide.fov==30.f && wide.z==980.f,"Activity wide view diverged");
        Check(follow.x==zoom && follow.fov==18.f && follow.z==600.f,"Activity follow view diverged");
        for(bool pair:{false,true}) {
            Check(std::abs(wide.FovForY(y,pair)-ExpectedLens(y,pair))<.00001f,"Activity depth outside lens curve");
        }
        const float span=(4400.f+y)*std::tan(3.14159265359f/20.f)*240.f/136.f;
        const float distance=std::abs(x-zoom);
        const float normal_span=(4400.f+y)*std::tan(3.14159265359f/12.f)*240.f/136.f;
        const float correction=std::max(0.f,std::abs(x-normal)+544.f-normal_span);
        Check(std::abs(x-wide.ViewX())+544.f<=normal_span+.002f &&
              std::abs(std::abs(wide.ViewX()-normal)-correction)<.002f,
              "Activity wide framing diverged");
        Check(std::abs(x-follow.ViewX())+480.f<=span+.002f,
              "Activity framing lost its margin");
        Check(std::abs(std::abs(follow.ViewX()-zoom)-std::max(0.f,distance+480.f-span))<.002f,
              "Activity framing changed more than needed");
        if(!inspected && model &&
           ((endpoint==13 && command==839 && x==4450.f && y==500.f) ||
            (endpoint==17 && command==956 && x==4100.f && y==-200.f))) {
            CheckEndpoint(actor,wide,"wide");
            CheckEndpoint(actor,follow,"follow");
            inspected=true;
        }
        nearest.Observe(actor,wide,follow,updates,command);
        sequence.Sample(actor,first,away,command,updates,wide,follow);
        // Projection of the actor origin, independent of pose and pixels.
        // A visible adjustment can precede the origin leaving the viewport.
        framed_wide+=wide.ViewX()!=normal;
        framed+=follow.ViewX()!=zoom;
        outside_frame+=distance>span;
        ++updates;
        west+=x < -limit;
        east+=x > limit;
        far_west+=x < -expanded;
        far_east+=x > expanded;
        low=std::min(low,x);
        high=std::max(high,x);
    }
    void Report(unsigned scene) const {
        nearest.Report(scene);
        sequence.Report(scene,model);
        Check(plays && updates>plays && far_west<=west && far_east<=east,"Empty activity camera run");
        Check(framed_wide<=updates && outside_frame<=framed && framed<=updates,"Unexpected follow framing totals");
        std::cout<<"Activity framing "<<scene<<' '<<framed_wide<<' '<<framed<<' '<<outside_frame<<'\n';
        std::cout<<"Activity camera "<<scene<<' '<<plays<<' '<<updates<<' '<<int(std::floor(low))<<' '
                 <<int(std::ceil(high))<<' '<<west<<' '<<east<<' '<<far_west<<' '<<far_east<<'\n';
    }
};
Node Play(Node v,unsigned id,unsigned pause,unsigned* first_ready=nullptr,ActivityCameras* cameras=nullptr) {
    Check(v.actor.RequestActivity(id) && !v.actor.command_ready(),"Could not queue activity");
    Check(!v.actor.RequestActivity(id),"A queued activity accepted a second reservation");
    unsigned ready=0;
    for(unsigned tick=1;tick<=8000;++tick) {
        Update(v);
        Check(v.actor.started_activity()==(tick==1?std::optional<unsigned>(id):std::nullopt),
              "Activity start count");
        if(cameras) cameras->Sample(v.actor,tick==1);
        if(!ready && v.actor.command_ready()) ready=tick;
        if(ready && cameras && cameras->sequence.active) {
            static RoomTalkRenderer gui;
            static bool initialized=false;
            if(!initialized){
                std::string error;
                if(!gui.Load(cameras->game/"assets/game",error)) throw std::runtime_error(error);
                initialized=true;
            }
            auto& seq=cameras->sequence;
            seq.talk[0].Sample(v.actor,seq.wide,tick==ready,cameras->away,gui);
            if(tick==ready) seq.dialogue.Sample(v.actor,seq.wide,cameras->away,gui);
            seq.talk[1].Sample(v.actor,seq.follow,tick==ready,cameras->away,gui);
        }
        if(ready && tick==ready+pause) {
            if(first_ready) *first_ready=ready;
            // A new occurrence can repeat the last command, even when the
            // actor has cleared the flag that originally ended the wait.
            auto copy=v;
            Check(copy.actor.RequestActivity(id) && !copy.actor.command_ready(),"Repeat did not reset readiness");
            Update(copy);
            Check(copy.actor.started_activity()==id,"Repeat never started");
            return v;
        }
    }
    throw std::runtime_error("Activity did not finish");
}

void RoboWalkContact(Node initial,const std::vector<RoomMesh>& rooms) {
    initial.actor.SetMood(1);
    const auto origin=Play(std::move(initial),993,30);
    const auto clear=Play(origin,1013,30).actor.position();
    auto walker=origin.actor;
    Check(walker.RequestActivity(1014),"Missing Robo crossing activity");
    unsigned moved=0;
    for(unsigned tick=0;tick<256 && moved<100;++tick) {
        const auto before=walker.position();
        Step(walker);
        if(walker.position()!=before) ++moved;
    }
    Check(moved==100 && !walker.source_field50(),"Robo did not start walking");
    for(const auto& room:rooms) {
        auto actor=walker;
        const auto start=actor.position();
        const auto target=room.QueryActorRegion(start);
        Check(room.DirectActorRoute(origin.actor.position(),clear) && !target.inside &&
              room.InsideRectangularObstacle(start) && room.ActorRoute(start,target.target).empty(),
              "Wrong clear or obstructed scene-19 walk");
        RoomConversationFlow flow;
        RoomActorRegion saved{};
        unsigned queries=0,stops=0;
        const auto advance=[&] {
            const bool crossing=!actor.ConversationApproachDone() && room.InsideRectangularObstacle(actor.position());
            flow.Advance({actor.light_on(),actor.source_flag25a(),actor.source_field50(),actor.source_field5c(),
                          2,1,actor.started_activity(),actor.command_ready(),19,false,crossing},[&] {
                ++queries;
                saved=room.QueryActorRegion(actor.position());
                return saved.inside;
            },[&]{return actor.ConversationApproachDone();},
              [&]{return room.DirectActorRoute(actor.position(),saved.target);});
        };
        Check(flow.BeginNamedContact(1,0),"Robo contact unavailable");
        advance();
        Check(flow.wants_attention(),"Outside walk skipped attention");
        flow.FinishAttention(); // Isolate the attention return as in VerifyBlockedApproach.
        for(unsigned tick=0;tick<512 && !flow.start_approach();++tick) {
            Step(actor);
            advance();
            if(stops) {
                Check(!flow.actor_request(),"Repeated the Robo stop request");
                continue;
            }
            const auto request=flow.actor_request();
            const bool blocked=room.InsideRectangularObstacle(actor.position());
            Check(request.has_value()!=blocked,"Robo stopped inside a box or walked past the first clear stop");
            if(request) {
                Check(*request==186 && !actor.ConversationApproachDone() &&
                      actor.RequestConversationControl(*request),"Wrong Robo walk interruption");
                ++stops;
            }
        }
        Check(stops==1 && queries==2 && saved.target==target.target && flow.start_approach() &&
              actor.BeginConversationApproach(room,saved),"Robo lost the saved approach");
        for(unsigned tick=0;tick<512 && !actor.ConversationApproachDone();++tick) {
            const auto before=actor.position();
            Step(actor);
            Check(room.DirectActorRoute(before,actor.position()),"Robo approach crossed a blocker");
        }
        Check(actor.ConversationApproachDone() && actor.position()==saved.target,
              "Robo did not reach the conversation center");
    }
}

void RoboSharedRectangle(Node initial,const std::vector<RoomMesh>& rooms) {
    initial.actor.SetMood(0);
    auto walker=Play(std::move(initial),657,39).actor;
    Check(walker.RequestActivity(683),"Missing scene-8 walk");
    unsigned moved=0;
    for(unsigned tick=0;tick<256 && moved<207;++tick) {
        const auto before=walker.position();
        Step(walker);
        if(walker.position()!=before) ++moved;
    }
    Check(moved==207 && !walker.source_field50(),"Wrong scene-8 admission");
    for(const auto& room:rooms) {
        auto actor=walker;
        RoomConversationFlow flow;
        RoomActorRegion saved{};
        unsigned queries=0;
        const auto advance=[&] {
            const bool crossing=!actor.ConversationApproachDone() && room.InsideRectangularObstacle(actor.position());
            flow.Advance({actor.light_on(),actor.source_flag25a(),actor.source_field50(),actor.source_field5c(),
                          2,0,actor.started_activity(),actor.command_ready(),8,false,crossing},[&] {
                ++queries;
                saved=room.QueryActorRegion(actor.position());
                return saved.inside;
            },[&]{return actor.ConversationApproachDone();},
              [&]{return room.DirectActorRoute(actor.position(),saved.target);});
        };
        Check(flow.BeginNamedContact(1,0),"No scene-8 contact");
        advance();
        Check(flow.wants_attention(),"Outside walk skipped attention");
        for(unsigned i=0;i<13;++i) Step(actor);
        flow.FinishAttention();
        advance();
        Check(queries==2 && !saved.inside && room.InsideRectangularObstacle(actor.position()) &&
              room.InsideRectangularObstacle(saved.target) && room.DirectActorRoute(actor.position(),saved.target),
              "Scene-8 walk and centre must share a rectangle");
        auto later=actor;
        for(unsigned i=0;i<128 && room.InsideRectangularObstacle(later.position());++i) Step(later);
        Check(!room.InsideRectangularObstacle(later.position()) && room.ActorRoute(later.position(),saved.target).empty(),
              "Waiting for the exit should strand the saved scene-8 centre");
        Check(flow.actor_request()==186 && actor.RequestConversationControl(186),"Missed legal stop within rectangle");
        for(unsigned i=0;i<512 && !flow.start_approach();++i) {
            Step(actor);
            advance();
            Check(!flow.actor_request(),"Repeated scene-8 stop");
        }
        Check(queries==2 && flow.start_approach() && actor.BeginConversationApproach(room,saved),
              "Scene-8 stop lost its target");
        for(unsigned i=0;i<128 && !actor.ConversationApproachDone();++i) Step(actor);
        Check(actor.ConversationApproachDone() && actor.position()==saved.target,"Scene-8 approach incomplete");
    }
}

// Usagi's starting destination. The walk crosses a box, passes through
// another conversation region, and emerges nearer a different center.
void UsagiWalkContact(Node initial,const Roster& rows,const std::vector<RoomMesh>& rooms) {
    const auto eligible=[&](const Node& v,unsigned command) {
        const auto [prev,pose,flag]=v.key();
        for(const auto& row:rows)
            if(row[1]==command && Eligible(row,3,prev,pose,2,1,flag)) return true;
        return false;
    };
    initial.actor.SetMood(1);
    Check(eligible(initial,527),"Missing Usagi approach predecessor");
    auto walk=Play(std::move(initial),527,30);
    const auto origin=walk.actor.position();
    Check(eligible(walk,534) && walk.actor.RequestActivity(534),"Missing Usagi crossing");
    for(unsigned i=0;i<256 && origin[0]-walk.actor.position()[0]<500.f;++i) Update(walk);
    Check(walk.actor.command()==534 && !walk.actor.source_field50() &&
          origin[0]-walk.actor.position()[0]>=500.f,"Usagi did not enter the crossing");
    for(const auto& room:rooms) {
        auto actor=walk.actor;
        RoomConversationFlow flow;
        RoomActorRegion saved{};
        unsigned queries=0,stops=0,starts=0;
        bool approached=false;
        Check(flow.BeginNamedContact(2,0),"Usagi contact unavailable");
        for(unsigned tick=0;tick<1024 && !flow.wants_topic();++tick) {
            if(tick) Step(actor);
            if(actor.started_activity()==186) ++starts;
            const auto p=actor.position();
            const bool blocked=!actor.ConversationApproachDone() && room.InsideRectangularObstacle(p);
            flow.Advance({actor.light_on(),actor.source_flag25a(),actor.source_field50(),actor.source_field5c(),
                          2,1,actor.started_activity(),actor.command_ready(),3,false,blocked},[&] {
                saved=room.QueryActorRegion(p);
                ++queries;
                return saved.inside;
            },[&]{return actor.ConversationApproachDone();},
              [&]{return room.DirectActorRoute(actor.position(),saved.target);});
            if(!tick) {
                Check(blocked && flow.wants_attention(),"Usagi skipped attention inside the crossing");
                flow.FinishAttention(); // Isolate the same return as RoboWalkContact.
                continue;
            }
            if(tick==1)
                Check(queries==2 && !saved.inside && blocked && room.ActorRoute(p,saved.target).empty(),
                      "Usagi did not save an obstructed conversation center");
            if(!stops) {
                Check(actor.command()==534 && !actor.ConversationApproachDone() &&
                      flow.actor_request().has_value()!=blocked,"Usagi lost the first clear stop");
            }
            if(const auto command=flow.actor_request()) {
                const auto later=room.QueryActorRegion(p); // Observe only. GAME17 must use saved.
                Check(!stops && *command==186 && !later.inside && later.target!=saved.target &&
                      room.DirectActorRoute(p,saved.target) && actor.RequestConversationControl(*command),
                      "Usagi did not retain the earlier center across the stop");
                ++stops;
            }
            if(flow.start_approach()) {
                Check(!approached && starts==1 && queries==2 && flow.approach_site()==0x67563 &&
                      actor.BeginConversationApproach(room,saved),"Usagi failed to start the saved approach");
                approached=true;
            }
        }
        Check(queries==2 && stops==1 && starts==1 && approached && flow.wants_topic() &&
              actor.ConversationApproachDone() && actor.position()==saved.target,
              "Usagi did not reach the earlier conversation center");
    }
}

void RoboAttentionReturn(Node initial,const std::vector<RoomMesh>& rooms) {
    initial.actor.SetMood(0);
    const auto origin=Play(std::move(initial),657,30);
    for(const unsigned id:{683u,680u}) {
        auto walker=origin.actor;
        const bool finished=id==680;
        const unsigned sample=finished?228:147;
        Check(walker.RequestActivity(id),"Missing Robo attention walk");
        unsigned moved=0;
        for(unsigned tick=0;tick<512 && moved<sample;++tick) {
            const auto before=walker.position();
            Step(walker);
            if(walker.position()!=before) ++moved;
        }
        Check(moved==sample && walker.source_field50()==0,"Robo was not walking before attention");
        for(const auto& room:rooms) {
            auto actor=walker;
            RoomConversationFlow flow;
            RoomActorRegion saved{};
            unsigned queries=0;
            const auto advance=[&] {
                flow.Advance({actor.light_on(),actor.source_flag25a(),actor.source_field50(),
                              actor.source_field5c(),2,0,actor.started_activity(),actor.command_ready(),8,false,
                              !actor.ConversationApproachDone() && room.InsideRectangularObstacle(actor.position())},[&] {
                    ++queries;
                    saved=room.QueryActorRegion(actor.position());
                    return saved.inside;
                },[&]{return actor.ConversationApproachDone();},
                  [&]{return room.DirectActorRoute(actor.position(),saved.target);});
            };
            Check(flow.BeginNamedContact(1,0),"Robo contact unavailable");
            advance();
            Check(queries==1 && flow.wants_attention(),"Missing first attention poll");
            // Isolate the message return. ASC680 finishes during these
            // updates. ASC683 instead approaches a boxed centre from outside.
            for(unsigned tick=0;tick<13;++tick) Step(actor);
            Check(actor.command_ready()==finished && actor.source_field50()==unsigned(finished) &&
                  actor.source_field58()==(finished?66u:0u),"Wrong posture on attention return");
            flow.FinishAttention();
            advance();
            const auto stop=actor.position();
            Check(queries==2 && !saved.inside && room.DirectActorRoute(stop,saved.target) &&
                  room.ContainsActor(saved.target),"Attention chose an unreachable scene-8 centre");
            Check(flow.actor_request()==186 && !flow.start_approach() &&
                  actor.RequestConversationControl(186),"Robo skipped the stop request");
            for(unsigned tick=1;tick<=3;++tick) {
                Step(actor);
                advance();
                Check(actor.position()==stop && queries==2 && !flow.actor_request() &&
                      actor.started_activity()==(tick==1?std::optional<unsigned>(186):std::nullopt) &&
                      !actor.source_field58() && actor.command_ready()==(tick>=2) &&
                      flow.start_approach()==(tick==3),"Wrong ASC186 receipt or GAME17 timing");
            }
            Check(actor.BeginConversationApproach(room,saved),"Missing scene-8 approach");
            for(unsigned tick=0;tick<512 && !flow.wants_topic();++tick) {
                const auto before=actor.position();
                Step(actor);
                advance();
                Check(room.DirectActorRoute(before,actor.position()),"Approach crossed a blocker");
            }
            Check(flow.wants_topic() && queries==2 && actor.ConversationApproachDone() &&
                  actor.position()==saved.target,"Robo did not reach the second attention target");
        }
    }
}

// Check GAME19 at the position left by each completed activity on
// every registered background for the scene. The copy can navigate to
// the conversation without changing the state used for the next row.
struct Approaches {
    ActivityCameras cameras;
    std::vector<RoomMesh> meshes;
    unsigned rows=0, inside=0, direct=0, blocked=0;
    std::map<unsigned,std::string> paths,prepared;
    void Report(unsigned scene) const {
        cameras.Report(scene);
        std::cout<<"Activity routes "<<scene;
        for(const auto& [index,marks]:paths) {
            std::cout<<' '<<index<<'.'<<marks;
            if(auto it=prepared.find(index);it!=prepared.end()) std::cout<<'.'<<it->second;
        }
        std::cout<<'\n';
    }
    void Load(const std::filesystem::path& directory,unsigned scene) {
        meshes.resize(scene?3:1);
        for(unsigned j=0;j<meshes.size();++j) {
            const auto leaf=scene ? std::string(scene==12?"roof-":"destination-")+
                                    std::to_string(30+3*scene+j)+".bin" : "bg_room.bin";
            std::string error;
            if(!meshes[j].Load(directory/leaf,error,true)) throw std::runtime_error(error);
        }
    }

    std::string Trace(const Node& ending,unsigned row,std::string* timings=nullptr) const {
        ending.CheckStop(); // Includes GAME19 points where the actor only turns.
        std::string marks;
        for(const auto& room:meshes) {
            unsigned steps=0;
            auto actor=ending.actor;
            const auto start=actor.position();
            const auto request=room.QueryActorRegion(start);
            if(request.inside) {
                if(!actor.BeginConversationApproach(room,request)) throw std::runtime_error(actor.error());
                for(;steps<256 && !actor.ConversationApproachDone();++steps) {
                    Step(actor);
                    Check(actor.position()==start,"An in-range turn moved the actor");
                }
                Check(actor.ConversationApproachDone() && request.target==start,"In-range turn never completed");
                marks+='T';
                if(timings) *timings+='T'+std::to_string(steps);
                continue;
            }
            const auto path=room.ActorRoute(start,request.target);
            if(path.empty()) throw std::runtime_error("Missing approach after activity row "+std::to_string(row));
            const bool clear=room.DirectActorRoute(start,request.target);
            marks+=clear?'W':'D';

            Check((path.size()==1)==clear && path.back()==request.target && path.size()<=31,"Wrong GAME17 path");
            auto point=start;
            for(const auto& next:path) {
                Check(point!=next && room.DirectActorRoute(point,next),"Planned step crossed a blocker");
                point=next;
            }
            if(!actor.BeginConversationApproach(room,request)) throw std::runtime_error(actor.error());
            Check(!actor.ConversationApproachDone() && actor.position()==start,"GAME18 released early");
            unsigned arrived=0;
            for(;steps<2500 && !actor.ConversationApproachDone();++steps) {
                const auto before=actor.position();
                Step(actor);
                if(before==actor.position()) continue;
                Check(room.DirectActorRoute(before,actor.position()),"Approach crossed a blocker");
                if(arrived<path.size() && actor.position()==path[arrived]) ++arrived;
            }
            Check(actor.ConversationApproachDone() && actor.position()==request.target &&
                  room.ContainsActor(actor.position()) && arrived==path.size(),"Incomplete approach to conversation");
            if(timings) *timings+=marks.back()+std::to_string(steps);
        }
        return marks;
    }
    void Probe(const Node& ending,unsigned row,bool after_walk=false) {
        auto& table=after_walk?prepared:paths;
        auto [it,inserted]=table.emplace(row,Trace(ending,row));
        Check(inserted,"Repeated approach probe");
        if(after_walk) return;
        ++rows;
        for(char kind:it->second) {
            if(kind=='T') ++inside;
            else if(kind=='W') ++direct;
            else ++blocked;
        }
    }

    // Run each admitted mood on a fresh copy. The main walk keeps its actor,
    // RNG and timing. For the four rows per companion without a producer for
    // 62, keep the selector input separate from the idle motion probe.
    void CheckMoods(const Node& base,const Roster& roster,unsigned index,
                    const RoomActivitySelector& selector,Engine rng,bool first,bool separate=false) {
        const auto& row=roster[index];
        const auto [prior,pose,tv]=base.key();
        const int period=FirstBit(row[4]);
        Check(row[5] && !(row[5]&~63u),"Activity has an unexpected mood mask");
        std::string results;
        for(int mood=0;mood<6;++mood) {
            if(!(row[5]&(1u<<mood))) continue;
            Node trial=base;
            trial.actor.SetMood(mood);
            const RoomActivityInputs input{first,int(row[0]),separate?int(row[2]):int(prior),
                                           int(pose),period,mood,tv};
            if(separate) {
                Engine control=rng;
                Check(row[2]==62 && prior==0,"Unexpected separate mood test");
                for(bool initial:{true,false}) {
                    auto real=selector.Select({initial,int(row[0]),int(prior),int(pose),period,mood,tv},control);
                    Check(std::find(real.rows.begin(),real.rows.end(),index)==real.rows.end(),
                          "Missing predecessor entered the real mood list");
                }
            }
            auto draws=rng;
            std::optional<unsigned> command;
            for(unsigned attempt=0;attempt<4096;++attempt) {
                const auto pick=selector.Select(input,draws);
                if(pick.selected_row!=index) continue;
                Check(pick.effective_field58==row[2] && pick.command==row[1],"Wrong activity for mood");
                command=pick.command;
                break;
            }
            Check(bool(command),"No matching mood draw");
            unsigned ready=0;
            cameras.command=*command;
            cameras.Begin(row[0]!=0);
            auto ending=Play(std::move(trial),separate?row[1]:*command,30,&ready,&cameras);
            std::string approach;
            Trace(ending,index,&approach);
            results+=" "+std::to_string(mood)+"."+std::to_string(ready)+"."+approach;
        }
        std::cout<<"Activity moods "<<index<<' '<<row[1]<<' '<<(separate?'S':'L')<<results<<'\n';
    }
};

// A separate actor setup can produce a state absent from the idle walk.
// Keep draws local so this probe cannot change the traversal or its order.
Node FollowSetup(Node v,unsigned setup,const Roster& rows,unsigned index,
                 const RoomActivitySelector& selector,Engine draws,Approaches& routes) {
    const auto& row=rows[index];
    const int period=FirstBit(row[4]),mood=FirstBit(row[5]);
    v.actor.SetMood(mood);
    if(setup==306) {
        v=Play(std::move(v),setup,30);
    } else {
        // These walking controls are ASCs outside the local activity table.
        Check(v.actor.Request(setup) && !v.actor.command_ready(),"Could not start approach setup");
        for(unsigned tick=0;!v.actor.command_ready() && tick<8000;++tick) Update(v);
        Check(v.actor.command_ready() && v.actor.ConversationApproachDone(),
              "Activity setup did not finish walking");
    }
    const auto [prev,posture,flag]=v.key();
    const auto position=v.actor.position();
    Check(Eligible(row,row[0],prev,posture,period,mood,flag),"Setup missed its activity state");
    routes.CheckMoods(v,rows,index,selector,draws,false);
    const RoomActivityInputs input{false,int(row[0]),int(prev),int(posture),period,mood,flag};
    for(unsigned attempt=0;attempt<4096;++attempt) {
        const auto choice=selector.Select(input,draws);
        if(choice.selected_row!=index) continue;
        Check(choice.effective_field58==prev && choice.command==row[1],"Setup selected a different activity");
        auto end=Play(std::move(v),choice.command.value(),30);
        std::cout<<"Activity setup "<<index<<' '<<row[0]<<' '<<setup<<' '<<prev<<' '<<posture<<' '
                 <<choice.command.value();
        if(setup!=306) {
            const auto [x,y]=position;
            Check(x==int(x) && y==int(y),"Actor did not finish at an authored point");
            std::cout<<' '<<int(x)<<' '<<int(y);
        }
        std::cout<<'\n';
        return end;
    }
    throw std::runtime_error("No follow-up activity after setup");
}

struct Summary {
    unsigned linked=0, seated=0, isolated=0, pairs=0;
    std::string classes;
    std::set<unsigned> commands;
};
void Walk(const Roster& rows, const RoomActivitySelector& selector,Engine& rng,
          unsigned actor,unsigned scene,const Node& start,Summary& totals,Approaches& routes) {
    std::deque<Node> states;
    std::set<State> history{start.key()};
    states.push_back(start);
    std::set<unsigned> played,available,done;
    for(const auto& row:rows) if(row[0]==scene) available.insert(row[1]);
    while(!states.empty()){
        Node v=std::move(states.front());
        states.pop_front();
        const auto [prev,posture,flag]=v.key();
        const bool first=played.empty();
        for(unsigned i=0;i<rows.size();++i) {
            const auto& r=rows[i];
            if(r[0]!=scene || done.count(i) || (r[2] && r[2]!=prev)) continue;
            const auto period=FirstBit(r[4]),mood=FirstBit(r[5]);
            if(!Eligible(r,scene,r[2],posture,period,mood,flag)) continue;
            if(first && r[2]!=prev) continue;
            const RoomActivityInputs input{first,int(scene),int(prev),int(posture),period,mood,flag};
            bool found=false;
            for(unsigned draw=0;draw<4096;++draw) {
                auto selected=selector.Select(input,rng);
                if(selected.selected_row!=i) continue;
                Check(selected.command==r[1],"Mismatched command");
                found=true;
                break;
            }
            Check(found,"Failed to choose a reachable activity");
            auto input_actor=v;
            input_actor.actor.SetMood(mood);
            try {
                routes.CheckMoods(v,rows,i,selector,rng,first);
                auto next=Play(std::move(input_actor),r[1],30+rng.NextC3234()%31);
                routes.Probe(next,i);
                if(history.insert(next.key()).second) states.push_back(std::move(next));
                played.insert(r[1]);
                Check(done.insert(i).second,"Activity row repeated during the walk");
                totals.classes.at(i)='R';
            } catch(const std::exception& e) {
                throw std::runtime_error("Scene "+std::to_string(scene)+" row "+std::to_string(i)+
                                         " command "+std::to_string(r[1])+" "+e.what());
            }
        }
    }
    const auto linked=done.size();
    unsigned seated=0,isolated=0,total=0;
    for(unsigned i=0;i<rows.size();++i) {
        const auto& r=rows[i];
        if(r[0]!=scene) continue;
        ++total;
        if(done.count(i)) continue;
        // Outside the room, the seated pose required by 309 is absent
        // from the ordinary walk above. Run 306 as a separate test setup.
        if(r[1]==309 && r[2]==0 && r[3]==8) {
            routes.Probe(FollowSetup(start,306,rows,i,selector,rng,routes),i);
            totals.classes.at(i)='P';
            ++seated;
        } else {
            Node v=start;
            v.actor.SetMood(FirstBit(r[5]));
            // Keep the idle approach test. Independently let an ASC walk
            // to a point, consume the resulting state and play the next row.
            unsigned setup=0;
            if(scene==13 && r[2]==102) setup=842;
            else if(scene==14 && r[2]==116) setup=871;
            else if(scene==14 && r[2]==117) setup=872;
            else if(scene==15 && r[2]==121) setup=900;
            else if(scene==15 && r[2]==122) setup=901;
            if(setup) routes.Probe(FollowSetup(start,setup,rows,i,selector,rng,routes),i,true);
            else {
                // SelectRows and the idle playback below are independent for
                // these rows. There is no assignment of 62 in the actor bank.
                Check(scene==7 && r[2]==62,"New activity predecessor gap");
                const auto [prev,posture,flag]=v.key();
                Check(prev==0 && Eligible(r,scene,r[2],posture,FirstBit(r[4]),FirstBit(r[5]),flag),
                      "Another condition obscures the missing predecessor");
                Engine scratch=rng;
                for(bool first:{true,false}) {
                    const auto choice=selector.Select({first,int(scene),int(prev),int(posture),
                                                       FirstBit(r[4]),FirstBit(r[5]),flag},scratch);
                    Check(choice.effective_field58==0 &&
                          std::find(choice.rows.begin(),choice.rows.end(),i)==choice.rows.end(),
                          "Row with an absent predecessor passed the idle filter");
                }
                routes.CheckMoods(v,rows,i,selector,rng,true,true);
                std::cout<<"Activity separate "<<i<<' '<<scene<<' '<<r[2]<<' '<<r[1]<<'\n';
            }
            Check((r[3]&(1u<<v.actor.source_field50()))!=0,"Wrong initial pose for isolated activity");
            totals.classes.at(i)='V';
            ++isolated;
            routes.Probe(Play(std::move(v),r[1],30),i);
        }
        played.insert(r[1]);
    }
    Check(total && linked+seated+isolated==total && played==available,"Incomplete scene activities");
    totals.linked+=unsigned(linked);
    totals.seated+=seated;
    totals.isolated+=isolated;
    totals.pairs+=unsigned(played.size());
    totals.commands.insert(played.begin(),played.end());
    std::cout<<"Activities actor "<<actor<<" scene "<<scene<<" rows "<<total<<" commands "<<played.size()
             <<" linked "<<linked<<" seated "<<seated<<" isolated "<<isolated<<'\n';
}

void Verify(const std::filesystem::path& game,unsigned species) {
    Check(species<5,"Unknown companion");
    CheckLensEdges();
    CheckFollowEdges();
    const auto camera=RoomCamera(0.f,600.f,18.f);
    auto unchanged=[&](unsigned style,float x) {
        const std::array<float,3> point{x,0.f,0.f};
        RoomSpeechPlacement direct,framed;
        direct.style=framed.style=style;
        Check(RoomTalkRenderer::Project(camera,18.f,point,point,direct,2) &&
              RoomTalkRenderer::Project(camera,18.f,point,point,framed,2,true) &&
              direct.style==framed.style && direct.center_x==framed.center_x &&
              direct.center_y==framed.center_y && direct.tail_x==framed.tail_x,
              "Moved an unrelated panel while fitting a greeting");
    };
    unchanged(0,0.f);
    unchanged(0,-1000.f);
    unchanged(1,800.f);
    unchanged(3,800.f);
    const auto directory=game/"assets/game/post-profile";
    RoomActivitySelector selector;
    std::string error;
    if(!selector.Load(directory,error,species)) throw std::runtime_error(error);
    Engine rng;
    rng.ImportCurrentState64(747,1,"Scene activity test");
    const auto rows=ReadRows(directory,species);
    SelectRows(rows,selector,rng);
    CheckFilters(rows,selector,rng);
    Summary totals;
    totals.classes.assign(rows.size(),'?');
    Node initial{};
    if(!initial.actor.Load(game,species,2,error)) throw std::runtime_error(error);
    initial.actor.EnterWithoutInvitation();
    for(unsigned i=0;i<2500 && !initial.actor.entrance_finished();++i) Update(initial);
    Check(initial.actor.entrance_finished() && initial.actor.command_ready(),"No idle actor after entry");
    for(unsigned scene=0;scene<=19;++scene) {
        Node v=initial;
        OutingScene model;
        if(OutingScene::Supports(scene) && !model.Load(directory,scene,2,error))
            throw std::runtime_error(error);
        Check(v.actor.AdoptScene(scene,OutingScene::Supports(scene)?&model.Placement():nullptr),"Missing scene placement");
        Check(v.actor.source_field50()==1 && v.actor.source_field58()==0,"Unexpected initial activity state");
        Approaches routes;
        routes.cameras.endpoint=scene;
        routes.cameras.game=game;
        if(OutingScene::Supports(scene)) routes.cameras.model=&model;
        routes.Load(directory,scene);
        if(species==1 && scene==8) RoboAttentionReturn(v,routes.meshes);
        if(scene) {
            v.first_resource=30+3*scene;
            v.backgrounds=&routes.meshes;
            v.CheckStop();
        }
        if(species==1 && scene==19) RoboWalkContact(v,routes.meshes);
        if(species==1 && scene==8) RoboSharedRectangle(v,routes.meshes);
        if(species==2 && scene==3) UsagiWalkContact(v,rows,routes.meshes);
        Walk(rows,selector,rng,species,scene,v,totals,routes);
        routes.Report(scene);
        if(scene==13||scene==17) Check(routes.cameras.inspected,"No actor at the end of the walk");
        Check(routes.rows*(scene?3u:1u)==routes.inside+routes.direct+routes.blocked,"Incomplete approach checks");
        std::cout<<"Approach actor "<<species<<" scene "<<scene<<" rows "<<routes.rows
                 <<" inside "<<routes.inside<<" direct "<<routes.direct<<" detour "<<routes.blocked
                 <<std::endl;
    }
    Check(totals.linked+totals.seated+totals.isolated==rows.size(),"Lost activity table rows");
    Check(totals.classes.find('?')==std::string::npos,"Unclassified activity");
    std::cout<<"Activity classes "<<species<<" "<<totals.classes<<std::endl;
    std::cout<<"Activity table actor "<<species<<" selected "<<rows.size()<<" started "<<rows.size()
             <<" ready "<<rows.size()<<" replayed "<<rows.size()<<" pairs "<<totals.pairs
             <<" distinct "<<totals.commands.size()<<std::endl;
}
} // namespace scene_jobs
