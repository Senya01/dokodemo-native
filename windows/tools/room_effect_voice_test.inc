// Compare the PCM supplied to the voice queue, before host mixing.
// All voice operations in this test require the null sink.
#include "core_hash.h"
#include "room_actor_commands_test.inc"
#include "gameplay/post_profile_mesh.h"
#include "gameplay/room_gift_roulette.h"
#include "gameplay/room_activity_selector.h"
#include "recovered/rng_native.h"
#include "gameplay/room_inventory.h"
#include <fstream>
#include <set>

namespace dokodemo::gameplay {
struct TitleEffectTests {
    using Effects = TitleEffects;
    using Voice = Effects::Voice;
    using Key = std::array<unsigned,3>;

    static bool InCatalogue(const Key& key) {
        // Independent SEQD ranges. Actor 4/24 and system 4/0..8 are stop
        // commands. Of the three two-port cues, only 5/1/5 has a dry mix.
        const auto [bank,group,seq] = key;
        if (bank < 5) {
            constexpr unsigned group3[]{32,19,23,22,26};
            return (group == 3 && seq < group3[bank]) ||
                   (group == 4 && (seq < 24 || seq == 25));
        }
        return bank == 5 && ((group == 0 && seq < 15) ||
                             (group == 1 && seq < 9 && seq != 1 && seq != 3) ||
                             (group == 2 && seq < 12) ||
                             (group == 4 && (seq == 9 || seq == 10)));
    }

    static void CheckPcm(const Effects::Note& source, const Voice& prepared, unsigned gain) {
        const auto& clip = prepared.clip;
        check(clip && clip->channels == 2 && clip->sample_rate == source.rate &&
              clip->samples.size() == 2 * source.samples.size(), "Effect format changed");
        // BOOT first applies the event gain to the region level and then
        // places a dry mono note at the center of the stereo field.
        const auto scale = int((source.level * gain >> 7) * 2896 >> 12);
        for (size_t i = 0; i < source.samples.size(); ++i) {
            const int v = int(source.samples[i]) * scale;
            const int expected = v / 4096 - int(v < 0 && v % 4096 != 0);
            if (clip->samples[2*i] != expected || clip->samples[2*i+1] != expected)
                throw std::runtime_error("Effect PCM differs from centered dry note");
        }
    }

    // Enumerate the actual DAK words used by ColdRoomActor. A motion key
    // appearing in a file does not establish that a scene will request it.
    static std::set<Key> CheckMotions(Effects& effects, const std::filesystem::path& directory) {
        std::map<Key,std::set<unsigned>> requests;
        unsigned commands = 0, past_end = 0;
        core::Sha256 timeline;
        // The gift dialogue adds the 4/5 motion to the other four banks.
        // Match each actor's own DAK tick before merging duplicate requests.
        constexpr unsigned at45[]{2560,1920,1280,1600,1920};
        std::array<unsigned,5> hits{}, ticks45{};
        for (unsigned bank = 0; bank < 6; ++bank) {
            RoomMesh mesh;
            std::string error;
            const auto path = directory.parent_path() / "game/post-profile" /
                              ("actor-" + std::to_string(bank) + ".bin");
            if (!mesh.Load(path,error)) throw std::runtime_error(error);
            for (unsigned i = 0; mesh.Duration(i); ++i) {
                for (const auto& [at,word,node] : mesh.SoundKeys(i)) {
                    check(node>=0, "Motion sound has no actor joint");
                    const std::uint32_t fields[]{bank,i,mesh.Duration(i),at,word,unsigned(node)};
                    timeline.update(reinterpret_cast<const std::uint8_t*>(fields),sizeof(fields));
                    if (at > mesh.Duration(i)) {
                        ++past_end;
                        continue;
                    }
                    if (bank < 5 && (word & 0xFFFF00FFu) == 0x06040005u) {
                        check(word == 0x06045005u && at == at45[bank] && mesh.Duration(i) == 5760,
                              "Wrong 4/5 motion volume, tick or duration");
                        ticks45[bank] = at;
                        ++hits[bank];
                    }
                    requests[{bank,(word >> 16) & 255,word & 255}].insert((word >> 8) & 255);
                    ++commands;
                }
            }
        }
        check(hits == std::array<unsigned,5>{1,1,1,1,1}, "Expected one 4/5 motion per actor");
        std::cout << "Effect motion 4/5 banks " << hits.size() << " volume 80 ticks";
        for (auto tick : ticks45) std::cout << ' ' << tick;
        std::cout << '\n';
        std::set<Key> dry;
        unsigned variants = 0, missing = 0, renders = 0;
        std::uint64_t frames = 0;
        for (const auto& [key,volumes] : requests) {
            const auto& note = effects.room_notes_.at(key);
            const auto [bank,group,seq] = key;
            for (unsigned volume : volumes) {
                const RoomSound request{bank,group,seq,volume,true};
                if (note) {
                    dry.insert(key);
                    ++variants;
                } else {
                    check(effects.Play(request) && effects.menu_.empty() && !effects.CharacterVoicePlaying(),
                          "Absent DAK key opened a voice");
                    ++missing;
                }
                for (unsigned setting = 0; setting < 5; ++setting) {
                    effects.SetVolumeSetting(setting);
                    Voice voice;
                    check(effects.Prepare(request,voice) && !voice.character && bool(voice.clip) == bool(note),
                          "Unexpected DAK note lookup or channel");
                    if (!note) continue;
                    CheckPcm(*note,voice,std::min(128u, setting * (volume >> 2)));
                    frames += voice.clip->FrameCount();
                    ++renders;
                }
            }
        }
        check(commands == 1860 && past_end == 4 && requests.size() == 204 && dry.size() == 200 &&
              variants == 552 && missing == 4 && renders == 2760 && frames == 25113340,
              "Incomplete motion sound volume matrix");
        std::cout << "Effect cue timeline " << commands << " past_end " << past_end
                  << " sha256 " << core::hex_digest(timeline.digest()) << '\n';
        std::cout << "Effect DAK commands " << commands << " keys " << requests.size()
                  << " dry_variants " << variants << " absent " << missing
                  << " scaled " << renders << " stereo " << frames << '\n';
        return dry;
    }

