// Inside RoomAudioFrameTests. Replay one captured CComCap batch at each SE
// setting. A room loss includes the preceding GAME70 word sound. The isolated
// two-request component check has no word. The null clock keeps the calls
// simultaneous and does not advance between queue inspections.
static void Shiritori(const std::filesystem::path& directory,const std::vector<RoomSound>& batch,unsigned actor) {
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
        const auto& dry=effects.room_notes_.at({bank,group,sequence}).value();
        check(dry.rate==rate && dry.level==level && dry.samples.size()==frames,
              "CComCap key differs from the original dry note");
        const int volume=int((level*gains[setting]/128)*2896/4096);
        for (auto i=first;i<batch.size();++i) {
            const auto state=effects.menu_[i]->InspectNullQueue().value();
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
        for (auto us:{end-1,end}) {
            check(clock.SetMicroseconds(start+us),"CComCap clock reversed");
            for (auto i=first;i<batch.size();++i) {
                const auto state=effects.menu_[i]->InspectNullQueue().value();
                check(state.playing==(us<end) && state.cursor_frame==(us<end ? frames-1 : frames),
                      "CComCap one-shot stopped on the wrong sample");
            }
        }
        // Both GAME70 port timelines are bounded at two seconds.
        check(clock.SetMicroseconds(start+2000001),"CComCap could not retire the previous batch");
    }
}
