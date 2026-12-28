// Hashes of the independent reference decode (interleaved PCM16 LE).
#include "audio_catalog.h"
#include "core_hash.h"

namespace dokodemo::gameplay {
struct TitleMusicTests {
    struct Reference {
        const char* bank;
        std::uint64_t frames;
        const char* digest;
        std::int64_t loop_begin;
    };
    using Envelope = TitleBgm::Envelope;
    static constexpr int gains[]{0,35,70,105,128};

    // Check an entire buffer at its sample clock. Reconstruct the tick
    // boundaries independently of Render's frame-to-tick division.
    static std::uint64_t Compare(TitleBgm& music, int index, const Reference& want,
                                 std::uint64_t start, bool duck, Envelope envelope,
                                 unsigned setting) {
        const auto* src=music.PreparedClip(index);
        const auto& original=*audio::FindOriginalClip(want.bank);
        const bool repeat=index!=4;
        const auto end=want.frames;
        const auto begin=repeat ? std::uint64_t(original.loop_begin) : end;
        check(original.loop_begin==want.loop_begin && ((repeat && begin<end && original.loop_end==std::int64_t(end)) ||
              (!repeat && original.loop_begin==-1 && original.loop_end==-1)),"Loop metadata");
        const auto program=music.Render(index,start,duck,envelope);
        auto first=start;
        if(repeat) while(first>=end) first-=end-begin;
        int target=duck ? gains[setting]/2 : gains[setting];
        int level=envelope==Envelope::recover ? target/2 : target;
        if(envelope==Envelope::fade) target=0;
        const auto boundary=[](unsigned ticks) {
            return (44100ULL*1001*ticks+29999)/30000;
        };
        auto ramp=boundary((std::abs(level-target)+3)/4);
        const bool loop=repeat && envelope!=Envelope::fade;
        const auto intro=std::max<std::uint64_t>(ramp,begin>first ? begin-first : 0);
        const auto length=loop ? intro+end-begin :
            envelope==Envelope::fade ? (repeat ? ramp : std::min<std::uint64_t>(ramp,end-first)) : end-first;
        check(bool(program.clip)==bool(length) && program.loop.has_value()==loop,"Unexpected voice duration");
        if(!length) return 0;
        check(program.first==first && program.clip->FrameCount()==length &&
              program.clip->channels==2 && program.clip->sample_rate==44100,"Music queue extent");
        if(loop) check(program.loop->begin_frame==intro && program.loop->end_frame==length,
                       "Music lead-in or loop boundary");
        unsigned ticks=1;
        auto next=boundary(ticks);
        auto position=first;
        for(std::uint64_t i=0;i<length;++i) {
            if(i==next) {
                if(level>target) level=std::max(target,level-4);
                else if(level<target) level=std::min(target,level+4);
                next=boundary(++ticks);
            }
            if(position==end) {
                check(repeat,"One-shot music wrapped");
                position=begin;
            }
            for(unsigned ch=0;ch<2;++ch) {
                const auto sample=src->samples[2*position+ch];
                const int scaled=(std::abs(int(sample))*level)>>7;
                if(program.clip->samples[2*i+ch]!=(sample<0 ? -scaled : scaled))
                    throw std::runtime_error(std::string("Incorrect music sample ")+want.bank);
            }
            ++position;
        }
        return length*2;
    }