    // Drive the actual one-shot allocator with the actor's current update.
    // The test clock advances by the Windows title period. Time spent in
    // other, unrelated commands cannot cut short the last active voice.
    struct MotionQueue final : ActorSoundRun::Output {
        audio::ScopedNullClock clock;
        Effects effects;
        struct Slot {
            std::shared_ptr<const audio::PcmClip> clip;
            std::uint64_t start, generation, end;
        };
        std::vector<Slot> slots;
        std::uint64_t origin=0,frames=0;
        unsigned launched=0,missing=0,overlaps=0,reused=0,peak=0;

        explicit MotionQueue(const std::filesystem::path& directory) : effects(directory) {
            effects.LoadRoomNotes();
            effects.SetVolumeSetting(3);
        }

        unsigned CheckSlots() const {
            check(effects.menu_.size()==slots.size() && !effects.CharacterVoicePlaying(),
                  "Unexpected character voice or motion player count");
            unsigned live=0;
            for (std::size_t i=0;i<slots.size();++i) {
                const auto& s=slots[i];
                const auto actual=effects.menu_[i]->InspectNullQueue().value();
                const auto us=clock.Microseconds()-s.start;
                const auto frames=std::min(s.clip->FrameCount(),us*s.clip->sample_rate/1000000);
                const bool playing=clock.Microseconds()<s.end;
                check(actual.generation==s.generation && actual.clip==s.clip && actual.playing==playing &&
                      actual.elapsed_frames==frames && actual.cursor_frame==frames &&
                      actual.volume==1.f && !actual.loop && !actual.paused && !actual.device_unavailable,
                      "Effect changed an overlapping queue, timing or generation");
                live+=playing;
            }
            return live;
        }

        void Begin() override {
            auto end=clock.Microseconds();
            for (const auto& s:slots) end=std::max(end,s.end);
            check(clock.SetMicroseconds(end) && !CheckSlots(),"Motion voice did not drain");
            origin=end;
        }

        void Submit(unsigned tick,const RoomSound& request) override {
            check(request.scaled,"Motion cue lost its event gain");
            SubmitAtGain(tick,request,std::min(128u,3*(request.volume>>2)));
        }

        void SubmitAtGain(unsigned tick,const RoomSound& request,unsigned gain) {
            const auto time=origin+std::uint64_t(tick)*1001000/30;
            check(clock.SetMicroseconds(time),"Motion timeline moved backwards");
            const auto prior=CheckSlots();
            std::size_t free=0;
            while (free<slots.size() && slots[free].end>time) ++free;
            const auto& note=effects.room_notes_.at({request.bank,request.group,request.sequence});
            check(effects.Play(request) && effects.Error().empty(),"Live motion sound rejected");
            if (!note) {
                check(CheckSlots()==prior,"Absent motion note changed an active player");
                ++missing;
                return;
            }
            const auto state=effects.menu_.at(free)->InspectNullQueue().value();
            CheckPcm(*note,{state.clip,false},gain);
            if (!request.scaled) {
                const auto& pcm=state.clip->samples;
                check(std::any_of(pcm.begin(),pcm.end(),[](auto v){return v!=0;})==(gain!=0),
                      "Unexpected PRESENT silence or mute leak");
            }
            const auto generation=free<slots.size()?slots[free].generation+1:1;
            const auto count=state.clip->FrameCount();
            const auto end=time+(count*1000000+note->rate-1)/note->rate;
            if (free==slots.size()) slots.push_back({});
            else ++reused;
            slots[free]={state.clip,time,generation,end};
            check(CheckSlots()==prior+1,"One-shot player failed to start");
            peak=std::max(peak,prior+1);
            overlaps+=prior!=0;
            ++launched;
            frames+=count;
        }
    };

