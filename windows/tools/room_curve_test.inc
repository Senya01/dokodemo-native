namespace curve_checks {
using dokodemo::gameplay::SampleRoomCurve;
using dokodemo::model::DakSection;
using dokodemo::model::Bytes;

struct Totals {
    unsigned models=0,tracks=0,keys=0,spans=0,steps=0,curved=0,probes=0,lighting=0;
    void Print(const std::string& group) const {
        std::cout<<"Curves "<<group<<" models "<<models<<" tracks "<<tracks<<" keys "<<keys
                 <<" spans "<<spans<<" holds "<<steps<<" active "<<curved<<" probes "<<probes
                 <<" lighting "<<lighting<<'\n';
    }
};

float Decode(uint32_t bits) {
    float x;
    std::memcpy(&x,&bits,4);
    return x;
}

// Evaluate the Hermite basis directly in double precision, independently of
// the expanded polynomial used by the game. A step takes the new value at t1.
void VerifyChannel(const DakSection& section,const std::string& label,Totals& totals) {
    const auto& words=section.keyWords;
    const unsigned stride=section.components;
    const unsigned axes=(stride-1)/3;
    Require(section.supported && section.count>0 && (stride==4 || stride==10),"Unusable curve");
    ++totals.tracks;
    for(unsigned key=0;key<unsigned(section.count);++key) {
        const auto first=key*stride, next=first+stride;
        const auto start=words.at(first);
        const auto at=SampleRoomCurve(section,start);
        for(unsigned c=0;c<axes;++c) {
            Require(at[c]==Decode(words.at(first+1+c)),"Curve missed a key");
            ++totals.keys;
        }
        if(key==0 && start) Require(SampleRoomCurve(section,start-1)==at,"Missing leading hold");
        if(next==words.size()) {
            Require(SampleRoomCurve(section,start+1)==at,"Missing final hold");
            continue;
        }
        const unsigned end=words.at(next), span=end-start;
        Require(end>start,"Non-increasing keys");
        for(unsigned c=0;c<axes;++c) {
            const unsigned p=first+1+c,q=next+1+c;
            const double a=Decode(words.at(p)), b=Decode(words.at(q));
            const double out=Decode(words.at(p+2*axes)), in=Decode(words.at(q+axes));
            const bool step=words.at(p+2*axes)==0x7fc00000;
            ++totals.spans;
            if(step) ++totals.steps;
            else if(a!=b || out!=0 || in!=0) ++totals.curved;
            Require(step || (std::isfinite(out) && std::isfinite(in)),"Invalid Hermite handles");
            for(const auto offset:{1u,span/4,span/2,3*span/4,span-1}) {
                if(offset==0 || offset>=span) continue;
                const double t=double(offset)/span, u=1-t;
                const double expected=step?a:(1+2*t)*u*u*a+(1+2*u)*t*t*b+t*u*u*out-t*t*u*in;
                const double actual=SampleRoomCurve(section,start+offset)[c];
                const double tolerance=step?0:0.000002*std::max({1.,std::abs(a),std::abs(b),std::abs(out),std::abs(in)});
                if(!std::isfinite(actual) || std::abs(actual-expected)>tolerance) {
                    std::cerr<<label<<" track "<<section.type<<" key "<<key<<" component "<<c
                             <<" time "<<start+offset<<" expected "<<expected<<" got "<<actual<<'\n';
                    throw std::runtime_error("Wrong animated value");
                }
                ++totals.probes;
            }
        }
    }
}

void Model(const std::filesystem::path& dir,const std::string& stem,Totals& totals) {
    std::ifstream input(dir/(stem+".bin"),std::ios::binary);
    auto word=[&] {
        uint32_t v=0;
        Require(bool(input.read(reinterpret_cast<char*>(&v),4)),"Missing motion bundle");
        return v;
    };
    auto blob=[&] {
        const auto n=word();
        Require(n && n<=4*1024*1024,"Unexpected model block size");
        Bytes data(n);
        Require(bool(input.read(reinterpret_cast<char*>(data.data()),n)),"Truncated model block");
        return data;
    };
    Require(word()==0x314d5352,"Wrong mesh version");
    const auto count=word();
    Require(count && count<=256,"Invalid number of clips");
    const auto mesh=dokodemo::model::parseDvs(blob());
    dokodemo::gameplay::RoomMesh model;
    bool loaded=false;
    ++totals.models;
    const auto previous=totals.tracks;
    for(unsigned i=0;i<count;++i) {
        const auto clip=dokodemo::model::parseDak(blob());
        dokodemo::model::validateBinding(mesh,clip);
        for(const auto& object:clip.objects) for(const auto& track:object.sections) {
            if(track.subtype!=15) continue;
            const auto t=track.type;
            Require(t==1 || t==0x20 || t==0x21 || t==0x50 || t==0x60 || t==0x61 || t==0xf1,
                    "Unclassified motion curve");
            VerifyChannel(track,stem+"/"+std::to_string(i),totals);
            if(t==0xf1) {
                if(!loaded) {
                    std::string error;
                    if(!model.Load(dir/(stem+".bin"),error)) throw std::runtime_error(error);
                    loaded=true;
                }
                for(int k=0;k<track.count;++k) {
                    const auto time=track.keyWords.at(10*k);
                    const auto next=k+1<track.count ? track.keyWords.at(10*k+10) : time+4;
                    // Exercise the real mesh caller, including a sample after the final key.
                    const auto probe=time+(next-time)/4;
                    const auto actual=model.Lighting(i,probe);
                    const auto curve=SampleRoomCurve(track,probe);
                    for(unsigned c=0;c<3;++c)
                        Require(actual.ambient[c]==std::floor(255.f*curve[c]),"Lighting skipped ambient curve");
                    ++totals.lighting;
                }
            }
        }
    }
    Require(totals.tracks>previous,"Missing motion channels");
}

int Verify(const std::filesystem::path& game) {
    const auto dir=game/"assets/game/post-profile";
    Totals home,places,roof,effects;
    Model(dir,"bg_room",home);
    home.Print("home");
    for(unsigned id=33;id<=89;++id) {
        if(id>=66 && id<=68) {
            const auto name="roof-"+std::to_string(id);
            Model(dir,name,roof);
            Model(dir,name+"-aux",roof);
        } else Model(dir,"destination-"+std::to_string(id),places);
    }
    places.Print("places");
    roof.Print("roof");
    for(unsigned id:{1,2,3,4,9}) Model(dir,"motion-ef"+std::to_string(id),effects);
    effects.Print("effects");
    for(unsigned id=0;id<6;++id) {
        Totals actor;
        const auto group="actor-"+std::to_string(id);
        Model(dir,group,actor);
        actor.Print(group);
    }
    return 0;
}
} // namespace curve_checks