    static const Reference& Bank(int index) {
        static constexpr Reference references[]{
            {"BGM_TITLE",8921024,"ac72953c2b7a3232f9d44dd322763d25a60644d288c8c4ee0965ca98b548f805",151170},
            {"BGM_GUIDE",1607043,"6a4027b8f526e8da91022a142103ed1f1b4c9f6b73190e53c7f70d75866a64be",77804},
            {"BGM_DAYORI",1713431,"e8771c7a89f5caf61528ee31ca803dee462aeac81a3c91b262708d3062d68b8b",19733},
            {"BGM_BYE",1327428,"967cbc77e38ec2ccb981aa4b2cf6ea7ac2433b7931c7d1a8f9414aae7d6b07f0",117589},
            {"BGM_ENDING",9416482,"5ec878c0fcdd286876e046ed93e5220086603ecd365f11b96fffe8b827917361",-1},
            {"BGM_TSUSHIN",1432640,"85e39f9062d23704d99fd2026308ad8f3de1ba3c25ed06343b15c4ea47d6e314",21704},
            {"asa1",1368419,"accb4097f84c1f265d31dc9533d428ca95002bf2c1c0942be0f66557caea30cb",2390},
            {"asa2",1305549,"9542b543ea9a789daa917ba500585a739ad752c86f0936b0911cee854549729e",594},
            {"asa3",1211886,"de3db2d3a87f8cda529f8f104d92e4c7bc0dec0096e108f74fbcb7e41af763fc",26133},
            {"hiru1",1372984,"c37585a410aa1b4ce32f226e10af27b15e1127542470fc28587e6983acb1c185",778},
            {"hiru2",1304239,"ff54636e2d9d9b04d0d517bf9b78a6b82a9809cb70c4d5122bd20111e99bb058",21677},
            {"hiru3",1513704,"6afebe8f1e953efd85442217edf4214769a9751d6dc349dc53217baeabdae4d9",1647},
            {"hiru4",1295383,"c4a18b9663b55d56a2c408cb8afa1ec39ea6f0337d4b243ab2504bb8e0bccbef",2210},
            {"hiru5",1274440,"025a62242e1db4a30dae39bf8c247ee153d580b79cf4e3fb21aae1929b6b19fc",711},
            {"hiru6",1584603,"5233d1a605d33a31ddba2ff5c783047ab6390923f4fff69dbb4a25b7dfb92ac3",1558},
            {"yuu1",1392550,"2035da429e26b281aa0d33e60b91328712f9d6517322eb76008a4a28156cd032",4511},
            {"yuu2",1355904,"235b62562ea9b944f29d9eb533e4c34be75b8e1f6eb653d6993e73ae7b72e203",4612},
            {"yuu3",1314457,"8f056582ff42b292708688bc5fae7dd601f623ef8f82dd33bd02058e0ded07fc",1500},
            {"yoru1",1474305,"855c73ce47e24ebdd25137bc6a82a94f92c3caad53407d558062247d312a4aa2",466},
            {"yoru2",1675076,"b832b802263b05b92580b05983867d15dc071e0b005385b93a9d46596a08723c",2925},
            {"yoru3",1360269,"f86c711d4c2a4da3e56b4578fd2994285903a8e82ed6d2724b871a8a53eff64b",273},
            {"yoru4",1710832,"247522831969d6ab33973ce67dff757987eeef69e952c3a7e26df8ce993bef01",1125},
            {"yoru5",1444075,"8fb36d508a30737e7e1d307d666be72ad1fd8f34258f58c65bce643883025042",814},
            {"yoru6",1562103,"ac1d646337ffa3bed5eac9d1b3e241afc24a781d05dbb37247c0f44e9669b888",0},
            {"yoru7",1672083,"2d7a1050f23feddd5742dd8759149a6bcc632ec2817358a3d8f7880f1258f663",195},
        };
        check(index>=0 && index<static_cast<int>(std::size(references)),"Reference music bank");
        return references[index];
    }

    static void Run(StartupCoordinator& session,const Path& directory) {
        TitleBgm music(session,directory);
        check(!music.Prepare(-1) && !music.Prepare(25) && !music.Playing(),"Music bounds");
        std::uint64_t total=0, scaled=0;
        for(int index=0;index<25;++index) {
            const auto& want=Bank(index);
            if(!music.Prepare(index))
                throw std::runtime_error(std::string("Music preparation failed at ")+want.bank+" "+music.Error());
            const auto* clip=music.PreparedClip(index);
            check(clip && clip->channels==2 && clip->sample_rate==44100 &&
                  clip->FrameCount()==want.frames && !music.Playing(),"Music clip dimensions");
            check(core::sha256_hex(reinterpret_cast<const std::uint8_t*>(clip->samples.data()),
                                   clip->samples.size()*2)==want.digest,"Reference PCM mismatch");
            for(unsigned setting=0;setting<5;++setting) {
                check(music.SetVolumeSetting(setting),"Music volume selection");
                scaled+=Compare(music,index,want,0,false,Envelope::steady,setting);
                scaled+=Compare(music,index,want,want.frames-113,true,Envelope::steady,setting);
                scaled+=Compare(music,index,want,want.frames-113,false,Envelope::recover,setting);
                scaled+=Compare(music,index,want,want.frames-113,false,Envelope::fade,setting);
                scaled+=Compare(music,index,want,want.frames-113,true,Envelope::fade,setting);
                check(!music.Playing(),"Preparing an envelope started music");
            }
            check(music.SetVolumeSetting(3) && music.SetSuspended(true) && music.Start(index) &&
                  music.Playing() && music.player_.IsPaused(),"Suspended music start");
            check(music.Start(index) && music.DuckForCharacter(true) && music.player_.IsPaused() &&
                  music.SetVolumeSetting(4) && music.player_.IsPaused() &&
                  music.DuckForCharacter(false) && music.player_.IsPaused() &&
                  music.FadeOut() && music.player_.IsPaused(),"A mix transition lost suspension");
            check(music.SetSuspended(false) && !music.player_.IsPaused(),"Resume music");
            music.Stop();
            check(!music.Playing(),"Music did not stop");
            if(index==4) {
                check(!music.Render(index,want.frames,false,Envelope::steady).clip,"Ending wrapped");
                check(music.Submit(music.Render(index,want.frames-2205,false,Envelope::steady)),
                      "Ending queue rejected");
                const auto deadline=std::chrono::steady_clock::now()+2s;
                while(music.Playing() && std::chrono::steady_clock::now()<deadline)
                    std::this_thread::sleep_for(2ms);
                check(!music.Playing(),"Ending did not finish");
                music.Stop();
            }
            total+=clip->FrameCount();
            std::cout<<"Bank "<<index<<' '<<want.bank<<" frames "<<want.frames<<'\n';
        }
        check(total==51610909 && scaled==1362978774,"Missing music frames");
        std::cout<<"Music banks 25 loops 24 ending 1 settings 5 streams 625 frames "<<total
                 <<" samples "<<scaled<<'\n';
    }
};
} // namespace dokodemo::gameplay