    // PRESENT uses unscaled cues. The full dry-note sweep exercises a
    // different gain law even when the bank and sequence match.
    static void CheckGiftPlayback(const std::filesystem::path& directory) {
        RoomInventory bag;
        std::string error;
        if (!bag.Load(directory.parent_path() / "game",error)) throw std::runtime_error(error);
        check(bag.AwardGiftOnDate(0,0,{},0x261119)==0 && bag.AwardGiftOnDate(1,3,{},0x261119)==1,
              "Missing gift labels for PRESENT");
        const RoomGiftRoulette::Labels labels{bag.slot_item(0)->name,bag.slot_item(1)->name};
        constexpr unsigned gains[]{0,15,45,70,105};
        std::set<std::array<unsigned,4>> cells;
        MotionQueue player(directory);
        unsigned spins=0,clicks=0,muted=0;
        for (unsigned actor=0; actor<5; ++actor) for (unsigned seat : {0u,1u}) {
            const unsigned end=seat ? 239 : 232;
            for (unsigned setting=0; setting<5; ++setting) {
                player.Begin();
                player.effects.SetVolumeSetting(setting);
                RoomGiftRoulette wheel(labels,seat,actor,{},{});
                std::vector<RoomSound> cues;
                check(!wheel.Advance(cues) && cues.empty(),"Premature gift cue");
                wheel.Start(1-seat);
                unsigned count=0,last=0;
                for (unsigned tick=1; tick<=end; ++tick) {
                    cues.clear();
                    const bool done=wheel.Advance(cues);
                    check(done==(tick==end) && cues.size()<=1 && (!done || !cues.empty()),
                          "Missing or duplicate gift completion");
                    if (cues.empty()) continue;
                    const auto& cue=cues.front();
                    const Key key{cue.bank,cue.group,cue.sequence};
                    check(!cue.scaled && cue.volume==128 && key==(done ? Key{actor,4,12} : Key{5,1,4}),
                          "Unexpected PRESENT sound key or gain mode");
                    player.SubmitAtGain(tick,cue,gains[setting]);
                    cells.insert({cue.bank,cue.group,cue.sequence,setting});
                    if (!setting) ++muted;
                    if (!done) {
                        if (!count) check(tick==1,"PRESENT lost its initial click");
                        ++count;
                        last=tick;
                    }
                }
                check(count==(seat ? 86u : 84u) && last==(seat ? 226u : 228u),"Wrong gift click cadence");
                cues.clear();
                check(!wheel.Advance(cues) && cues.empty(),"PRESENT repeated its final cue");
                clicks+=count;
                ++spins;
            }
        }
        player.Begin(); // Inspect every slot after the last result has retired.
        check(cells.size()==30 && spins==50 && clicks==4250 && player.launched==4300 &&
              !player.missing && muted==860,"Incomplete PRESENT audio matrix");
        std::cout<<"Effect roulette cells "<<cells.size()<<" spins "<<spins<<" clicks "<<clicks
                 <<" started "<<player.launched<<" muted "<<muted<<'\n';
    }

    // Hold the destination fixed. The last three commands play a
    // mood-specific gesture before the walk. Check both on one clock.
    static void CheckSelectedWalks(const std::filesystem::path& game,MotionQueue& player) {
        ActorSoundRun run{&player};
        for (unsigned model=0;model<5;++model) {
            RoomActivitySelector selector;
            ColdRoomActor home;
            std::string error;
            if (!selector.Load(game/"assets/game/post-profile",error,model) ||
                !home.Load(game,model,2,error)) throw std::runtime_error(error);
            home.EnterWithoutInvitation();
            for (unsigned i=0;i<2500 && !home.entrance_finished();++i)
                check(home.Advance(),"Home walk setup failed");
            check(home.entrance_finished() && home.command_ready(),"Missing home walk start");
            ActorCueTest cues(game,model,run);
            for (unsigned mood=0;mood<4;++mood) {
                auto actor=home;
                actor.SetMood(int(mood));
                recovered::RngNativeOwner rng;
                // Second draws 110341977 and 763369916 select the third and
                // fourth rows from the end of the respective filtered lists.
                rng.ApplyInitializerTimeT32(mood ? 1798474172u : 1798474282u,1,"Home walk audio");
                const auto pick=selector.Select({false,0,int(actor.source_field58()),
                                                 int(actor.source_field50()),2,int(mood),false},rng);
                constexpr unsigned commands[]{423,438,433,428};
                check(pick.command==commands[mood] && actor.RequestActivity(*pick.command) &&
                      !actor.command_ready(),"Home selector failed to post the expected walk");
                cues.Begin(*pick.command,mood);
                const auto before=player.launched;
                unsigned gestures=0,steps=0;
                for (unsigned tick=0;tick<2500 && !actor.command_ready();++tick) {
                    const bool walking=actor.source_field50()==0;
                    cues.Step(actor);
                    check(actor.started_activity()==(tick ? std::nullopt : pick.command),
                          "Walk admission missing or repeated");
                    for (const auto& sound:actor.sounds()) {
                        if (walking) {
                            check(sound.group==3 && sound.sequence<=1,"Unexpected footstep");
                            ++steps;
                        } else {
                            check(!steps && sound.group==(model==1 ? 3u : 4u) &&
                                  sound.sequence==(model==1 ? 17u : 11u),"Wrong gesture before walk");
                            ++gestures;
                        }
                    }
                }
                cues.CheckGait(mood);
                check(actor.command_ready() && actor.position()==std::array<float,2>{-800.f,100.f} &&
                      gestures==(mood ? 3u : 0u) && steps>=4 && player.launched-before==gestures+steps,
                      "Home walk lost its gesture, repeated steps or one-shot playback");
            }
        }
        player.Begin();
    }

