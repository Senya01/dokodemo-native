// Continue Natural on its live queues. These are the same profile controls as
// VerifyStartupRoom, followed by a visit to the gift's action menu.
void RoomAudioFrameTests::Arrival(BootToDisplay& boot, TitleBgm& music, TitleEffects& effects,
                                  const TitleEffects& reference, audio::ScopedNullClock& clock,
                                  unsigned display, unsigned release, RotationCase rotation) {
    auto calendar = boot.Calendar();
    calendar[1] = calendar[2] = 0;
    calendar[3] = 12;
    boot.SetUpdateCalendar(calendar);
    const auto& title = boot.Title();

    // Independent loop extents from the music bank references, in PCM frames.
    constexpr audio::SampleLoop dayori{19733, 1713431};
    constexpr audio::SampleLoop noon[]{
        {778, 1372984}, {21677, 1304239}, {1647, 1513704}, {2210, 1295383}, {711, 1274440}
    };
    const U64 recovered = Frames(Time(621) - Time(585), 44100) + Frames(Time(release) - Time(621), 44100);
    int day = -1;
    unsigned fade = 0, music_since = release, due = 0, starts = 0, preloads = 0;
    U64 generation = 5;

    // Predict slot reuse from dry note lengths. A second request in one update
    // must not replace the first, even when both use old title slots.
    struct Slot { U64 generation, since, until; };
    std::vector<Slot> slots;
    for (unsigned seq : {4u, 0u}) {
        const auto& note = reference.room_notes_.at({5, 0, seq}).value();
        slots.push_back({1, Time(512), Time(512) + Due(note.samples.size(), note.rate)});
    }
    unsigned editor = 0, room_voices = 0, silent_keys = 0, invite = 0, confirms = 0;
    std::vector<unsigned> bag_cues;
    unsigned contact_press = 0, contact_at = 0, contact_confirms = 0, contact_gain = 0;
    const auto arrival_music = [&](bool entering, bool was_bag, U64 now) {
        const bool room = title.title_complete();
        const bool first = entering && room;
        const bool bag = boot.RoomBag().visible;
        check(!title.duck_bgm() && !boot.SceneMusicFade() &&
              boot.Options().values == std::array<int,3>{2,3,3}, "Unexpected room mix settings");
        if (title.bgm_fade_requested()) {
            check(!fade && !room && title.panel() == 4, "Unexpected guide fade");
            auto position = recovered + Frames(now - Time(release), 44100);
            while (position >= guide_end) position -= guide_end - guide_begin;
            Music(music, 1, position, 105, 0);
            fade = music_since = display;
            ++generation;
        }
        if (first) {
            day = boot.PreloadMusic();
            check(fade && display == fade + 36 && day >= 9 && day <= 13, "Missing midday room preload");
        }
        const int preload = first ? day : bag != was_bag ? (bag ? 2 : day) : -1;
        check(boot.PreloadMusic() == preload, "Unexpected room or inventory preload");
        if (preload >= 0) {
            check(preloads == starts && music.PreparedClip(preload), "Missing or overlapping music preparation");
            ++preloads;
            // The first room already advanced its wipe on its load frame.
            // Later changes only install the new view on that frame.
            due = display + (first ? 35 : 36);
        }
        const int bank = display == due ? (bag ? 2 : day) : -1;
        check(boot.RequestedMusic() == bank, "Music did not follow the room wipe");
        if (bank >= 0) {
            check(starts < 3 && bank == (starts == 1 ? 2 : day), "Wrong room music order");
            Music(music, bank, 0, 105, 105, bank == 2 ? dayori : noon[day - 9]);
            music_since = display;
            ++generation;
            ++starts;
        }
        Cursor(music.player_, generation, now - Time(music_since));
    };
    bool diary_trace = false;
    const auto frame = [&](unsigned buttons = 0, std::initializer_list<unsigned> expected = {}) {
        const bool entering = !title.title_complete();
        const bool was_bag = boot.RoomBag().visible;
        const U64 now = Time(++display);
        check(clock.SetMicroseconds(now), "Arrival clock reversed");
        Step(boot, music, effects, buttons);
        const bool room = title.title_complete();
        const bool bag = boot.RoomBag().visible;
        if (!diary_trace) arrival_music(entering, was_bag, now);
        else check(room && !bag && !boot.SceneMusicFade() && boot.Options().values[1] == 3,
                   "Left the expired diary route or changed the SE setting");
        Cursor(effects.character_, 1, now - Time(621));

        const auto submitted = [&](const RoomSound& cue) {
            const auto& note = reference.room_notes_.at({cue.bank, cue.group, cue.sequence});
            if (!note) {
                check(cue.scaled, "Missing menu note");
                ++silent_keys;
                return 0u;
            }
            std::size_t index = 0;
            while (index < slots.size() && slots[index].until > now) ++index;
            if (index == slots.size()) slots.push_back({});
            auto& slot = slots[index];
            ++slot.generation;
            slot.since = now;
            slot.until = now + Due(note->samples.size(), note->rate);
            check(index < effects.menu_.size(), "Missing submitted one-shot");
            const auto queue = Inspect(*effects.menu_[index]);
            check(queue.generation == slot.generation && queue.playing && !queue.loop &&
                  !queue.device_unavailable, "Wrong one-shot generation or route");
            const unsigned gain = cue.scaled ? std::min(128u, 3u * (cue.volume >> 2)) : 70u;
            TitleEffectTests::CheckPcm(*note, {queue.clip, false}, gain);
            if (diary_trace)
                check(std::any_of(queue.clip->samples.begin(), queue.clip->samples.end(),
                                  [](auto sample) { return sample != 0; }), "Silent diary PCM");
            if (room) ++room_voices;
            else ++editor;
            return gain;
        };
        const unsigned mask = boot.RequestedEffects();
        check(!(mask & ~0xff0u) && (!room || !mask), "Unexpected profile effect");
        for (unsigned seq = 4; seq <= 11; ++seq)
            if (mask & (1u << seq)) submitted({5, 0, seq, 128, false});
        const auto& cues = boot.RoomEffects();
        check(room || cues.empty(), "Room effect leaked into the profile");
        if (diary_trace || bag || was_bag) {
            const auto expect = [&](std::initializer_list<unsigned> sequences) {
                check(cues.size() == sequences.size(), "Missing or extra inventory or diary effect");
                unsigned i = 0;
                for (auto seq : sequences) {
                    const auto& cue = cues[i++];
                    check(cue.bank == 5 && !cue.group && cue.sequence == seq && !cue.scaled && cue.volume == 128,
                          "Wrong inventory or diary effect order or gain law");
                    if (!diary_trace) bag_cues.push_back(cue.sequence);
                }
            };
            if (!diary_trace && !was_bag) expect({12});
            else expect(expected);
        }
        for (const auto& cue : cues) {
            const auto gain = submitted(cue);
            if (contact_press && cue.bank == 5 && !cue.group && cue.sequence == 4) {
                check(cue.scaled && cue.volume == 128 && gain == 96 && display == contact_press + 1,
                      "Wrong ordinary Circle confirmation timing or gain");
                ++contact_confirms;
                contact_at = display;
                contact_gain = gain;
            } else if (cue.scaled && cue.bank == 5 && !cue.group && cue.sequence == 4) {
                check(invite && display == invite + 1 && cue.volume == 128, "Unexpected invitation confirmation");
                ++confirms;
            }
        }
        check(effects.menu_.size() == slots.size(), "Unexpected one-shot allocation");
        for (std::size_t i = 0; i < slots.size(); ++i)
            Cursor(*effects.menu_[i], slots[i].generation, now - slots[i].since);
    };

    const auto rest = [&](unsigned n) { while (n--) frame(); };
    const auto tap = [&](unsigned buttons, std::initializer_list<unsigned> sounds = {}) {
        frame(buttons, sounds);
        frame();
    };
    const auto await = [&](auto ready, const char* message) {
        for (unsigned i = 0; i < 750 && !ready(); ++i) frame();
        check(ready(), message);
    };
    const auto finish_name = [&](unsigned settle = 12) { rest(settle); tap(0x8000); tap(circle); rest(12); };
    const auto typed = [&](unsigned expected) {
        frame();
        check(boot.RequestedEffects() == expected, "Wrong typed profile cue");
        frame();
        check(!boot.RequestedEffects(), "Typed profile cue repeated");
    };
    await([&] { return title.panel() == 3 && title.interactive(); }, "Nickname panel did not open");
    finish_name();
    await([&] { return title.panel() == 4 && title.interactive() && title.profile_present_mask() == 1; },
          "Profile panel did not open");
    rest(12);
    // Spend eight of the usual twelve idle updates checking typed input.
    check(!boot.BackspaceNickname(), "Empty player name accepted Backspace");
    typed((1u << 7) | (1u << 9));
    check(boot.CommitNickname("AKI") && boot.CommitNickname("\x83\x69"), "Missing fourth CP932 glyph");
    typed(1u << 4);
    check(!boot.CommitNickname("X"), "Accepted a fifth glyph");
    typed(1u << 9);
    check(boot.BackspaceNickname(), "Cannot erase fourth glyph");
    typed(1u << 7);
    finish_name(4);
    await([&] { return title.gender_list_visible(); }, "Missing gender list");
    rest(12); tap(circle); rest(34);
    for (unsigned i = 0; i < 3; ++i) { tap(circle); rest(24); }
    await([&] { return title.blood_list_visible(); }, "Missing blood group list");
    rest(12); tap(circle); rest(26);
    check(boot.CommitNickname("123") && !boot.CommitNickname("A") &&
          !boot.CommitNickname("12345678901"), "Wrong phone shortcut limits");
    typed((1u << 4) | (1u << 9));
    finish_name(10);
    await([&] { return title.profile_present_mask() == 127; }, "Incomplete profile");
    rest(24); tap(circle);
    await([&] { return title.title_complete(); }, "Profile did not reach the room");
    check(!title.replacing_slot() && !title.selected_actor() && editor, "Expected a new Toro profile");

    bool visited = false;
    const unsigned deadline = display + 6500;
    while (display < deadline) {
        const auto conversation = boot.RoomConversation();
        const auto bag = boot.RoomBag();
        if (!invite && conversation.invitation_ready) {
            invite = display + 1;
            tap(circle);
        } else if (invite && conversation.option_count) {
            tap(circle);
        } else if (!visited && bag.list_ready) {
            check(starts == 2 && bag.count == 1 && bag.slot == 0 && bag.id >= 0, "Missing first gift");
            tap(circle, {10, 4});
            await([&] { return boot.RoomBag().actions_ready; }, "Missing gift actions");
            if (rotation == RotationCase::none) {
                // In SELECT, Down and Circle can post three notes together.
                const auto choose = [&](unsigned row) {
                    for (unsigned i = 1; i < row; ++i) tap(0x40, {6});
                    tap(0x40 | circle, {6, 4, 11});
                    check(boot.RoomBag().action_cursor == row, "Wrong selected gift command");
                };
                const auto mark = [&](unsigned row, int category) {
                    choose(row);
                    await([&] { return boot.RoomBag().list_ready; }, "Gift mark did not settle");
                    const auto item = boot.RoomBag();
                    check(item.id == bag.id && item.slot == bag.slot && item.category == category,
                          "Wrong gift state after marking or storing");
                    tap(circle, {10, 4});
                    await([&] { return boot.RoomBag().actions_ready; }, "Cannot reopen gift actions");
                };
                mark(2, 2); // event 15
                mark(1, 1); // event 14
                choose(3);
                rest(9); // tap already consumed one of ten SELECT close updates
                frame(0, {10}); // TRC prepare
                rest(10);
                check(boot.RoomBag().discard_choice == 0, "Discard did not open on Yes");
                tap(0x4000); // Cross is disabled
                tap(0x20 | circle, {6}); // TRC consumes Right before Circle
                check(boot.RoomBag().discard_choice == 1, "Discard did not move to No");
                tap(circle, {4, 11});
                rest(8);
                frame(0, {10}); // No reopens SELECT on TRC close update ten
                await([&] { return boot.RoomBag().actions_ready; }, "Missing declined gift menu");
                const auto kept = boot.RoomBag();
                check(kept.action_cursor == 3 && kept.count == 1 && kept.id == bag.id &&
                      kept.slot == bag.slot && kept.category == 1, "Discard No lost the stored gift");
                tap(0x40, {6});
            } else tap(0x10, {6}); // preserve rotation deadlines
            check(boot.RoomBag().action_cursor == 4, "Missing return action");
            tap(circle, {4, 11});
            await([&] { return boot.RoomBag().list_ready; }, "Missing gift after returning");
            tap(0x4000, {5, 12});
            visited = true;
        } else frame();
        const auto activity = boot.RoomActivity();
        if (activity.serial == 1 && activity.pause_ticks) {
            check(visited && !boot.RoomBag().visible && !boot.RoomConversation().running &&
                  activity.actor_wait_released && starts == 3 && preloads == 3 && generation == 9 &&
                  confirms == 1 && bag_cues.size() == (rotation == RotationCase::none ? 29u : 8u) &&
                  music.Playing(), "Incomplete room audio return");
            if (rotation == RotationCase::expiry) {
                // Same seed as the busy deadline. Toro's ASC 344 releases
                // the caller but clip 110 keeps looping (24 updates + seek).
                check(activity.started_command == 344 && day == 10, "Missing expiry motion");
                frame();
                frame(0x20);
                check(boot.RoomTeaching().menu_open, "Cannot hold the room for expiry");
                // Simulate resuming with this menu open after fourteen days.
                // The controller postpones music and the menu holds day registration.
                calendar[6] = 2027; calendar[5] = 1; calendar[4] = 11;
                boot.SetUpdateCalendar(calendar);
                await([&] { return !boot.RoomActivity().remaining_ticks; }, "No pending calendar turn");
                const auto pulse = [&] {
                    const auto& cues = boot.RoomEffects();
                    return cues.size() == 1 && cues[0].bank == 0 && cues[0].group == 4 &&
                           cues[0].sequence == 4 && cues[0].volume == 5 && cues[0].scaled;
                };
                await(pulse, "Missing Toro motion cue before departure");
                // Cross starts a ten-update close. The next pulse must land
                // on the final menu update, immediately before RegisterDay.
                rest(14);
                frame(0x4000);
                rest(9);
                const auto before = room_voices;
                frame();
                check(!boot.RoomTeaching().menu_open && pulse() && room_voices == before + 1,
                      "Lost final live Toro cue");
                const auto last = room_voices;
                frame();
                const auto& events = boot.DepartureEvents();
                check(std::any_of(events.begin(), events.end(), [](const auto& event) {
                    return std::string_view(event.name) == "departed-room";
                }), "Expired stay did not enter the empty room");
                for (unsigned i = 0; i <= 30; ++i) {
                    if (i) frame();
                    check(boot.RoomEffects().empty() && room_voices == last && music.playing_bank_ == day,
                          "Departed actor replayed a cue or interrupted music");
                }
                frame(0x20);
                const auto& menu = boot.RoomEffects();
                check(boot.RoomTeaching().menu_open && menu.size() == 1 && menu[0].bank == 5 &&
                      menu[0].group == 0 && menu[0].sequence == 13 && !menu[0].scaled &&
                      menu[0].volume == 128 && room_voices == last + 1,
                      "Restricted menu lost its own opening cue");
                std::cout << "Expiry audio actor 0/4/4 repeats 0 menu 5/0/13 music " << day << '\n';

                // Stay on the live clock. The restricted notebook has both
                // Toro's day-one page and the entry just staged on expiry.
                diary_trace = true;
                rest(12);
                tap(0x40, {6});
                tap(circle, {4});
                rest(24);
                tap(0x40, {6});
                tap(0x40, {6});
                check(boot.Notebook().menu_column == 2, "Missing restricted diary choice");
                frame(circle, {4,14});
                const auto before_diary = room_voices;
                // Ten menu updates, then a 36-update cover whose first
                // decrement shares the dispatch frame with the menu result.
                rest(44);
                frame(0, {12});
                check(boot.Notebook().visible && boot.Notebook().resource == 12 &&
                      !boot.Notebook().list_ready, "Diary opening sound missed the view change");
                rest(37);
                const auto page = [&](int row, int photo) {
                    const auto state = boot.Notebook();
                    check(state.visible && state.list_ready && state.detail && state.count == 2 &&
                          state.selection == row && state.row == row && state.archive_photo == photo,
                          "Wrong dated diary page for the expected sound");
                };
                page(1, 9);
                check(music.playing_bank_ == 2 && music.Playing(), "Missing diary music");
                const auto song = Inspect(music.player_);
                unsigned silent_edges = 0;
                const auto reject = [&](unsigned key, int row, int photo) {
                    const auto voices = room_voices;
                    tap(key);
                    page(row, photo);
                    check(room_voices == voices, "Rejected page turn started a voice");
                    ++silent_edges;
                };
                reject(0x20, 1, 9); // Right past the final page.
                const auto turned = display + 1;
                frame(0x80, {6,12});
                check(!boot.Notebook().list_ready && !boot.Notebook().selection,
                      "Left did not start a diary turn");
                rest(34);
                frame(0, {12});
                const auto delay = display - turned;
                rest(37);
                page(0, 12);
                reject(0x80, 0, 12); // Left past the first page.
                const auto continued = Inspect(music.player_);
                check(continued.generation == song.generation && continued.playing &&
                      continued.elapsed_frames > song.elapsed_frames, "Page turn restarted or stopped the music");
                frame(0x4000, {5,12});
                rest(35);
                check(!boot.Notebook().visible, "Diary did not return to the empty room");
                rest(36);
                check(room_voices == before_diary + 6 && music.Playing() && music.playing_bank_ == day,
                      "Wrong diary voice count or missing room music");
                std::cout << "Diary audio photos 9 12 open 12 turn 6 12 cover 12 delay " << delay
                          << " close 5 12 silent_edges " << silent_edges << " voices " << room_voices - before_diary << '\n';
                return;
            }
            const auto prefix=rotation==RotationCase::invitation?"Invitation ":"";
            std::cout << prefix << "Audio arrival banks " << day << " 2 " << day << " starts " << starts
                      << " music_queues " << generation << " editor_voices " << editor
                      << " room_voices " << room_voices << " silent_keys " << silent_keys << '\n'
                      << prefix << "Audio gift confirm_gain 96 menu_gain 70 cues";
            for (const auto seq : bag_cues) std::cout << ' ' << seq;
            std::cout << " first_activity 1\n";

            if (rotation!=RotationCase::none)
                return Rotation(boot, music, effects, clock, display, day, music_since, rotation, reference);

            // 23C6C posts (0,0) at the end of the press update. On the next
            // update 8DA44 calls 8D4CC(2,0), whose 8D507 cue uses GAME73.
            frame();
            check(!boot.RoomConversation().serial, "Unexpected contact before pressing Circle");
            contact_press = display + 1;
            frame(circle);
            check(!boot.RoomConversation().serial && !contact_confirms,
                  "Ordinary Circle was consumed on the posting update");
            frame(circle);
            const auto contact = boot.RoomConversation();
            check(contact.serial == 1 && contact.running && !contact.argument && !contact.boundary_pc &&
                  boot.RoomActivity().serial == activity.serial, "Circle did not start an ordinary contact");
            check(contact_confirms == 1, "Expected one ordinary Circle confirmation on admission");
            frame(circle);
            frame();
            check(boot.RoomConversation().serial == contact.serial && contact_confirms == 1 &&
                  confirms == 1 && generation == 9 && music.Playing(),
                  "Holding or releasing Circle repeated the contact or changed the room music");
            std::cout << "Contact Circle serial " << contact.serial << " delay " << contact_at - contact_press
                      << " confirms " << contact_confirms << " gain " << contact_gain
                      << " music_queues " << generation << '\n';
            return;
        }
    }
    throw std::runtime_error("Timed out waiting for the first room activity after the gift");
}
