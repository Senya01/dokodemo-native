// Inside RoomAudioFrameTests. Replay one captured CComCap batch at each SE
// setting. A room loss includes the preceding GAME70 word sound. The isolated
// two-request component check has no word. The null clock keeps the calls
// simultaneous and does not advance between queue inspections.
static void Shiritori(const std::filesystem::path& directory,const std::vector<RoomSound>& batch,unsigned actor,
                      const char* route=nullptr) {
    const auto check=[](bool ok,const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    check(audio::Win32Player::UsesNullOutput() && !audio::Win32Player::DeviceCount() &&
          actor<5 && !batch.empty() && batch.size()<=3,"Invalid CComCap null replay");
    const bool change=batch.size()==1 && batch.front().bank==5;
    const bool survivor=batch.size()==1 && !change;
    const unsigned bank=change ? 5u : actor, group=change ? 0u : 4u, sequence=change ? 6u : survivor ? 5u : 10u;
    // SE_SYS 0/6 plays wave 30 at note 64. Every SE_CHA_* 4/10 plays
    // wave 14 at note 46, and 4/5 plays wave 19 at note 51.
    const unsigned rate=change ? 20174u : 22050u, frames=change ? 2772u : survivor ? 31976u : 22372u;
    const unsigned level=change ? 2217u : 2519u;
    const auto end=(1000000ull*frames+rate-1)/rate;
    const auto first=batch.size()==3 ? 1u : 0u;
    if (first) check(batch[0].bank==5 && batch[0].group==1 && batch[0].sequence==1,
                     "Elimination did not follow the word");
    for (auto i=first;i<batch.size();++i)
        check(batch[i].bank==bank && batch[i].group==group && batch[i].sequence==sequence &&
              batch[i].volume==128 && !batch[i].scaled,"Unexpected CComCap seat request");

    // The GAME70 word and both GAME76 elimination voices share a start.
    // The word continues after both seats stop and ends in a silent wait.
    constexpr auto& word=port_pcm_references[0];
    static_assert(word.seq==1);
    std::vector<std::uint64_t> boundaries{end};
    if (first) {
        check(route && batch[0].volume==128 && !batch[0].scaled,"Wrong word request");
        for (auto frame:{word.second_start,word.first_end,word.second_end,word.frames})
            boundaries.push_back((1000000ull*frame+44099)/44100);
        std::sort(boundaries.begin(),boundaries.end());
    }
    unsigned words=0,seats=0;
    constexpr unsigned gains[]{0,15,45,70,105};
    audio::ScopedNullClock clock;
    TitleEffects effects(directory);
    if (!change) check(!effects.Play({actor,4,sequence,127,false}) && effects.menu_.empty(),
                       "CComCap accepted an unsupported unscaled volume");
    for (unsigned setting=0;setting<5;++setting) {
        const auto start=clock.Microseconds();
        effects.SetVolumeSetting(setting);
        for (const auto& sound:batch)
            check(effects.Play(sound) && effects.Error().empty(),"CComCap batch rejected by the native player");
        check(effects.menu_.size()==batch.size() && !effects.CharacterVoicePlaying(),
              "A simultaneous CComCap request was lost or stole the character voice");
        std::vector<audio::NullQueueSnapshot> submitted;
        for (const auto& voice:effects.menu_) submitted.push_back(voice->InspectNullQueue().value());
        if (first) {
            const auto& voice=submitted.front();
            check(voice.playing && !voice.cursor_frame && !voice.elapsed_frames &&
                  voice.generation==setting+1,"Concurrent Shiritori word did not start");
            const auto& clip=voice.clip;
            check(clip && clip->channels==2 && clip->sample_rate==44100 && clip->FrameCount()==word.frames &&
                  core::sha256_hex(reinterpret_cast<const std::uint8_t*>(clip->samples.data()),
                                   clip->samples.size()*2)==word.stereo[setting],
                  "Concurrent Shiritori word differs from the original two ports");
        }
        const auto& dry=effects.room_notes_.at({bank,group,sequence}).value();
        check(dry.rate==rate && dry.level==level && dry.samples.size()==frames,
              "CComCap key differs from the original dry note");
        const int volume=int((level*gains[setting]/128)*2896/4096);
        for (auto i=first;i<batch.size();++i) {
            const auto& state=submitted[i];
            check(state.playing && !state.paused && !state.loop && !state.cursor_frame &&
                  state.generation==setting+1 && state.clip && state.clip->channels==2 &&
                  state.clip->sample_rate==rate && state.clip->FrameCount()==frames,
                  "Wrong CComCap null queue generation or format");
            bool nonzero=false;
            for (unsigned j=0;j<frames;++j) {
                const auto expected=(int(dry.samples[j])*volume)>>12;
                check(state.clip->samples[2*j]==expected && state.clip->samples[2*j+1]==expected,
                      "CComCap seat PCM differs from the unscaled SE gain");
                nonzero|=expected!=0;
            }
            check(nonzero==(setting!=0),"Wrong CComCap zero-gain behavior");
        }
        for (auto boundary:boundaries) for (auto us:{boundary-1,boundary}) {
            check(clock.SetMicroseconds(start+us),"CComCap clock reversed");
            for (unsigned i=0;i<batch.size();++i) {
                const auto state=effects.menu_[i]->InspectNullQueue().value();
                const auto length=i<first ? word.frames : frames;
                const auto hz=i<first ? 44100u : rate;
                const auto cursor=std::min<std::uint64_t>(length,us*hz/1000000);
                check(state.clip==submitted[i].clip && state.generation==setting+1 && !state.loop &&
                      !state.paused && !state.device_unavailable && state.volume==1.f &&
                      state.playing==(cursor<length) && state.cursor_frame==cursor &&
                      state.elapsed_frames==cursor,"CComCap voice replaced or ended on the wrong sample");
            }
        }
        if (first) {
            ++words;
            seats+=unsigned(batch.size())-first;
        }
        // Both GAME70 port timelines are bounded at two seconds.
        check(clock.SetMicroseconds(start+2000001),"CComCap could not retire the previous batch");
    }
    if (first)
        std::cout<<"Shiritori audio "<<route<<" actor "<<actor<<" words "<<words<<" seats "<<seats
                 <<" word_frames "<<word.frames<<" seat_frames "<<frames<<'\n';
}

// Replay the captured Friends round on one clock. WindowState::FrameTicks
// advances 1001/30000 s per update. Keep multiple requests on one update
// simultaneous and only reuse a player after its own last sample.
using ShiritoriRun=std::vector<std::pair<unsigned,RoomSound>>;
static void ShiritoriOverlap(const std::filesystem::path& directory,const ShiritoriRun& run) {
    const auto check=[](bool ok,const char* why) { if(!ok) throw std::runtime_error(why); };
    constexpr unsigned ticks[]{36,37,37,67,68,98,102,102,102};
    constexpr unsigned slots[]{ 0, 1, 2, 1, 3, 0,  1,  2,  3};
    check(audio::Win32Player::UsesNullOutput() && !audio::Win32Player::DeviceCount() &&
          run.size()==std::size(ticks),"Incomplete Shiritori null replay");
    audio::ScopedNullClock clock;
    TitleEffects effects(directory);
    effects.SetVolumeSetting(3);
    struct Playing {
        std::shared_ptr<const audio::PcmClip> clip;
        std::uint64_t start=0,generation=0;
    };
    std::array<Playing,4> voices{};
    const auto inspect=[&](std::uint64_t us) {
        check(clock.SetMicroseconds(us) && !effects.CharacterVoicePlaying(),
              "Shiritori reversed time or took the character channel");
        unsigned active=0;
        for(std::size_t i=0;i<effects.menu_.size();++i) {
            const auto& v=voices.at(i);
            const auto q=effects.menu_[i]->InspectNullQueue().value();
            check(v.clip && q.clip==v.clip && q.generation==v.generation &&
                  !q.loop && !q.paused && q.volume==1.f,"Shiritori replaced or paused a live effect");
            const auto cursor=std::min<std::uint64_t>(v.clip->FrameCount(),
                                                       (us-v.start)*v.clip->sample_rate/1000000);
            check(q.cursor_frame==cursor && q.playing==(cursor<v.clip->FrameCount()),
                  "Shiritori overlap lost a sample or restarted a voice");
            active+=unsigned(q.playing);
        }
        return active;
    };
    for(std::size_t i=0;i<run.size();++i) {
        const auto& [tick,cue]=run[i];
        check(tick==ticks[i],"Shiritori replay lost the fast reply or the pass");
        const auto us=(tick-36)*1001000000ull/30000;
        inspect(us);
        const auto slot=slots[i];
        check(slot<=effects.menu_.size() && (slot==effects.menu_.size() || !effects.menu_[slot]->IsPlaying()),
              "Expected an available Shiritori voice");
        check(effects.Play(cue) && effects.Error().empty() && slot<effects.menu_.size(),
              "Shiritori overlap failed to queue an effect");
        auto& v=voices[slot];
        v.clip=effects.menu_[slot]->InspectNullQueue().value().clip;
        v.start=us;
        ++v.generation;
        check(v.clip && v.clip->channels==2,"Missing Shiritori stereo PCM");
        if(cue.group==1) {
            // Setting 3 of the independent room_cap_audio_reference.py vectors
            // used by CheckPortCues. Include the word on the loss update.
            const bool word=cue.sequence==1;
            const auto* expected=word ?
                "f0c351c8c08ef2ac294691aa0f5d174845a58acba82f39a782eb24da1d8fed18" :
                "63852fccdf505d47382d5aff13dcc8ed634ea74cca33a0576c94cb1e2eda927d";
            const auto& samples=v.clip->samples;
            check(v.clip->sample_rate==44100 && v.clip->FrameCount()==(word?76249u:33320u) &&
                  core::sha256_hex(reinterpret_cast<const std::uint8_t*>(samples.data()),samples.size()*2)==expected,
                  "Queued Shiritori word or count differs from the original ports");
        } else {
            const bool turn=cue.group==0;
            check(v.clip->sample_rate==(turn?20174u:22050u) && v.clip->FrameCount()==(turn?2772u:22372u),
                  "Unexpected overlapping turn or loss buffer");
        }
        inspect(us);
    }
    check(inspect(clock.Microseconds())==4 &&
          effects.menu_[0]->InspectNullQueue().value().cursor_frame==2692 &&
          voices[2].clip->samples==voices[3].clip->samples,"Missing turn tail or doubled elimination");
    // Turn, both actor cues together, then the longer word timeline.
    for(unsigned slot:{0u,2u,1u}) {
        const auto& v=voices[slot];
        const auto hz=v.clip->sample_rate;
        const auto stop=v.start+(v.clip->FrameCount()*1000000+hz-1)/hz;
        check(inspect(stop-1)==(slot==0?4u:slot==2?3u:1u) &&
              inspect(stop)==(slot==0?3u:slot==2?1u:0u),"Wrong Shiritori overlap release");
    }
}