    static void CheckActorPlayback(const std::filesystem::path& directory) {
        MotionQueue player(directory);
        actor_test::VerifyAllCommands(directory.parent_path().parent_path(),&player);
        player.Begin(); // The last sequence has no next request to flush it.
        check(player.launched && player.missing && player.peak>1 && player.overlaps &&
              player.launched==player.reused+player.slots.size(),"Incomplete actor playback");
        std::cout<<"Actor playback started="<<player.launched<<" missing="<<player.missing
                 <<" overlaps="<<player.overlaps<<" peak="<<player.peak<<" reused="<<player.reused
                 <<" frames="<<player.frames<<'\n';
        CheckSelectedWalks(directory.parent_path().parent_path(),player);
    }

    // Exercise the remaining catalogue and keep queue-completion checks
    // for the 4/5 entries now covered by the actor motion bundles.
    static void CheckAdditional(const Effects& reference, const std::set<Key>& motions) {
        audio::ScopedNullClock clock;
        Effects effects(reference.directory_);
        effects.SetVolumeSetting(3);
        unsigned ended = 0, zero = 0, motions45 = 0;
        std::uint64_t frames45 = 0;
        std::uint64_t frames = 0, zero_frames = 0;
        for (const auto& [key,note] : reference.room_notes_) {
            const auto [bank,group,seq] = key;
            const bool system = bank == 5 && (group == 0 ||
                (group == 1 && (seq == 5 || seq == 6 || seq == 8)));
            const bool motion45 = bank < 5 && group == 4 && seq == 5;
            if (motion45) check(motions.count(key) && note && note->rate == 22050 &&
                                note->level == 2519 && note->samples.size() == 31976,
                                "Missing actor 4/5 sound or changed note");
            if (!note || (motions.count(key) && !motion45) || system) continue;
            const auto start = clock.Microseconds();
            const unsigned volume = motion45 ? 80 : 100;
            check(effects.Play({bank,group,seq,volume,true}) && effects.menu_.size() == 1 &&
                  !effects.CharacterVoicePlaying(), "Unexpected catalogue route");
            const auto& player = *effects.menu_.front();
            const auto state = player.InspectNullQueue().value();
            check(state.playing && !state.paused && !state.loop && !state.cursor_frame &&
                  state.generation == ended + 1 && state.volume == 1.f, "Catalogue voice failed to start");
            CheckPcm(*note,{state.clip,false},motion45 ? 60 : 75);
            const auto count = state.clip->FrameCount();
            const bool silent = std::all_of(state.clip->samples.begin(),state.clip->samples.end(),
                                            [](auto v) { return !v; });
            check(silent == (note->level == 0), "Catalogue silence differs from the original region");
            if (silent) {
                ++zero;
                zero_frames += count;
            }
            const auto end = start + (count * 1000000 + note->rate - 1) / note->rate;
            check(clock.SetMicroseconds(end - 1) && player.IsPlaying() &&
                  player.InspectNullQueue().value().cursor_frame == count - 1 &&
                  clock.SetMicroseconds(end) && !player.IsPlaying() &&
                  player.InspectNullQueue().value().cursor_frame == count, "Catalogue voice duration changed");
            if (motion45) {
                ++motions45;
                frames45 += count;
            } else {
                frames += count;
            }
            ++ended;
        }
        check(motions45 == 5 && frames45 == 159880, "Incomplete 4/5 motion queue check");
        check(ended - motions45 == 65 && frames == 881468 && zero == 27 && zero_frames == 268884,
              "Incomplete catalogue-only queue check");
        std::cout << "Effect motion 4/5 completed "
                  << motions45 << " frames " << frames45 << '\n';
        std::cout << "Effect catalogue extra " << (ended - motions45) << " frames " << frames
                  << " zero_gain " << zero << " zero_frames " << zero_frames << '\n';
    }

    // Controlled requests from BOOT 4644C and 46128. The independent
    // room_cap_audio_reference.py projects the original ISO at each SE level.
    static void CheckPortCues(const std::filesystem::path& directory) {
        struct Expected {
            unsigned seq, second_start, first_end, second_end, frames;
            const char* stereo[5];
        };
        constexpr Expected cues[] = {
            {1,3925,70075,73162,76249,{
                "78da1e5582f2533831a0de56b1b85928c471260ea0d93eb9b7f9658e5e32e2f8",
                "f329208ca3be20acf6457c51af1a9c1c1014527c2bc8016a2fac04e5f27c619f",
                "94a298eb0cef5c90d03f78ed9a53967b242384978094a9339b273e8b9198c5c0",
                "f0c351c8c08ef2ac294691aa0f5d174845a58acba82f39a782eb24da1d8fed18",
                "3fd871cdcb6a2b660f2840376fab2a5248c96d1d3e306d3c1af2dd6051d675b5"}},
            {3,0,16660,33320,33320,{
                "f3818df9fee756f412035f6667f55b2089f20853a1922e0a0d756b5dd71aec45",
                "46ed20f16fccfbe70704151c4d5e3fc80cc9ca637eebd299715ae1ad1861978a",
                "ca26154fda5c7650d28fa10db5eefde73e7eaff404cc13d3fdeaa07bea686e6f",
                "63852fccdf505d47382d5aff13dcc8ed634ea74cca33a0576c94cb1e2eda927d",
                "100ae0b8104991d543251f42df4f8f05745a4faaa959501ed9e7c24409e7dd40"}}
        };
        audio::ScopedNullClock clock;
        Effects missing(directory / "room-ports.bin");
        check(!missing.Play({5,1,1,128,false}) && !missing.Error().empty() &&
              !missing.port_cues_ && missing.menu_.empty(), "Missing port bank started a voice");
        Effects effects(directory);
        check(!effects.Play({5,1,3,100,false}) && !effects.Play({5,1,1,128,true}) &&
              effects.menu_.empty() && !effects.port_cues_, "Unexpected port sequence mode");
        unsigned generation = 0;
        for (const auto& cue : cues) {
            unsigned ended = 0, muted = 0;
            for (unsigned setting = 0; setting < 5; ++setting) {
                effects.SetVolumeSetting(setting);
                const auto start = clock.Microseconds();
                if (!effects.Play({5,1,cue.seq,128,false})) throw std::runtime_error(effects.Error());
                check(effects.menu_.size() == 1 && !effects.CharacterVoicePlaying(),
                      "CComCap used the wrong channel");
                const auto& player = *effects.menu_.front();
                const auto state = player.InspectNullQueue().value();
                const auto& clip = state.clip;
                ++generation;
                check(state.playing && !state.paused && !state.loop && !state.cursor_frame &&
                      state.generation == generation && state.volume == 1.f && clip &&
                      clip->FrameCount() == cue.frames && clip->channels == 2 && clip->sample_rate == 44100,
                      "Unexpected CComCap buffer");
                const auto& samples = clip->samples;
                check(core::sha256_hex(reinterpret_cast<const std::uint8_t*>(samples.data()),
                                       samples.size() * 2) == cue.stereo[setting],
                      "CComCap stereo differs from the original ports");
                const auto silent = [&](unsigned first, unsigned end) {
                    return std::all_of(samples.begin() + 2 * first,samples.begin() + 2 * end,
                                       [](auto v) { return !v; });
                };
                const bool mute = !setting;
                check((!cue.second_start || silent(0,cue.second_start) == mute) &&
                      silent(cue.second_start,cue.first_end) == mute &&
                      silent(cue.first_end,cue.second_end) == mute && silent(cue.second_end,cue.frames),
                      "CComCap lost a port, a stop or the trailing wait");
                muted += silent(0,cue.frames);
                const auto boundary = [&](unsigned frame) {
                    const auto us = start + (frame * 1000000ULL + 44099) / 44100;
                    check(clock.SetMicroseconds(us - 1) && player.IsPlaying() &&
                          player.InspectNullQueue().value().cursor_frame == frame - 1 &&
                          clock.SetMicroseconds(us), "CComCap crossed a boundary early");
                    const auto after = player.InspectNullQueue().value();
                    check(after.cursor_frame == frame && after.playing == (frame < cue.frames) &&
                          after.clip == clip && after.generation == generation && !after.loop,
                          "CComCap interrupted, repeated or overran its sequence");
                };
                if (cue.second_start) boundary(cue.second_start);
                boundary(cue.first_end);
                boundary(cue.second_end);
                if (cue.frames > cue.second_end) boundary(cue.frames);
                ++ended;
            }
            check(ended == 5 && muted == 1, "Incomplete CComCap SE sweep");
            std::cout << "Effect CComCap sequence " << cue.seq << " second " << cue.second_start
                      << " stops " << cue.first_end << ' ' << cue.second_end << " frames " << cue.frames
                      << " ended " << ended << " muted " << muted << '\n';
        }
    }

    // These are direct catalogue requests. No packaged motion or current
    // scene asks for a standalone D1. The stops inside 5/1/1 are separate.
    static void CheckPortStops(const std::filesystem::path& directory) {
        audio::ScopedNullClock clock;
        Effects effects(directory);
        const auto dry = [&](Key key) -> const Effects::Note& { return effects.room_notes_.at(key).value(); };
        check(effects.Play({0,4,24,128,true}) && effects.Error().empty() && effects.port_stops_.size() == 14 &&
              effects.menu_.empty() && !effects.character_.InspectNullQueue().value().generation,
              "Standalone D1 started a voice or failed to load");
        constexpr unsigned expected[]{89,76,80,79,83,73};
        for (const auto& [key,port] : effects.port_stops_) {
            const auto [bank,group,seq] = key;
            check(bank < 6 && group == 4 && (bank == 5 ? seq < 9 : seq == 24) && port == expected[bank] &&
                  !effects.room_notes_.count(key), "Wrong D1 key, port or dry note");
        }
        // Check the decoder on private copies of the actual bank records.
        // In particular, 0x6D would give 73 with unchecked BCD arithmetic.
        Effects::StopRecords records{};
        std::ifstream in(directory / "room-ports.bin",std::ios::binary);
        const auto tail = std::streamoff(records.size() + core::Sha256Digest{}.size());
        check(bool(in.seekg(-tail,std::ios::end).read(reinterpret_cast<char*>(records.data()),records.size())) &&
              effects.DecodePortStops(records) == effects.port_stops_, "D1 table differs from the bank");
        const auto reject = [&](std::size_t offset, std::uint8_t value) {
            auto invalid = records;
            invalid.at(offset) = value;
            bool rejected = false;
            try { effects.DecodePortStops(invalid); } catch (const std::runtime_error&) { rejected = true; }
            check(rejected, "Invalid D1 record accepted");
        };
        reject(0,6); reject(1,3); reject(2,25); reject(3,3); // Bank, group, dry-key collision, length.
        reject(4,0xd2); reject(5,2); reject(6,0x88); reject(7,0); // Release, operand, active port, end.
        reject(5 * 8 + 6,0x6d); reject(6 * 8 + 2,0); // Invalid BCD and duplicate system key.
        check(!effects.Play({0,4,26,128,true}) && !effects.Play({5,4,11,128,true}) &&
              !effects.Play({6,4,0,128,true}) && !effects.Play({0,4,24,256,true}) &&
              !effects.Play({5,4,0,129,false}) && !effects.Error().empty() && effects.menu_.empty(),
              "Unknown group 4 key or invalid volume treated as a stop");

        // Real DAK controls from all six banks. Toro 3/9 plays port 73,
        // the very number in each SE_SYS standalone D1.
        effects.SetVolumeSetting(3);
        check(effects.Play(3) && effects.CharacterVoicePlaying(), "Missing parallel character voice");
        for (unsigned bank = 0; bank < 6; ++bank) {
            const unsigned seq = bank == 5 ? 9 : 25;
            check(effects.Play({bank,4,seq,128,true}) && effects.menu_.size() == bank + 1,
                  "Group 4 note mistaken for a stop");
            CheckPcm(dry({bank,4,seq}),{effects.menu_.back()->InspectNullQueue().value().clip,false},96);
        }
        check(effects.Play({0,3,9,100,true}) && effects.menu_.size() == 7, "Missing parallel port 73");
        CheckPcm(dry({0,3,9}),{effects.menu_.back()->InspectNullQueue().value().clip,false},75);
        check(effects.Play({5,1,1,128,false}) && effects.menu_.size() == 8, "Missing timed port pair");

        const auto snapshot = [&](std::size_t index) {
            const auto& player = index ? *effects.menu_.at(index - 1) : effects.character_;
            return player.InspectNullQueue().value();
        };
        std::vector<audio::NullQueueSnapshot> initial;
        std::vector<std::vector<std::int16_t>> pcm;
        for (std::size_t i = 0; i <= effects.menu_.size(); ++i) {
            const auto state = snapshot(i);
            check(state.playing && state.clip && state.generation == 1 && !state.cursor_frame &&
                  state.clip->FrameCount() * 1000 > 104ULL * state.clip->sample_rate &&
                  state.clip->FrameCount() <= 4ULL * state.clip->sample_rate,
                  "Parallel voice failed to start");
            initial.push_back(state);
            pcm.push_back(state.clip->samples);
        }
        const auto unchanged = [&](std::uint64_t us, bool paused) {
            check(effects.menu_.size() + 1 == initial.size(), "Standalone D1 changed the queue count");
            for (std::size_t i = 0; i < initial.size(); ++i) {
                const auto state = snapshot(i);
                const auto& clip = initial[i].clip;
                const auto end = clip->FrameCount();
                const auto frame = std::min(end, us * clip->sample_rate / 1000000);
                check(state.clip == clip && state.generation == initial[i].generation && !state.loop &&
                      state.volume == initial[i].volume && state.elapsed_frames == frame &&
                      state.cursor_frame == frame && state.playing == (frame < end) && state.paused == paused,
                      "Standalone D1 interrupted, repeated or changed a parallel voice");
            }
        };
        unsigned calls = 0;
        for (unsigned setting = 0; setting < 5; ++setting) {
            effects.SetVolumeSetting(setting);
            const auto us = 100000u + setting * 1000u; // Both timed ports and the short Toro note are live.
            const bool paused = setting == 2;
            check(clock.SetMicroseconds(us + (setting > 2 ? 50000u : 0u)), "Port clock regressed");
            if (paused) check(effects.SetSuspended(true) && clock.SetMicroseconds(us + 50000u),
                              "Could not hold the parallel voices");
            for (const auto& entry : effects.port_stops_) {
                const auto [bank,group,seq] = entry.first;
                for (bool scaled : {false,true}) {
                    check(effects.Play({bank,group,seq,scaled ? 255u : 128u,scaled}) && effects.Error().empty(),
                          "Standalone D1 was rejected");
                    unchanged(us,paused);
                    ++calls;
                }
            }
            if (paused) check(effects.SetSuspended(false), "Could not resume the parallel voices");
        }
        check(calls == 140 && clock.SetMicroseconds(4050000), "Incomplete standalone D1 sweep");
        unchanged(4000000,false);
        for (std::size_t i = 0; i < initial.size(); ++i)
            check(initial[i].clip->samples == pcm[i], "Standalone D1 changed submitted PCM");
        std::cout << "Effect standalone D1 keys " << effects.port_stops_.size() << " requests " << calls
                  << " parallel " << initial.size() << " new_frames 0\n";
    }

    static void CheckCardPreview(Effects& effects) {
        // The meeting test checks the actual request. Replay its unscaled
        // 41FC0 arguments here at every SE setting, including the default.
        constexpr unsigned gains[]{0,15,45,70,105};
        constexpr int nonzero[]{0,13293,13333,13344,13347};
        constexpr std::uint64_t rate = 15382, frames = 13412;
        constexpr auto end_us = (frames * 1000000 + rate - 1) / rate;
        const auto& note = effects.room_notes_.at({5,1,6}).value();
        check(note.rate == rate && note.level == 2267 && note.samples.size() == frames,
              "Unexpected card preview wave 11");
        audio::ScopedNullClock clock;
        for (unsigned setting = 0; setting < 5; ++setting) {
            const auto start = clock.Microseconds();
            effects.SetVolumeSetting(setting);
            check(effects.Play({5,1,6,128,false}) && effects.menu_.size() == 1 &&
                  !effects.CharacterVoicePlaying(), "Wrong card preview route");
            const auto& channel = *effects.menu_.front();
            const auto state = channel.InspectNullQueue().value();
            check(state.playing && !state.paused && !state.loop && !state.cursor_frame &&
                  state.generation == setting + 1 && state.volume == 1.f, "Card preview failed to start");
            CheckPcm(note, {state.clip,false}, gains[setting]);
            check(std::count_if(state.clip->samples.begin(),state.clip->samples.end(),
                                [](auto sample) { return sample != 0; }) == 2 * nonzero[setting],
                  "Card preview waveform or mute changed");
            check(clock.SetMicroseconds(start + end_us - 1) && channel.IsPlaying() &&
                  channel.InspectNullQueue().value().cursor_frame == frames - 1 &&
                  clock.SetMicroseconds(start + end_us) && !channel.IsPlaying() &&
                  channel.InspectNullQueue().value().cursor_frame == frames, "Card preview duration changed");
        }
    }

    static void CheckChannels(Effects& effects) {
        using namespace std::chrono_literals;
        effects.SetVolumeSetting(3);
        check(effects.Play(3) && effects.CharacterVoicePlaying(), "Character voice did not start");
        check(effects.Play(1) && effects.Play({4,4,22,100,true}) && effects.Play({5,0,3,100,true}),
              "Concurrent room or menu request failed");
        check(effects.menu_.size() == 3 && effects.SetSuspended(true), "One-shot channels collided");
        std::array<audio::Win32Player*,4> voices{&effects.character_, effects.menu_[0].get(),
                                                effects.menu_[1].get(), effects.menu_[2].get()};
        auto positions = [&] {
            std::array<std::uint32_t,4> frames{};
            for (size_t i = 0; i < voices.size(); ++i) {
                std::string error;
                check(voices[i]->IsPlaying() && voices[i]->IsPaused() &&
                      voices[i]->ElapsedPcmFrames(frames[i], error), "Lost suspended voice");
            }
            return frames;
        };
        const auto paused = positions();
        std::this_thread::sleep_for(40ms);
        check(positions() == paused && effects.SetSuspended(false), "Paused PCM advanced");
        for (const auto* voice : voices) check(!voice->IsPaused(), "Voice did not resume");
        const auto deadline = std::chrono::steady_clock::now() + 8s;
        for (const auto* voice : voices) {
            while (voice->IsPlaying() && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(10ms);
            check(!voice->IsPlaying(), "Effect did not end");
        }
        check(effects.Play(1) && effects.menu_.size() == 3 && effects.menu_[0]->IsPlaying(),
              "Finished voice did not return to the queue");
    }

    // tools/room_bank_audio_reference.py reads the source ISO independently.
    // Key order comes from room_notes_. The reference encodes little-endian
    // metadata followed by mono PCM and the centered SE 3, volume 127 output.
    struct BankReference {
        std::array<core::Sha256,6> banks;
        unsigned entries = 0;
        std::uint64_t frames = 0;

        void Add(const Key& key, const Effects::Note& note, const Voice& prepared) {
            const std::uint32_t fields[]{key[0],key[1],key[2],note.rate,note.level,
                                         static_cast<std::uint32_t>(note.samples.size())};
            auto& hash = banks.at(key[0]);
            hash.update(reinterpret_cast<const std::uint8_t*>(fields),sizeof(fields));
            hash.update(reinterpret_cast<const std::uint8_t*>(note.samples.data()),
                        note.samples.size() * sizeof(std::int16_t));
            const auto& stereo = prepared.clip->samples;
            hash.update(reinterpret_cast<const std::uint8_t*>(stereo.data()),
                        stereo.size() * sizeof(std::int16_t));
            frames += note.samples.size();
            ++entries;
        }

        void Verify() const {
            constexpr const char* expected[]{
                "56ef9493b985d418dabdba9f261dd594488f90425a1726fc7c8cf6fb5800add6",
                "afe06db2d743923bacc6e2dfbd27747c04a9e2ab766f733011ef8da50ef96284",
                "f69b6f2b9b7cf9884855f514d612cbcaf48a56e3109c5ff3b22c70a4ce99294c",
                "92bb002d415cfb10945ee81a3927e3bea3df68c6a56addc72f0733dd11dd1520",
                "e42d7943c33be49db7a985fb02403ac533c8d16a885b98081a211a7c8cff16d9",
                "cdf805318fdf9fd64de7feb79a557971141ed7d9075f6dd0acdde0d4964d21c1",
            };
            for (std::size_t index = 0; index < banks.size(); ++index) {
                if (core::hex_digest(banks[index].digest()) != expected[index])
                    throw std::runtime_error("Effect source reference mismatch in bank " + std::to_string(index));
            }
            std::cout << "Effect reference banks " << banks.size() << " dry " << entries
                      << " stereo " << entries << " frames " << frames << " gain 93\n";
        }
    };

    static void Run(const std::filesystem::path& directory) {
        check(audio::Win32Player::UsesNullOutput() && !audio::Win32Player::DeviceCount(), "Null audio required");
        Effects effects(directory);
        effects.LoadRoomNotes();
        const auto motions = CheckMotions(effects,directory);
        BankReference reference;
        std::array<unsigned,6> banks{};
        std::array<unsigned,6> samples{}, absent{};
        unsigned missing = 0, dry = 0, menu = 0;
        std::uint64_t frames = 0;
        Voice voice;
        for (const auto& entry : effects.room_notes_) {
            const auto [b, group, seq] = entry.first;
            check(InCatalogue(entry.first) == entry.second.has_value(), "Unexpected SEQD key or absent note");
            RoomSound request{b,group,seq,100,true};
            if (!entry.second) {
                ++absent.at(b);
                ++missing;
                continue;
            }
            // These source regions have real non-silent ADPCM but zero gain.
            const bool zero = group == 3 && seq >= 16 &&
                ((b == 0 && (seq <= 25 || seq == 30)) || (b == 2 && seq <= 21) ||
                 (b == 3 && seq <= 18) || (b == 4 && seq <= 22));
            check((entry.second->level == 0) == zero &&
                  std::any_of(entry.second->samples.begin(),entry.second->samples.end(),
                              [](auto v) { return v != 0; }), "Lost dry waveform or wrong zero-gain key");
            ++banks.at(b);
            samples.at(b) += static_cast<unsigned>(entry.second->samples.size());
            for (unsigned setting = 0; setting < 5; ++setting) {
                effects.SetVolumeSetting(setting);
                // 4AD30. Include both sides of integer truncation and clamping.
                for (auto v : {0u,3u,4u,99u,100u,127u,128u,171u,172u,255u}) {
                    request.volume = v;
                    check(effects.Prepare(request,voice) && !voice.character, "Wrong scaled effect route");
                    CheckPcm(*entry.second,voice,std::min(128u, setting * (v >> 2)));
                    if (setting == 3 && v == 127) reference.Add(entry.first,*entry.second,voice);
                    frames += voice.clip->FrameCount();
                    ++dry;
                }
                if (b == 5 && group == 0 && seq < 15) {
                    // 14834 uses D85B8 for these menu sounds, irrespective of
                    // the DAK volume argument. Level 3 reads the separate WAV.
                    constexpr unsigned gains[]{0,15,45,70,105};
                    check(effects.Prepare({b,group,seq,0,false},voice) && voice.character == (seq == 3),
                          "Wrong menu effect route");
                    CheckPcm(*entry.second,voice,gains[setting]);
                    frames += voice.clip->FrameCount();
                    ++menu;
                }
            }
        }
        check(banks == std::array<unsigned,6>{57,44,48,47,51,36} && missing == 4 && menu == 75,
              "Incomplete effect bank");
        for (size_t i = 0; i < banks.size(); ++i)
            std::cout << "Effect bank " << i << " dry " << banks[i] << " samples " << samples[i]
                      << " absent " << absent[i] << '\n';
        reference.Verify();
        bool invalid = false;
        try { effects.SetVolumeSetting(5); } catch (const std::out_of_range&) { invalid = true; }
        check(invalid && !effects.Play(-1) && !effects.Play(15) && !effects.Play({0,0,0,256,true}) &&
              !effects.Play({4,0,0,127,false}) && !effects.Play({5,1,5,128,false}) &&
              !effects.Play({5,255,255,0,true}) &&
              !effects.Error().empty() && effects.menu_.empty(), "Unknown note passed as silence");
        CheckActorPlayback(directory);
        CheckAdditional(effects,motions);
        CheckPortCues(directory);
        CheckPortStops(directory);
        CheckGiftPlayback(directory);
        CheckCardPreview(effects);
        CheckChannels(effects);
        check(audio::Win32Player::UsesNullOutput() && !audio::Win32Player::DeviceCount() &&
              effects.Error().empty(), "Effect queue left an error");
        std::cout << "Effects banks 6 notes " << effects.room_notes_.size()-missing << " absent " << missing
                  << " scaled " << dry << " menu " << menu << " stereo " << frames
                  << " concurrent 4 ended 4 reused 1\n";
    }
};
} // namespace dokodemo::gameplay
