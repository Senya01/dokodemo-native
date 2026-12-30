# Windows port progress

The [coverage map](native-coverage.html) shows the current counts for each implementation level. The exact opening comparison covers the 319 RGB frames of the opening under the recorded reference inputs. Basic coverage means a working native implementation exercised along a representative path. The inventory can be rendered from the Windows source directory with `python -B tools/render_native_coverage.py build/native-coverage.html`. [Coverage inventory](native-coverage.json)

| Area | Verified scope |
| --- | --- |
| Core play | Native startup, character selection, room activities, ordinary contacts, language lessons, inventory, notebooks, options and diary |
| Character stories | All five introductions, ordinary and extended endings from controlled branches, and re-adoption with preserved vocabulary |
| Persistence | Protected Windows save and resume, natural day-one to day-two transition and another cold load. The original game also loaded a Windows-created first-day slot in an isolated test |
| Travel | All 15 destinations in Toro's ordinary menu reached the destination and returned. The component renderer covers 54 destination variants and three rooftop variants |
| Alternate outings | Robo, Usagi, Inu and Kaeru use their own destination lists, learned-word conditions and period masks |
| Local meetings | Independent Windows processes exercised discovery, visit cancellation, card and gift exchange, and shiritori on loopback |
| Platform | Native rendering and audio, keyboard input, XInput mapping and recovery, and software suspend and resume checks |

## Acceptance and code map

The [interactive map](native-coverage.html) opens offline. Download the HTML and open it locally. Select a feature to see its implementation files and related requirements. Select a requirement to see its pass condition and the tests that support it. Each test links to its registration in the tested CMake source. The build identifier, test timing, selected counters and output digest come from a single [Release run](native-run.json). The **Open checks only** filter shows gaps and failures.

The three measures answer different questions.

| Measure | What counts |
| --- | --- |
| Native implementation | The [feature list](native-coverage.json) records a reviewed native path. Basic includes partial implementations. Exact applies only to the named comparison. |
| Windows requirements | The [plan](native-acceptance.json) defines the expected behavior, direct CTest names and prerequisites. A requirement passes only when its own tests and the entire chain of prerequisites pass on one build. The map links in both directions. An open requirement needs more coverage even when every executable test passes. |
| Source inventory | CMake supplies the translation units. KSC cells show the original active slots plus observed default slots. GAME cells cover 66 distinct selectors from 743 call sites across all five complete companion scripts. Each command counts once. A direct branch supplies a static link. A tested controller can establish a link when the room dispatcher delegates that work. |

The **Code links** badge counts 145 KSC opcode slots, 42 built-ins and
66 GAME IDs. The source-file panels show which translation units CMake
includes. They do not add to the command total.

- Green marks a reviewed [GAME controller](native-owners.json) with a
  source expression in one compiled function and a positive observation
  from its specified test program. It also requires a current run, a
  passing build-target check and a complete five-script index.
- Amber identifies a direct comparison or dispatch case found in code.
  This includes the explicit default handlers. Some alignment bytes are
  decoded as slots even though ordinary play need not dispatch them.
- Gray means that neither kind of link is established. The controller
  record describes the measured client, which can run outside the script
  dispatcher. Select its tile to inspect the scope, source line and test.

An ID with both kinds of link counts once. A green controller covers the
specified behavior and inputs. It does not certify every call site,
outcome, hardware device or timing sequence.

The score covers the requirements listed on the map. The remaining checks concern the Windows desktop, a physical XInput controller, sound events and mixing, alternate script branches, two Windows hosts and the inventory of reachable routes. The tests cover specific inputs and reference frames. Some rendering details and vocabulary combinations can still differ during play.

The matrix groups tests by companion. One test can support several requirements and counts once in the total. Before accepting a run, the reader compares all three game targets with the CMake source lists and Visual Studio project entries. A file link identifies the implementation or supporting code. Line and branch coverage require separate measurements.

### Reproduce the report

Run from `windows` with Python 3.10 or later. These two checks only read the source, report and test metadata. They need no game data.

```powershell
python -B tools/test_native_verification.py
python -B tools/render_native_coverage.py --published --check
```

Generate a standalone copy with `python -B tools/render_native_coverage.py build/map.html`. Pass `--boot private/BOOT.BIN` to compare against your local executable and display original target addresses. Public files use the saved dispatch inventory.

The report compares a normalized SHA-256 digest of code, packaging scripts and test inputs with the recorded source. It checks the feature links, conditions and test list separately. An edited source or plan changes measured cells to **Recheck** on regeneration. A missing, altered or partial record cannot silently contribute passing results. The committed HTML and badges are static until regenerated. To compare private inputs and binaries too, use `--local-build build` on the machine that produced the Release. An offline reader cannot inspect changes to someone else's media. A log digest supports comparison with a retained private copy. It provides no independent attestation.

### Record a fresh Release

Use a clean checkout of the revision under test. Follow the [Windows build instructions](../README.md) with Visual Studio 2022 x64. Keep the application and all private inputs in separate locations. Supply a package with assets and decoder only, generated headers, isolated effect inputs and four disposable copies of local six-file slot directories. Leave player installations untouched.

| CMake setting | Local input |
| --- | --- |
| `DOKODEMO_USER_TABLES_DIR` | Generated header directory |
| `DOKODEMO_GAME_TEST_MEDIA_DIR` | Prepared game media and decoder without a savedata directory |
| `DOKODEMO_GAME_EFFECT_TEST_DIR` | Output of `python -B tools/package_game_media.py --effect-fixture --output private/effects` |
| `DOKODEMO_GAME_RECOVERY_TEST_SLOT` | Valid protected slot |
| `DOKODEMO_GAME_MEETING_TEST_SLOT` | Toro slot without friend cards |
| `DOKODEMO_GAME_DEPARTED_TEST_SLOT` | Completed Toro stay for adoption |
| `DOKODEMO_GAME_OUTING_TEST_SLOT` | Toro slot with a learned word in row 163 |

Use `-DDOKODEMO_...` on the CMake command line. The first D is CMake's option. Build all targets in Release before starting. The recorder compares the registered tests, programs, script inputs and local media before and after the run. Use a fresh private directory for each run. The normal player executable and device tests are outside this suite.

```powershell
$env:DOKODEMO_TEST_AUDIO = 'null'
$revision = git rev-parse HEAD
$run = (New-Item -ItemType Directory -Path "private/run-$([guid]::NewGuid())").FullName
python -B tools/record_native_run.py begin build $revision "$run/before.json" "$run/release.xml"
if ($LASTEXITCODE) { throw 'Preflight failed' }
ctest --test-dir build -C Release --verbose --no-tests=error --output-junit "$run/release.xml" |
    Set-Content -Encoding UTF8 "$run/release.log"
$ctestExit = $LASTEXITCODE
python -B tools/record_native_run.py finish "$run/before.json" "$run/native-run.json"
if ($LASTEXITCODE -or $ctestExit) { throw 'Review the private logs before publishing' }
Copy-Item -LiteralPath "$run/native-run.json" -Destination docs/native-run.json
python -B tools/render_native_coverage.py --published
python -B tools/render_native_coverage.py --published --check --local-build build
```

Keep the preflight receipt, JUnit XML and verbose log private. Only the summary, map, badges and README belong in the repository. The retired [historical snapshot](https://github.com/Senya01/dokodemo-native/blob/0fe8b4a77b51548542eda5fd8337fd5ae54116cc/windows/docs/native-acceptance.json) mixed an older baseline with supplemental checks. Current results use no historical pass flags.

## Immediate return after the extension

In GAME75 mode 1 the day 14 roll now leads back to the same companion on the same day. The last successful write supplies the in-memory restart. The player does not have to open the title menu or cold boot to rejoin the room. The scene keeps the current clock, the RNG and the external services. It restores the day and diary state, selects room music again, and waits for real control. Mode 0 goes to the title. Mode 2 opens the illustrated ending.

The ending checks for all five companions exercise an ordinary and an extended branch from the same penultimate save. The extension sets its prerequisite flags in a private fixture. Checks require a music restart, control of the home menu, a second autonomous activity, no repeated daily reset and unchanged slot bytes on live return. After the live event the player saves through System. The new slot must preserve the staged diary and resume without repeating the event. An independent copy made before the conversation must still run it, save and resume without replay. The live branch supplies the slot used to continue toward day 24.

## Extended ending illustration

Only GAME75 mode 2 opens ENDCG after the staff roll. The media builder reads both name tables from BOOT and indexes the five existing GIM files in DATA.BP. The 184-byte index includes the original member digests. The game checks the active member before replacing the farewell slot. The opening and closing radial transitions request the two menu cues in sequence. Circle must have a fresh edge after the opening completes.

Run `ctest -C Release -R 'game-(end-card|.*-ending)$' --output-on-failure`. The independent screen test checks three complete 480 x 272 views per companion, the hold on the final opening tick, the closing frame and the buffer boundaries. The room tests cover extended day 24 endings for all five companions. They hold Circle through the reveal, release, try Cross, compare the live picture to the corresponding original and press Circle again before returning to the title.

## Staff roll after GAME75

The room now checks the packaged staff data before writing the farewell slot. After the script acknowledges the save, the scroll requests bank 4 once, advances for 6,690 updates, holds its last line from update 6,597 and closes over 36 more updates. The media builder reads all 166 rows from the supplied image. The 133 strings and 33 spacing records stay local. The Windows renderer fits long role labels to the left column. The original lighting layer and per-pixel equivalence have not been verified.

Run `ctest -C Release -R 'game-(staff-roll|music-banks|.*-ending|seam-calendar)$' --output-on-failure` in the headless test build. The independent roll checks both edges throughout the scroll, seven sampled screens, the visible row index, the closing frame and the untouched depth buffer. Each story path checks its own save, music request and six visible text frames before the handoff. The ordinary ending is covered for all five companions. The extended routes use controlled slots for all five companions. Playback tests decode the finite ending track into the null device. The extended epilogue and the immediate room return have separate checks.

## A full vocabulary

The Full column exercises 439 accepted lessons and one cancellation for each companion. Each script receives a controlled room clock, distinct spellings and readings, and answers in the lesson menu. The tests check all 437 initially empty word rows, six round trips of the dictionary and question tables, and the original field types. A lookup changes last use without changing registration. On a tie the earlier eligible row is replaced.

When the table is full, the script reserves a row before opening the keyboard. Cancelling clears that reservation. The next lesson reuses the vacancy. These tests use private in-memory tables and leave player saves untouched.

## Music programs

The packer checks the name of each music bank against the 25 pointers at BOOT 0xEA388. The music test compares decoded stereo PCM with independent reference hashes for all 51,610,909 sample frames. The first 18 packaged tracks keep their contents. The seven additions cover farewell, ending, communication and the last alternate in each time group.

Run `ctest -C Release -R '^game-music-banks$' --output-on-failure` in the test build. The null queue receives each track. Five volume settings cover unmodified gain, a lowered level during speech, recovery and both fade levels. The test checks the loop offset, a boundary 113 frames before the end and every rendered sample. It also checks suspension across voice replacement, an explicitly resumed final 50 ms of the ending and a request at its end. These direct requests do not show that every scene has issued the cue during play.

## Prediction history after a restart

The five reading tests use the same keyboard route. A free lesson selects the tenth of 24 spellings. A second process edits the notebook reading during a conversation and saves again. A third process gets only the six files from the second save. It reopens the lesson keyboard, enters the original syllable, selects the first of 23 predictions, cancels and verifies the corrected notebook entry again.

The test compares every spelling in both lists against the original lookup in order. The selected spelling moves from tenth to first. This checks a persisted conversion independently of the edited reading. The long-history tests cover bank limits separately. The grammar matrix exercises the source classes and endings. It does not enumerate every possible sentence or sequence of lessons.

## Punctuation and grammatical endings

`game-word-punctuation` adds the six punctuation keys represented by nine entries in the suffix bank. It checks each mark alone, ordered pairs of marks, marks before every hiragana key, and marks following 165 distinct readings. The 1,518 lists match all 6,092 ordered results of the original lookup, including reading and both grammatical classes. Some marks are dictionary inputs only. The test does not assume that the onscreen keyboard offers every one of them.

Together the grammar tests account for 199 incoming and 199 outgoing suffix classes and 526 distinct pairs. A class can have several readings. The tests exercise every dictionary ending as input, including ones whose attachment the connection matrix rejects.

## Grammar connections

`game-word-connections` builds shortest readings for each reachable class in the player's dictionary, then appends each phonetic ending and a shortest legal completion where possible. It also tries the endings in isolation and after an incompatible stem. A rejected connection can leave other valid readings. Several analyses can share the same spelling.

The test covers 627 suffix entries, 523 distinct suffix class pairs and 6,326 compatible boundaries. Of these 523 pairs, 506 have a complete attached reading within the eight-key limit. Twelve start at the initial class only, four have no incoming connection, and one needs more than eight keys. The 11,725 complete inputs, 11,662 prefixes and 410 negative examples overlap. With the isolated endings the test checks 13,399 distinct inputs and 80,244 results against the original converter. It describes the grammar of an empty session. It cannot cover every possible sequence of player choices.

## Multi-kana conversion

`game-word-long-stems` derives 29,177 distinct readings of three to eight characters from the three word banks. It compares all 108,357 candidates in order with the original 98B8C lookup in an empty session. The digest includes the input key, list length, reading, spelling and both grammatical classes. Only the digest and a reader for the player's own dictionary ship with the test.

The first analysis ranks paths with two phrases of lookahead, retaining the best spelling for a boundary and outgoing class. The next pass tries the winning head with a literal ending. Full enumeration keeps 48 pending grammatical endings and respects the 100-result ceiling. Compound words and words absent from those banks can still follow other paths. Selections made earlier in a session are checked separately.

## Every one-key and two-key reading

`game-word-phonetic-input` compares the original converter's complete ordered output with the native result for all 81 hiragana keys, their 6,561 ordered pairs and 81 readings ending in the prolonged sound mark. These 6,723 cold queries yield 34,640 candidates. The comparison includes the two grammatical classes and the original 100-result limit. The keyboard test moves to the hundredth candidate, accepts it, saves and reloads the history, then selects the same word at the head of the new list.

Together, the phonetic, mixed input and alphabet tests cover all 249 onscreen units and their 62,001 ordered pairs in an empty session. They use independent measurements of the original lookup function. Repeat selections and longer combinations have separate, bounded tests.

## Mixed input

`game-word-mixed-input` compares 27,135 ordered lists and 40,054 candidates with the original conversion routine, including written form, reading, both grammatical classes and order. The 81 hiragana keys follow each of the 168 other keys and precede 167. A trailing prolonged sound mark stays in the phonetic reading and is outside this count.

`game-word-long-history` enters a kana and a Latin letter on two keyboard pages, draws both results, cancels and then selects the first. After a save round trip the kana prefix retrieves the same spelling and reading. Longer mixed readings can still differ in segmentation and ranking.

## Alphabet, katakana and symbols

`game-word-keyboard-spans` compares the complete ordered lists from the native converter with digests recorded using the original lookup function. The test corpus has 39,937 queries and 52,393 candidates. Counts include repeated queries across groups.

* 170 keys and all 28,900 ordered pairs cover 146 projected letters, numbers and katakana plus 24 symbols. Two historical katakana keys belong to the converter but are absent from the onscreen groups.
* There are 1,020 repeated-key queries of lengths three to eight and seven mixed examples.
* There are 9,840 additional combinations of ordinary text, the prolonged sound mark and full-width punctuation. They exercise segment breaks, alternative spellings and the first segment's grammatical classes.

`game-word-long-history` presses the actual softkeys for AB. It checks the preview and selected glyphs, cancels and reopens the list, accepts the word, loads the saved history and predicts AB after typing just A. The check is local to the software keyboard and a utility buffer. Mixed hiragana analysis and arbitrary long histories require separate checks.

## Longer words and conversion history

The learning bank uses a five-byte header in each 32-byte first page and one byte in each continuation. The registration bank has 100 independent 85-byte records. The native history extension still uses two counts and length-prefixed fields. It accepts both the earlier one-page saves and records with up to 40 bytes per field. Eviction removes whole learned records until the new selection fits. Registration remains separate.

`game-word-long-history` checks six-, seven- and eight-kana inputs on the room keyboard, including cancel, select and reopening a saved query. A two-kana prefix now brings back the seven-kana prediction whose final character straddles two pages. Three software frames check preview, selection and acceptance. The test compares the 212 fully covered glyph pixels in each of the selected and committed words.

The shipped prediction bank contains 1,530 records with 1,414 distinct full readings. The test checks the first nine distinct prediction spellings where available, including both grammatical classes and longer words beginning with the query. This gives 2,055 candidate comparisons. An independent local check submitted the same 1,414 readings to the original lookup routine. The first 2,055 predicted rows agreed on both strings, order and classes. Later results from other dictionary sources can still differ.

A capacity test fills both banks, restores a 40,317-byte history through the native utility buffer, and checks retirement at the 27/28 and 58/59 byte boundaries. This uses a minimal actor graph in memory. The five companion tests exercise regular reading corrections through System saves independently. `game-prediction-ring` also checks an artificial three-page record that wraps from the last slot to the first, plus malformed lengths, indexes and overlaps.

## Scene layers

Run `game-scene-layers` on a Release build with the game media. It draws home and all 19 travel scenes through the software renderer. Six periods and seven seasonal lighting tracks give 840 samples. The companion varies across the samples.

Each frame is drawn over black, white and a patterned surface. The two endpoints separate empty pixels, opaque coverage and partial transmission, including objects at the far depth value of zero. The test checks the response to the patterned background within two levels per channel. A nearer depth buffer must block every covered pixel. The test also checks alpha, row padding, the other framebuffer and the order of the scene resources.

The render requirement combines this check with animation, overlap, shadow, actor and camera checks. It measures the supplied model and material combinations in software. It makes no claim of pixel identity for arbitrary poses, camera paths or graphics hardware.

## Animation curves

The room renderer now uses both tangents of each type 15 interval for position, opacity, light colour, intensity, ambient light and texture movement. It holds a component until the next key when the outgoing tangent specifies a step. Packed movements, rotations and procedural noise use separate paths.

`game-room-curves` checks the native sampler against an independent double-precision Hermite basis. The 72 bundles cover home, 54 travel backgrounds, three roof models and their auxiliaries, five effects and six actor banks. The checks include all 134,243 component values at keys and five interior samples per interval. They also compare 2,806 ambient samples with the actual scene lighting path. These numeric checks do not establish pixel identity with a handheld.

## Shared mesh edges

`game-mesh-overlap` draws a square as two independently submitted triangles. It varies the diagonal, vertex winding, submission order, texture alpha and render target. Two placements test pixel centres and half pixels. Four more clip each side of the screen. Every layer is compared against a rectangular fill, including the depth surface, the other buffer, retained alpha and row padding.

A translucent edge used to blend twice. Clipping also rounded the same intersection differently when the two faces traversed an edge in opposite directions. The rasterizer now assigns exact ties to top and left edges, and computes clipped vertices starting at the inside endpoint. This check covers 1,728 squares and 6,912 full comparisons.

## Destination signs

Rebuild your local media to get the SBD2 placement table, SGF1 index and single-character panel. The index covers 51 fonts in the existing DATA.BP. One directory maps 8,076 codes to slots. It records both block orders and supports 16?16 and 32?32 glyphs. The directory uses offsets relative to the installed archive.

All 57 registrations bind the scene markers to the current eight label cells. The renderer composes parent scale, marker orientation and the moving background. Modes 1 and 2 lay out up to eight glyphs on a horizontal or vertical panel. Modes 3 through 10 display one character each. Letter boards beyond the end of the string stay hidden.

`game-destination-signs` checks the number of placements at lengths zero through eight, a ninth-character cutoff, a reversed-block glyph, NIL, and rejection of an incomplete character. Across three camera positions per registration the two test strings must produce different RGB values. This component test uses controlled text. Counts describe authored attachments and aggregate visible differences, without claiming that every marker is visible from every camera.

In ordinary travel, each companion runs its own label procedures and chooses words from the current dictionary or from its fallback phrases. The 14 invitation visits and the Hours checks read the eight live slots before the scene takes control. The first must hold the current title. The other slots must have the expected number of expanded strings for that scene and no leftovers from earlier visits. Across 5,208 Hours trips there are 26,474 populated slots, counting the title. This count measures scene input. The separate sign test checks how text reaches the framebuffer.

The clearing and filling procedures execute in the same update as the destination request. Their random draws consume values in the ordinary event stream. On Kaeru's trip to scene 3 this changes the activity before conversation 23. The 30-contact test checks all ten visits away from home, the automatic return and the reload. A separate actor check walks the two segments around the same obstacle after commands 533 and 538, then repeats the approach with command 539 between the activity and the walk. Both walks must reach the original target in 89 moving updates.

## Shadows on trips

Each scene samples the current light and motions once per frame. The first draw and the shadowed draw use the same poses. Roof children keep their own material phases. Time advances after both passes.

`game-destination-shadows` places all five companions at the authored arrival point in all three variants of the 19 locations. The test samples one November night, one daylight hour and one sunset hour. All 285 frames require a live casting light, silhouette edges and a visible change within the stencil. The check compares depth, alpha and the other display page byte by byte, then draws the original lit state again before allowing time to advance. This is a controlled rendering check. The trip and notebook tests cover travel through the menus.

## Objects during outings

Rebuild your local media for the DSC2 destination records. Each destination now owns its motion pairs, loop settings and initial commands. When the character sends a scene command, the current object starts its selected track and stops the paired one. An outing leaves the home controls alone.

`game-destination-objects` compares the two states of each pair at a common animation time across 15 scene resources. All 42 selections must produce a visible change. In a separate check, five companions perform 29 supported sequences from approach to completion. The test checks the seat or position, 56 control events and their exact animation ticks. Those events include drinks, the crane and the spray. This covers the commands and the corresponding rendered states independently. It does not compare a full outing frame by frame.

## Home entry and the two chests

The room's initial control list selects 10 and 13 when the room loads and when the player returns. Each chest starts hidden. The six controls in table order show the large chest, open its lid, hide it, then repeat those operations for the small chest. Commands advance the lids independently. The packer checks both columns of the original motion table and the two initial commands on the supplied disc.

`game-room-chests` compares the initial and returning room against both authored hidden tracks. It tests all six commands, the five authored lid key times, both end poses and overlapping playback. These checks cover visibility and playback when the commands are delivered. They do not measure how often a story sends each command.

## Shadow volume pass

The renderer clips each side once and retains projected polygons only for the decrement pass within its node. Decrements outside earlier receiver spans cannot change a zero byte. The x64 path tests four depth values together and applies saturating byte updates. Short rows and trailing pixels follow the scalar path.

Run `game-room-shadows` for the analytic plate, clipped silhouette and invalid input checks. The sparse-depth test exercises all 16 four-pixel patterns across 257 overlapping silhouettes. It requires the exact stencil values, row spans, padding and an unchanged depth surface. `game-destination-shadows` also covers real actor silhouettes in all 57 scene variants.

## Repeated room backgrounds

The home pass can reuse a finished background when the model, camera, applied pose, lights and input colour and depth surfaces are identical. One entry belongs to the current room. Changes to any receiver invalidate the hit. Actors, shadows, gifts, wipes, clocks and game events continue to update every frame.

The home shadow test compares 18 complete 2 MiB surfaces with direct draws. It covers both display pages, unchanged views, colour and depth padding, a foreground receiver, camera motion, lighting changes and a later clock reading.

## Moving shadows at home

The room renderer reads the casting light from the scene and tests the adjacent faces of each animated mesh against it. The resulting edges project through the current camera. Two stencil passes per part account for visible geometry in the depth buffer. The second lighting pass omits the casting light for opaque receivers under the shadow. Gifts advance once after both passes.

Run `game-room-shadows` with the local game media. An orthographic plate checks all 14,542 expected pixels, two occlusions, the clipped right edge and invalid mesh records. Three poses per companion exercise the actual room light and actor meshes. Every changed channel must darken or stay constant. The test also checks alpha, depth, row padding and the other display page. This check covers the home rig. Translucent receivers and arbitrary-frame parity remain open.

## Room and menu effects

With the private game directory configured, build `title-transition-tests` in Release. Run `ctest --test-dir <build> -C Release -R '^game-effect-voices$' --output-on-failure`. The process requires the null sink before it can load a voice. It does not create a window.

The five character banks and the system bank contain 283 dry entries and four known missing keys in the packaged motions. The test compares both PCM channels to the dry note with independent integer gain and pan arithmetic. It checks all five SE settings, ten request volumes including rounding and clamping boundaries, and all 15 menu sounds. At the default setting, those 15 cases read the separately packaged WAVs. The menu routes sequence 3 to the character channel. A motion with the same sequence uses a one-shot channel.

The same run pauses a character voice and three overlapping one-shots, checks that their cursors stay still, resumes all four and reuses a completed channel. The check covers the PCM sent to the Windows queues. The original game's complete cue inventory, hardware mixing and the balance of effects against music are still open.

## Calendar rollover on a recovered slot

With local media configured, build the Release target `post-profile-tests` and run `ctest --test-dir <build> -C Release -R '^game-seam-calendar$' --output-on-failure`. The test starts with a fresh Toro profile and writes a real System save. In its temporary installation it moves that save to the recovery path and creates an incomplete staging file. An independent cold process recovers all six original files, crosses midnight from November 30 to December 1 while the room is active, opens the previous diary page, and saves day 2 through System. The same slot advances through day 14 and the farewell. A separate cold process uses Continue, opens the notebook in the departed room and returns to the title. Only the test's game clock is controlled. The four processes are headless and use null audio.

## Startup to Toro's room

Run `cmake --build <build> --config Release --target dokodemo-game` and `ctest --test-dir <build> -C Release -R '^game-startup-to-room$' --output-on-failure`. This test is registered when the local media directory also contains the prepared decoder. It copies the newly built executable to an isolated installation with links to the local media, sends input to the title and room controllers, and renders only to memory. The game's worker opens all nine modules, then the verifier checks the first visible RGB frame. The route enters all seven profile fields, accepts Toro, closes the gift list and verifies that his first independent room activity finishes and schedules its pause. The room clock is held at midday inside the test.

## First contact after loading for each companion

Run `ctest -C Release -R "^game-(toro|robo|usagi|inu|kaeru)-resume-(talk|lesson)$" --output-on-failure` in a Windows test build with local media and null audio. The tests drive the room controller with buttons and an in-game clock. Each action runs at four and five minutes after the last contact, and in a new process given only the six files from System Save. The script resets its contact timer when loaded.

Each of the five companions has six paths. The test selects that companion on the carousel and checks the saved profile. The ten four-minute actions skip the greeting. Each of the ten five-minute actions and ten cold starts shows it once before the requested action. All 30 cases require a new activity and leave the saved files unchanged.

The test uses a November first-day room at noon with local media. Toro asks about lunch, accepts two replies and opens the food editor at minute five. Robo has two prompted editor routes. Inu and Kaeru have branches that show a monologue and return without a question. Those branches check every displayed line in order.

## Menu lessons for the other four characters

The shared room controller prepares the actor, plays the actor's timed greeting when due, then dispatches the requested action. The script owns the category questions, acceptance, cancellation and farewell. The media builder checks each script's five-minute condition, menu caller, actor commands and trait label tables.

With locally prepared media, run `ctest -C Release -R "^game-(robo|usagi|inu|kaeru)-lesson-" --output-on-failure`. The twelve checks start at the introduction, wait for three activities and open the first menu item with buttons. Each actor has an empty cancellation, a film lesson five minutes later on the game clock and a robot lesson with no greeting due. Each case uses a fresh room. Both accepted paths check the three follow-up answers, row 163 and the actual spelling and reading in the notebook. Cancellation checks the empty notebook. Every case requires a return to activity and fresh menu input. These cases cover two of the nineteen category choices.

## Ordinary conversation roster

The test selects each original fallback entry with a fresh controlled state. It picks the first answer and cancels word entry if offered. Each run verifies that the actual selector chose the expected entry before checking for a room return. A return after a retry means that the script declined the selected topic and the dispatcher chose another.

| Poképi | Entries | Direct returns | Returns after retry |
| --- | ---: | ---: | ---: |
| Toro | 1,057 | 1,052 | 5 |
| Robo | 512 | 503 | 9 |
| Usagi | 490 | 490 | 0 |
| Inu | 512 | 511 | 1 |
| Kaeru | 547 | 538 | 9 |
| **Total** | **3,118** | **3,094** | **24** |

### Alternate answers

`game-toro-answers` starts each of Toro's 1,057 entries again for every reachable answer prefix in two controlled runs. After the initial selection one run uses zero for subsequent draws and the other uses a reproducible sequence per rank. Each run uses the normal actor, moves the answer cursor, verifies the accepted choice and requires the conversation to return. The seven topics that used to stop in the second-answer handler must now reach actor command 70 and one of the shared replies. The two runs completed 3,717 and 3,655 paths. New words are declined, so these numbers apply to this dictionary, time, editor policy and random inputs.

The full quick suite is `ctest -C Release -R "^game-(toro|robo|usagi|inu|kaeru)-answers$" --output-on-failure`. Each actor uses the two draw policies above. For Usagi's 13- and 17-question quizzes the quick test varies up to three answers at a time. Every other encountered answer list is expanded until the path returns. The test stops on an unexpected path limit. It checks the dictionary field, byte position and owning message for a word after a prefix in Robo's reply and before a suffix in Inu's. Mixed arithmetic and concatenation with non-string values remain rejected.

| Secondary draws | Completed paths | After retry | Accepted answers | Non-first answers |
| --- | ---: | ---: | ---: | ---: |
| Zero | 11,668 | 94 | 41,778 | 13,852 |
| Seeded per rank | 11,585 | 73 | 41,609 | 13,731 |
| Total | 23,253 | 167 | 83,387 | 27,583 |

These are executions. The same choice sequence can occur under both random inputs. The tests do not establish coverage of arbitrary player histories or all scripts.

### Usagi's long quizzes

`ctest -C Release -R "^game-usagi-quiz-" --output-on-failure` runs the two extended checks. Each starts from the fallback selector for every input sequence. The tests verify each question's choice count and the accepted answer, then require a direct return. The 17-prompt quiz has 294,912 complete questionnaires plus one initial refusal. The 13-prompt quiz has 6,144 plus one refusal. Both the zero and seeded runs completed all 301,058 paths with 5,093,378 answers per run. These figures overlap the quick suite and cover only the two quizzes under the same controlled conditions. Use `ctest -LE extended` to skip this longer pass.

### Toro's calendar and day catalog

The 118 rows at 88A23 reference 141 choices, with 137 distinct callbacks. Rebuild local media for this revision. The packer follows the rows and checks the procedure bodies. The native dispatcher reads the same callback list as the selector.

`game-toro-catalog` exercises each choice directly. With zero draws, 651 paths completed and six returned a scripted refusal. With seeded draws, 720 completed and five refused. The second fixture supplies a mixed-width five-character word to 86CD6 and checks both halves in the dialogue. For 74A19 it enters a custom speech suffix and checks the reply. The zero-draw fixture cancels that editor. Both check three presets and one trip back through the retry menu. The test stops expanding the retry cycle after that trip. Acceptance of linked travel and other dictionary states remains separate.

`game-toro-room-continuity` creates a first-day slot from the title, plays twelve contacts, cancels the lesson, saves, advances a day and repeats a contact and a lesson before another save and cold boot. In the fixed first-day sequence the tenth talk must enter and complete 85A28. This is the regression for the missing callback that formerly stopped the room. All input and display work runs offscreen.

### Robo's calendar and day catalog

The 72 rows selected at 665DE contain 113 callback targets, including the choices inside indirect rows. The earlier package contained only two of those targets. Regenerate the local media with the current packer before testing. The RRI7 loader checks every callback against the game's event table and loads the thirteen secondary reactions of the hourly procedure. The two word prompts at 6260D and 62741 now reach the actual editor.

`game-robo-catalog` enters each target directly in a controlled first-day room, cancels editors and expands the answers. Each of two draw policies completed 404 paths and consumed 801 answers. The test checks the callback bodies independently of when the room selects them. It does not cover every date, pre-existing relationship or the optional linked travel request at 13E7A.

### Calendar conversations for Usagi, Inu and Kaeru

The room previously went straight to these three characters' ordinary dispatchers. The RAI6 media package now includes their calendar callbacks, prompts and filters. Regenerate the local media before running the new tests. The older RAI4 and RAI5 bundles retain the original limited route. Inu's address question can now change the name used in conversation while keeping the player's original profile name.

Run `ctest -C Release -R 'catalog$|resume-talk$|room-continuity$' --output-on-failure`. The catalog tests enter the callbacks directly with controlled inputs. The following counts combine two draw policies. Refusals are valid script outcomes and are counted separately from returns.

| Companion | Entries per policy | Paths | Returns | Refusals |
| --- | ---: | ---: | ---: | ---: |
| Usagi | 124 | 998 | 996 | 2 |
| Inu | 135 | 732 | 732 | 0 |
| Kaeru | 113 | 660 | 660 | 0 |

The room tests check the choice of callback independently. In the first twelve calls they pair each selected row with the topic that completed and the next activity. The four saved runs for Robo, Usagi, Inu and Kaeru picked 25 catalog topics and reached the ordinary dispatcher 23 times. The timed greeting checks cover three messages-only branches and five routes through an empty editor, including the reply after cancellation. Linked travel requests, partner rumors and other learned-word combinations have separate entry conditions.

## Conversation, word memo and protected save

Run `cmake --build <build> --config Release --target post-profile-tests` and `ctest --test-dir <build> -C Release -R '^game-contact-to-save$' --output-on-failure` with local game media configured. In a temporary installation, the first headless process starts the first day with Robo and takes the controlled route to his ordinary lesson. It accepts a new word through the game editor, checks its spelling and reading in the memo, closes the notebook and saves from the System menu. A new process cold-loads that slot, returns to room activity and checks both strings in the live memo. The runner verifies that all six slot files remain byte-identical after loading.

### Outing gifts

The **Gift** column checks each companion at their first unlocked destination. Rebuild the local media, then run `ctest -C Release -R "outing-gifts$" --output-on-failure` in the silent test environment.

* Each case begins with a System save. The component places the counter one conversation before the threshold and controls the elapsed minutes. Cancelling a proposed lesson keeps the player at the destination. The player can then return through the menu.
* Two ordinary lessons supply the words for Kuro's two boxes. Both choices check the active character, Kuro's nine commands, the two-note cue through null audio and six rendered lines. GAME37 alternates the speakers even when its argument repeats. Kuro's green panel appears on the left and the companion's yellow panel on the right.
* The successful trips return home, open the second inventory slot and save again. A fresh process receives only the six save files and must show both the original item and the chosen reward.

Separate script tests control the random draws and check each prelude. The roof cases also exercise linked words and a full bag. Other destinations and combinations of words remain open.

### Learning words away from home

The **Place** column covers all five companions. Rebuild the local media with the current packer and run `ctest -C Release -R "location-lesson$" --output-on-failure` in the silent test environment.

* Each test starts from a System save created before the first lesson. Travel uses the companion's original unlocked destination. The question must display both the new spelling and the word chosen for that location.
* Decline the association for the first word and accept it for the second. Return home, teach a third word and save again. The saved relation must include just the existing location word and the second lesson.
* Send only those six files to a new process. Visit the destination again and teach the first word once more. This time the companion asks about a trait. If the destination uses a different word, decline the new association. If the two match, the question must be skipped.
* Save and restart once more. The first entry must have gained one trait. Check the original group and the three notebook entries before resuming activity at home.
* These tests cover two visits to the starting destination for each companion. Other destinations and larger groups need separate checks.

### Invitations to visit a new place

The **Trip** column follows each companion from the home conversation to a new destination, back home and through a second visit. Rebuild the local media, then run `ctest -C Release -R "home-offers$" --output-on-failure` with silent mode enabled.

* The dialogue tests check two invitation pools, one for new places and one for known places. Each can end with a refusal, a cancelled editor or a lesson and a scene transfer.
* The room tests begin with a System save created before the first lesson. They place the contact counter one short of the threshold. A contact, a minute in the component clock and a second contact trigger the invitation. Cancelling leaves the dictionary and destination flags unchanged. Accepting uses the word editor and the companion's questions.
* A fresh process receives the six System files from the accepted route. It checks the learned word, the unlocked destination and the cleared travel flag. It selects the name it saw on the first visit in the shuffled menu and checks the actual scene and activity after both transfers.
* Both processes check the rendered panels in memory. Each trip must display the place name, a description or a selected phrase, and the companion's greeting back home. The checks use the message site, text, frame and fill to reject a missing or empty panel.
* The walk starts in the visible room. Toro and Kaeru start closing the view after 75 updates, Robo and Usagi after 60 and Inu after 65. Pose 273 follows 40 updates later. The test scans every 480 × 272 frame from that pose through the scene change up to the opening command. Any visible pixel or skipped frame fails the test. The report counts departures and fully covered frames separately.

Trip covers one earned destination per character across processes. The separate Visit column expands this check to all 14 additional places.

### Unlocking all the additional destinations

The **Unlock** column covers both lesson offers for each of the 14 additional places per companion. Use the same media and run `ctest -C Release -R "earned-trips$" --output-on-failure`.

* Each dialogue test checks which offers are available during all six periods of the day. The selector uses a controlled random stream. The daytime pool includes 13 places. The evening pool adds the last one.
* Each of the 140 offers starts with an independent dictionary and the original starting flag. The lesson supplies a word at the editor boundary. The test answers the companion's questions and the game sets exactly one additional destination flag.
* On both visits the dialogue test checks the order of the walking commands, the companion's delay, the wipe, the final pose and the scene request. The room tests above also measure the rendered frames.
* The test acknowledges scene requests in memory, returns home, selects the same place by name in the shuffled menu and checks the second return. The active word must lose its travel flag both times.
* The six speech checks per offer include the name and a second line on both visits and a greeting after each return. Three descriptors per companion draw a phrase from the script. The other 25 have a fixed description.

### Revisiting an earned place after a restart

The **Visit** column has one extended test per companion. Run `ctest -C Release -R "place-revisits$" --output-on-failure` with the same local game media. Each test covers 14 independent trips. The five tests together cover 70 combinations of companion and place.

* Each case starts from a separate copy of the pre-lesson slot. The test starts the counter one contact below the threshold and advances the component's random stream before the second contact. The game performs its own eligibility check, timer draw and place selection. The test rejects a different delay or destination.
* Thirteen places use the afternoon pool. The last opens in the evening. A word entered with the soft keyboard must open exactly one place, play both arrival lines, return home and reach a new activity. The System menu saves the result.
* Another process reads only the six files from that trip. It must restore the word and destination, select the same place by name in a shuffled list, display the arrival and return speech and resume a home activity. The scene can use another description on the repeat visit.
* On that second visit the player calls the companion from the first activity. The game selects an ordinary topic. A revealed line must coincide with the speech panel colours and ink on the current scene's visible surface. The driver takes the first answer and cancels any word editor. After the conversation the companion must start a fresh activity in the same scene before the player can choose to go home. A repeated command is allowed if the activity serial has advanced.

* The **Place** and **Visit** tests open the notebook on site for each companion at one starting destination and 14 earned destinations. On the first trip, the memo follows the first lesson. On cold visits it follows the conversation. The reading tab and date tab must each show row 163 with the expected spelling and reading. The descriptor, background, label and title at the two notebook transitions must match the selected place. Another activity must start there before leaving. The tests cover these local tasks and the separate Hours checks cover seasonal availability. They do not execute every possible dialogue at every hour.

* The five companions each get one extra cold visit using the same six files for scene 2. The test starts at 15:39 in November. The first activity uses period 2. At 15:40 the test calls the companion, checks a new period 3 activity in the same scene and then returns home. The new outing menu must exclude the closed place. Four companions can still choose their starting place and cancel. Usagi's starting cafe closes at the same time, so she must give a response without offering a choice. Every case ends with another room activity and checks that the original files are unchanged.

The date, contact counter and random stream are controlled test inputs. Each trip has its own slot. A continuous stay through the normal timers, other seasons and location-specific tasks remain open.

### Keeping all learned places together

The **Tour** column runs `ctest -C Release -R "trip-series$" --output-on-failure` for five companions. Each test keeps one live dictionary through 13 daytime invitations and an evening invitation. At 899FB the script clears the repeat bit even when the farewell line is skipped. A later invitation can then use an earlier word without opening the editor. The five live tours include both new and reused words. The split varies. One set of 70 visits had 42 new lessons and 28 repeats. Another had 40 new lessons and 30 repeats. Each trip checks the selected row, the spelling and reading, the scene, all earlier unlocks and the return home.

A second tour isolates the editor path. The fixture marks earlier lesson words as already used before each offer, so all 14 invitations request a word. The familiar-place editor cases below use the same precondition. Only the game changes destination flags and teaches the words.

A fresh dialogue controller receives the combined dictionary, questions, relationship counter, contact history and progress flags in memory. The test visits every earned place again using the shuffled menu. If none of the remaining places appears it cancels and reopens the menu. It checks all 14 spellings and readings, all 28 returns, the absence of further new places and the known-place choices in all six periods.

Tour calls the invitation selector directly and acknowledges scene changes in the component. Visit checks the separate disk and rendering path. Tour measures selection of familiar places in all six periods.

### Invitations to familiar places

The **Hours** column runs `ctest -C Release -R "travel-periods$" --output-on-failure`. Each companion earns 14 destinations through lessons. From these tables and the starting place, the script opens the shuffled travel menu at the first and last minute of each of six periods on seven seasonal schedules. The check visits every eligible scene, confirms the chosen descriptor and spoken arrival, returns home and checks the words and travel flags. The pool and bathhouse labels share scene 6. The journal requires each of 420 boundaries and 5,208 round trips across the five characters. The room renderer and the change of period during a stay have separate checks.

The **Known** column exercises 383 combinations of companion and invitation after learning all 14 additional places. The five tests use `ctest -C Release -R "familiar-trips$" --output-on-failure`. They restore the same dictionary and draw for each alternative. The input starts at the word editor's return to the script.

* Each invitation accepts a short word and a word exactly as long as the destination allows. The limit ranges from three to eight characters. For shorter limits, the test also supplies one extra character and the longest legal editor input. The dictionary retains the new word even if the invitation ends at home.
* The first learned word fits 85 invitation prompts. Those reuse the original entry. For the other 298, a second editor lets the player cancel or supply a replacement. Both answers are checked with the original spelling and reading still present.
* Each trip requires the intended descriptor, word and scene, speech in both directions and the return home. The 2,092 cases cover these inputs and the first dialogue choices. The room timers, physical input and disk saves are separate checks.

### Saved rumors

The **Rumor** column checks what happens to a local story already in a saved room. Rebuild the media and run `ctest -C Release -R "rumors$" --output-on-failure` with silent mode enabled.

* Each actor reads two fields from one of three slots. Tests leave the middle slot incomplete, check both complete pairs, both answers to each question and six script reactions. Toro, Robo, Usagi and Kaeru each have 288 paths. Inu has 960 because an extra phrase can occur once or twice. Each test also checks that the script declines a table with no complete pair.
* The room test starts from a real System save and fills only the local rumor table in memory. It checks the speaker, both fields, the answers, the next activity and a second save. A fresh process reads only the resulting six files. The consumed pair is gone, the incomplete slot remains and the same draw reaches the ordinary list. This does not test receipt from a peer.

### Reading questions and corrected words

The **Edit** and **Load** columns check different parts of a reading question. Regenerate the local media with the current packer. The four alternate scripts need their reading procedures and associated dictionary filters. Reproduce both columns with `ctest -C Release -R "reading-(confirmation|resume)$" --output-on-failure` in the configured build directory.

* **Edit** runs five responses for each companion using the script and a freshly taught word. It checks confirmation, deferral, cancelling the keyboard, editing again and appending a kana. The accepted correction must reach the reply and the notebook without replacing the spelling.
* **Load** starts with a keyboard conversion and a System save. The next process takes only the six slot files, corrects the reading through the ordinary room conversation, checks the spoken text and the memo, resumes an activity and saves. A fresh process reads only the resulting six files and checks the confirmed word in the live notebook. Toro has an extra initial process for title and room setup. These offscreen tests use controlled draws after loading so each character reaches the question. They do not measure its frequency in normal play.

The separate Inu continuity test also exercises a declined question. The lesson's reading is already confirmed. Its third contact must reject the reading script, select the ordinary topic, finish that topic and start the next activity. The release reader checks the order and contact number.

### Free lessons across installations

Run `ctest -C Release -R "^game-(robo|usagi|inu|kaeru)-menu-save$" --output-on-failure` in the configured build directory. Each test teaches a film word from the room menu and saves through System. Only the six slot files move to the second installation. The new process checks row 163 in the live notebook, opens another lesson, waits for the character's greeting, cancels the editor and waits for the next activity. The runner compares the spelling and reading across processes and checks both slots for changes. These are offscreen first-day checks at a controlled game time.

Robo's load path used to set the last conversation minute when entering the room. This suppressed the first greeting even with a correctly restored word. The contact script owns that timestamp and updates it when closing a conversation.

## Scheduled letters

Event 7 uses the stored return day and completion bit `0x80`. GAME75 copies the sender's actor and names into the protected profile. The letter scene runs the recipient's own callback and stages the corresponding diary descriptor. Saving preserves the completion bit, the descriptor and the formatted text with the previous names.

Regenerate the local game media and build `post-profile-tests` with local-media tests enabled. Run from the `windows` directory with five local protected slot directories in character order.

```powershell
$env:DOKODEMO_TEST_AUDIO = 'null'
python -B tools/test_room_return_letters.py <post-profile-tests.exe> <package> <toro-slot> <robo-slot> <usagi-slot> <inu-slot> <kaeru-slot> --report build/return-letter-check
```

The test prepares day-three checkpoints in temporary slots. It advances the test calendar into day four on cold entry and across midnight in a running room, chooses both letter responses across the two routes per character, and saves through the System menu. A second boot checks that the room resumes without replaying the event. Game data and input slots are supplied locally.

## New adoption after departure

The headless test opens the empty room and checks the previous Pokepi's word memo. It returns to the title, checks the two cancellation paths, adopts Robo, and saves through the System menu. An independent cold loader opens both the inherited word and the friend card. The local Toro donor must be a completed stay with a lesson in row 163. The test adds a controlled friend card to a temporary copy.

The re-adoption test checks eight option states. It mounts the departing companion's settings, verifies them before title music, then reopens the replacement slot. Cancelling a mute preview restores the saved volumes. Applying it keeps both volumes at zero through the first frame back at the title and the bank 0 request. This checks the values sent to the audio controller without opening an output device.

Configure the Windows CMake build with local media and `-DDOKODEMO_GAME_DEPARTED_TEST_SLOT=<UCJS10002000 directory>`, build `room-readoption-tests`, then run `ctest --test-dir <build> -C Release -R '^game-readoption$' --output-on-failure`. CTest sets the null audio mode and the runner creates a temporary installation next to the prepared package.

## Autonomous activities

The **Jobs** column exercises each companion's own activity table. The five tests cover the room and 19 destination IDs per companion, including entries outside the normal travel menu. A row is a weighted choice with a location and conditions. Different rows can point to the same command.

| Companion | Rows | Commands | Scene and command pairs | Linked to a state | Seated setup | Filter and motion separate |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Toro | 1,523 | 680 | 1,240 | 1,485 | 19 | 19 |
| Robo | 1,412 | 687 | 1,135 | 1,372 | 19 | 21 |
| Usagi | 1,472 | 679 | 1,199 | 1,434 | 19 | 19 |
| Inu | 1,481 | 679 | 1,200 | 1,443 | 19 | 19 |
| Kaeru | 1,430 | 695 | 1,153 | 1,390 | 19 | 21 |
| **Total** | **7,318** | **3,420** | **5,927** | **7,124** | **95** | **99** |

The selector test supplies matching conditions, checks the complete ordered row list and follows both random draws to the selected command. It includes duplicate rows. The empty-list check verifies that no choice is drawn.

The motion test follows the actor from room entry, places it at the scene coordinates and uses observed posture, previous activity and TV state for the next choices. Time period and mood are controlled inputs. Each start must yield readiness and accept a new occurrence of the same command after the pause. The test uses a copy for the repeat so it can also follow the original result to the next choice.

Two exceptions keep this from being a playthrough of every row. For command 309 outside the room, the test sets up a seated pose using 306. In scenes 7, 13, 14 and 15, some previous-activity values never appear in the sampled transitions. For those rows it exercises the selector with the required value and runs the command independently from a standing pose. It never writes the previous-activity field into the actor.

### Approaches after an activity

The Jobs checks keep a copy of the actor after each activity. For the room they test its regular background. For each of the 19 other scenes they load the three background variants and ask GAME19 where a conversation would start. A character in range turns in place. Otherwise the test follows the motion from GAME17 until GAME18 releases it, checking every movement segment and the saved endpoint.

| Companion | In range | Direct | Detour |
| --- | ---: | ---: | ---: |
| Toro | 2,571 | 1,631 | 183 |
| Robo | 2,296 | 1,583 | 183 |
| Usagi | 2,458 | 1,589 | 183 |
| Inu | 2,451 | 1,619 | 189 |
| Kaeru | 2,337 | 1,587 | 186 |
| **Total** | **12,113** | **8,009** | **924** |

A case represents one activity row and background. Rows can share endpoints. Scenes 1, 2, 3, 7, 9, 13 and 18 contain blocked links. The separate Kaeru check follows activities 533 and 538 in scene 3 and verifies the corner before the final approach.

The native planner uses the 32 by 32 sample grid, visibility checks and deterministic path shortening. The original can add random samples and shorten the path with random choices. Those steps and exact travel timings remain unverified. These checks cover sampled finishes. They do not cover every interruption during motion.

Run `ctest --test-dir <build> -C Release -R '^game-.*-scene-jobs$' --output-on-failure` with local media and `cold-room-actor-tests` built.

## Seasonal lighting at destinations

The [room clock](../src/gameplay/room_solar_time.h) uses seven solar tracks. The track changes on the seventh day of each month. Each track divides the day into six periods that choose one of three models when travelling. The media packer checks the month table, period bounds and model choices against the supplied game.

`game-destination-seasons` checks both sides of all twelve monthly changes and every minute of the seven daily schedules. It loads the 57 registrations for 19 scenes, including the roof. Each scene is drawn in memory at the first and last minute of each period for every track. This gives 1,596 frames. Five registrations use motion alone, accounting for 168 of those frames.

The check requires visible pixels and an untouched second colour buffer. It compares ambient light, active point lights, transforms and intensities with the same renderer evaluating the expected clips. These are checks on scene selection and lighting inputs. They do not compare a full frame with a PSP capture or exercise every activity during a live change of season.

Run `ctest --test-dir <build> -C Release -R '^game-destination-(scenes|seasons)$' --output-on-failure` with local media configured.

## Outings and return to the room

The automated route opens the normal outing menu, enters and draws each of Toro's 15 ordinary destinations, starts a new activity there, and returns through the destination menu. A second roof trip tests automatic return. Each return checks for another activity at home with a later serial. To exercise each destination, the test opens its eligibility flag in memory and uses a suitable learned-word classification where needed. The donor slot stays unchanged.

Configure the Windows CMake build with local media and `-DDOKODEMO_GAME_OUTING_TEST_SLOT=<UCJS10002000 directory>` pointing to a Toro slot with a lesson in row 163. Build `post-profile-tests`, then run `ctest --test-dir <build> -C Release -R '^game-out-and-back$' --output-on-failure`. CTest sets null audio. The runner uses temporary installs beside the package and sends game frames to memory.

Local media preparation checks the source menu dispatch, startup flag, destination roster, period masks and return timer for each of the five characters. The default destination kinds are 12 for Toro, 19 for Robo, 3 for Usagi, 16 for Inu and 11 for Kaeru. The headless `game-starting-outings` test starts a new room for each of the four alternate characters and checks the default flag in the protected System save. Robo's test also checks the flag after the day-two save.

For the alternate outings, prepare local media with each character's outing catalog, dictionary predicates and scene activity commands. `game-named-outings` creates four fresh protected saves, cancels an outing, then drives each default destination twice. The test checks ordered departure commands 174 and 175, a drawn destination, an away activity, manual return on the first trip, and automatic return on the second. For automatic return, the test advances the in-game clock and verifies a new away activity one minute before and at the 5–10 minute deadline. One minute later the actor returns with no input and starts a home activity. It supplies a controlled learned dictionary entry for Usagi's cafe.

The outing menu for Robo, Usagi, Inu and Kaeru shuffles all 132 descriptor IDs in place with 66 pairs of random indices. It takes up to three distinct eligible destinations and then adds Cancel. The eligibility check uses the saved destination mask, the time of day, and the actor's live dictionary. The room text test checks 48 selections over all six time periods, including repeated menu openings.

`game-named-outing-roofs` checks the roof as an additional destination for the four characters. The fixture prepares the roof flag and an eligible learned word in a decoded copy of each actor's starting slot. The test cancels once, then travels, returns manually and travels again for automatic return. A normal System save and an independent cold room verify that the additional destination still appears in the menu.

Run `ctest -C Release -R 'additional-outings$' --output-on-failure` for the other 13 destinations per companion. Each of these four tests creates two real first-day saves using the occupation and food lessons, then isolates one unlock flag at a time in memory. All 52 cases check cancellation, manual and automatic return, the learned spelling, reading and category after saving, and a cold menu. Eight of these cases also check the refusal message and the next home activity when the player taught an occupation instead of food. These tests cover 75 character and destination pairs together with the starting, roof and Toro routes. Earning the unlock flags, seasonal coverage and location-specific tasks are separate checks.

## Conversations and local meetings

### Thirty calls in one session

**Long** follows each companion through 30 conversations. The test advances the room's calendar input by one minute per call and uses the first answer or closes the editor. It checks each return to activity, opens and cancels a separate lesson, saves, and loads in another process. All five runs reset the diary timer three times. The restart checks a greeting and access to the editor. The four companions other than Toro also check the saved memo.

Kaeru accepted an invitation and took ten of the calls away from home. Before sign text was active, call 23 exposed an obstacle on the direct approach. The actor now walks via visible, passable points and signals arrival after reaching the final segment. The test tracks the automatic trip home separately from the player's requests. Robo had one pause with no eligible activity. Long accepts that pause only with an empty selection and no actor command. These are controlled input sequences on the first day.

### Preparing a first question

The **Ask** column exercises the local introduction menu with each companion. The script test enters both halves of a custom question and verifies the stored text. The room test prepares a birthday question, keeps it on the next launch, then removes it. A third process checks the empty menu. Every visit resumes an activity and each of the three System saves checks all 140 question fields. The contact count remains unchanged. This test does not involve a remote player.

Run `ctest -C Release -R 'first-questions$' --output-on-failure` for these five cases.

### Waiting for an introduction

**Ask** also starts an introduction while the birthday question is on file. The title and Circle prompt stay visible while the character alternates between actions and the idle pose. At the end of each cycle the script checks whether more than 3,600 updates have passed. It then waits 30 updates and closes both controls. Each actor resumes a room activity. The question survives this timeout and a save.

The script check supplies the two extremes of the delay draw and visits all 17 moves in the local action list. One run reaches exactly 3,600 updates at the end of a move, so another move must run. The separate room check uses the actor's animation completion signal and records the actual duration. No peer is created during the wait.

### Answering an introduction

After a restart, the player keeps the birthday question and starts another introduction. Circle during the last speech bubble leaves the character waiting. A new press after the bubble closes brings the character back to the player. The test selects the second identity option, checks the player's name in that option and in two subsequent lines, and waits for both controls to close. The same question can then be removed in a separate menu visit.

On the last launch, after checking the empty card, the player selects the first identity option and leaves the name editor blank. The script responds, pauses and reopens the introduction. A fresh press brings back the two choices. The player chooses their own name and returns to a new room activity.

In a separate visit the player uses the visitor editor again, switches to the Latin keyboard and types the profile name, AKI. All five companions recognize the player, mention the name twice and finish the introduction without creating a visitor.

The room check covers eight visits and 25 choices per companion. It compares all 100 visitor records at each of the three saves. The initial slot supplies the player name and has no registered visitors. No second player takes part.

A separate fixture puts one visitor in the last card, row 699, leaving the preceding guest rows empty. Entering the same name must find that card. Toro, Robo and Inu give two messages each. Usagi and Kaeru give three. Each reference must resolve to the spelling in field 1 of row 699. The keyboard then reopens, accepts the profile name and returns control to the room. All 100 cards must survive the fixture save unchanged. This check is separate from the three unmodified slot transfers.

### First visit and saved answers

The **Guest** column follows the first local visitor from the invitation to a new process. Each companion prepares a birthday question and lets the invitation time out. Three separate copies of that save start the same visit. The player opens the Latin keyboard, enters A and chooses the first gender option. The visitor can say they already answered, enter February 29 or keep the date private.

The room test checks the name in speech, a single counted contact, the resumed invitation and the next activity. The System menu writes six files. Row 601 must hold the name and visit count. The answer must point to this row and leave the next question ready. Only the date route writes a birthday to both records.

Each route copies just those six files to another process. Trying A as a new name must refer back to the saved guest and reopen the editor. Typing the player's name ends the visit. The test compares all 100 visitor cards and the question history after another save. Times come from the component clock. This local route needs no network partner.

Another copy of the date save checks the returning guest list. The introduction hides its title, waits for the notebook and restores the title after the list closes. The check changes tabs, cancels and waits for a new prompt before giving the player's name. It verifies the next activity and all 100 cards, the contact count and the question history after saving.

The list returns the selected card's dictionary row to the caller. A separate component check puts a second guest at row 699, sorts that guest to the first position and confirms it. It then cancels a fresh selection and opens the same notebook in browse mode to check the detail page. The sparse copy stays in memory.

A separate process starts from the same February 29 save and selects the returning guest in the sorted list. It chooses the second meeting greeting, cancels a custom question at the preset list and asks how the player is doing. The companion says goodbye and resumes waiting for visitors. When the invitation ends, the room starts a new activity.

The ninth System save for each companion must still contain the birthday and the same answers. The test compares all 100 cards. Only row 601 receives new timestamps and a second visit. A successful dictionary draw also clears temporary search marks across the table.

The tenth save starts from a copy of the initial room before the player prepared a question. The companion chooses a question from the guest's card. A new guest has no visit count. The interpreter compares this NIL with an integer as zero while preserving its type for equality and storage. BOOT dispatches C2 through C5 at 72458, 725E8, 7277C and 7290C. The opcode test covers 196 ordered comparisons.

In the five controlled first visits, Toro asks about the relationship, Robo, Usagi and Inu ask about the visitor's opinion of the player, and Kaeru asks about their relative status. The check follows the answer through the question history and the corresponding relationship flag, opinion field or status flag on card 601. These five runs cover three of the available questions.

For each companion, a new process loads the six saved files and starts a regular conversation. The companion discusses the recorded answer for visitor 601. The test checks the speaker and the response, accepts four choices and verifies that the game clears all seven fields in the pending report. A second conversation must also finish, with a new activity and a successful System save. The controlled visits exercise the local dialogue and card data without a second device.

Three more processes load the same guest in succession. They check the visit number in the greeting, back out of composing a question and write a System save. The notebook and all 100 visitor records are checked at each handoff. After visit four, the companion can ask a new question. In the controlled test, three companions suggest an outing and two ask about a personal trait. The test compares the displayed question and selected reply with the stored text, checks the guest reference and preserves the other 19 rows. The fourth action in the visit menu is a separate route.

Run `ctest -C Release -R 'visitors$' --output-on-failure` with the rebuilt media and silent test settings.

### Questions without a prior request

The **Topics** cells exercise five questions available on a new local visitor's card. The test starts the introduction, interrupts the wait through the invitation event and gives the editor a one-letter name. It selects a question through the script's random draw. The script owns the eligibility list. The component supplies immediate actor readiness.

| Question | Answer paths per opening | Visits per companion |
|---|---:|---:|
| Relationship | 6 | 24 |
| Opinion of the player | 8 | 32 |
| Relative status | 4 | 16 |
| Partner | 4 | 16 |
| Player trait | 19 traits × 2 answers × 2 clarification paths | 304 |

Each path runs with both gender choices and both replies to the opening question. Checks cover the pending and accepted options, guest card, answer history, player trait and polarity, farewell, counted contact, invitation timeout and return. The 392 independent runs per companion use in-memory state. The Guest cells separately check visits across System saves. These results cover the initial five-way draw. Returning visitors and cards with prior answers can have different options.

### Local friends menu

The **Meet** column follows the three meeting modes through each companion's own dispatcher and dialogue. Previously four companions dropped the command when the menu closed. Toro omitted the farewell's contact increment from the next save.

* Each script runs 20 cases. Five refusals cover a full address book, an empty inventory and zero, one or two eligible words. With the prerequisites met, each of the three activities offers four venues and a cancellation row. The test cancels at the menu once per mode and withdraws a local request at each of the four venues before a peer joins.
* In the room test, a new process loads an ordinary first-day save. It opens the friends menu three times with controller input, cancels the card offer, hears the shiritori refusal and cancels the gift offer. A rendered speech panel and a new activity must follow each choice.
* The System save must contain the same inventory and exactly two more contacts. The two venue cancellations call the counted farewell. The missing-word response leaves the count alone. The six input files must stay unchanged.

Run `ctest --test-dir <build> -C Release -R '^game-.*-friends-menu$' --output-on-failure` with local media and the three room test binaries built. The script cases supply controlled words, gifts and cards. These tests run without an external peer. Cross-host play remains a separate requirement.

## Peer card exchange

Configure the Windows CMake build with local media and `-DDOKODEMO_GAME_MEETING_TEST_SLOT=<UCJS10002000 directory>` pointing to a Toro slot with an empty friend notebook. Build `post-profile-tests` and run `ctest --test-dir <build> -C Release -R '^game-peer-card$' --output-on-failure`.

The runner copies the input into separate installations and exchanges two cards over loopback. It also cancels a separate wait without a partner. Both players save through the System menu, exit, and are relaunched as separate headless processes. Each opens the peer card from disk in the live notebook. The runner compares the nine transferred fields in both directions. The card tests check all 30 fields against the receiving player's own state. All six files of each slot are unchanged by the cold load.

## Peer gift exchange

With the same local fixture setting, build `post-profile-tests` and run `ctest --test-dir <build> -C Release -R '^game-peer-gift$' --output-on-failure`. The players exchange the first of two gifts and save through the System menu. The test compares the other 169 inventory rows with their original state. It also checks waiting without a partner and cancelling after both peers have prepared the exchange. In the paired cancellation case, the test holds the final readiness message at the channel boundary and one player cancels with Cross. Both inventories stay unchanged and both players return to ordinary room activity.

A fresh process opens each saved bag. The live gift rows, complete inventory hashes and all six slot files agree with the recorded save in every case. The network runs on loopback. Cancellation is exercised before either peer commits.

## Shiritori

With the same local fixture setting, build `post-profile-tests` and run `ctest --test-dir <build> -C Release -R '^game-peer-shiritori$' --output-on-failure`. Both players use the ordinary friends menu and the same venue. The loopback match has a winner and loser, returns control to both rooms and saves usage marks on the exact local words that were played. The no-partner cancellation returns control without marking any word.

Three additional runs use a test peer behind the meeting-channel interface. After one legal local turn it replies with a wrong starting kana, a duplicate whose first kana matches, or a word ending in ん. Each case confirms the bad move was delivered and never added to the word history, the room resumes, and the saved word usage marks remain unchanged. The component suite exercises the three-word condition for the meeting offer.

## Linked meetings on the same slots

Run `ctest --test-dir <build> -C Release -R '^game-seam-links$' --output-on-failure` with the same `DOKODEMO_GAME_MEETING_TEST_SLOT` and `post-profile-tests` build. One pair of temporary slots passes through four visits on loopback: exchanging cards, cancelling a prepared gift exchange, exchanging gifts, and playing shiritori. Both players save from the System menu after each visit. Subsequent visits start from the saved slots, with no new fixture injection. The test compares cards, gift rows and learned words across those visits.

Two final processes open their saved friend cards, bags and the three learned rows in their respective notebooks. The complete slot files stay unchanged across the cold reads. The cancellation uses the controlled pre-commit readiness boundary described above.

## Protected slot recovery

Configure the local-media build with `-DDOKODEMO_GAME_RECOVERY_TEST_SLOT=<UCJS10002000 directory>`, build `retail-slot-recovery-tests` in Release and run `ctest --test-dir <build> -C Release -R '^game-save-recovery$' --output-on-failure`. The runner derives two distinct generations from the local protected fixture and works exclusively in temporary copies.

The matrix damages, removes and truncates a staged copy of each of the six files. Invalid DATA.BIN or PARAM.SFO prevents loading and replacement. Preview damage allows gameplay to load, and the next successful save rewrites the previews. The matrix also executes 11 injected exceptions, 11 process exits at the same transaction boundaries, and six real Windows sharing conflicts. Fresh processes check the selected generation and retained file bytes. A deferred rollback keeps the backup available for recovery and reports the original write error. Abandoned stages and invalid backups are checked independently. The interruption model is Windows process exit.

## Toro's linked stay and endings

With local media configured, build `post-profile-tests` in Release and run `ctest --test-dir <build> -C Release -R '^game-toro-ending$' --output-on-failure`. The test creates a new profile at the title and saves the first day through System. Each following date uses the prior day's protected save. Ordinary dates resume control, run an activity and write the next checkpoint. The day-13 scene exercises both actor records; the day-14 save branches into departure or the 24-day extension. Each final branch returns to the title and **Continue** opens the departed room from a cold load.

The test controls the game clock and scripted choices. The extended branch prepares the qualifying friendship counters, dictionary and diary at the day-13 fork; it then advances through the regular extended days and events 6, 4 and 5 in the game loop. This connects Toro's main stay and both endings on Release with local media.

## Conversations across room saves

The four `game-<actor>-room-continuity` tests start from a menu lesson and a System save in a temporary installation. The same saved character answers 12 consecutive calls, returns to an activity after every call, opens and cancels a lesson, and saves. A second session advances the game calendar by one day, starts another conversation, cancels the lesson and saves again. A cold boot using only those six files checks the word, greeting, editor and return to activity.

The tests distinguish the cumulative contact total from the ten-contact diary timer and the two twenty-contact timers. Robo, Usagi, Inu and Kaeru advance by one game minute per call. Each diary counter resets once while the cumulative count goes from two to fourteen. Toro holds the clock steady during the first sequence to repeat the tenth-call case. Run the group with `ctest --test-dir <build> -C Release -R 'room-continuity$' --output-on-failure`.

## Live calendar and late conversations

The continuity group also starts a second copy of the first-day slot at 23:59, moves the component clock to 00:00 and stays in the room. All five characters must start another activity, finish a conversation, return from a cancelled lesson and save the second day. A separate check verifies that a contact on an unregistered date is still refused.

The five catalog tests exercise day groups and first versus repeat attempts over both 14- and 24-day stays. Each checks 4,864 combinations of day, visit flags and random draws against independent calls to the loaded table. They then run 21 Toro, 20 Robo, 24 Usagi, 33 Inu and 25 Kaeru callbacks for the day before departure. A successful answer updates the stored progress flag. The controls supply the earlier visit flags. A full day of unattended room time is a separate scenario.

## Timed room actions

The room, lamp and contact handlers share the posture wait used by all five actors. Run `game-room-timed-actions` after rebuilding media from your disc. The test holds the introduction past both action deadlines, checks the actual start and return of command 162 followed by 168 or 171, and checks the sequence of eight object commands on both paths for every actor. It also checks that a ready signal from another motion cannot release the current wait.

The test draws both endpoints of the sliding door and refrigerator with a fixed room camera. For the inner door the sliding door is already open and the camera is at its right limit. These checks cover visible changes in the Windows renderer. They do not establish frame accuracy against the PSP. A due contact prompt has a different owner from these two action timers.

## Evening, sleep and waking up

Rebuild the media and isolated motion fixtures from your disc. The package now includes the targets of every row in each companion's activity table, including Toro's sleeping and dreaming motions. Each actor chooses a position and then a heading. Both movements have their own completion checks. A midnight without a scheduled scene preserves the active deadlines.

Run `ctest -C Release -R 'room-night$|game-room-timed-actions' --output-on-failure` with silent mode enabled. The five **Night** cells each follow one character through six completed activities. The test clock advances to 21:04, 21:10, 21:20, 07:00, 07:01 and 08:01 while the room remains loaded. The actor is still asleep at 07:00. The test checks the wake action against the actual sleep state, cancels a morning lesson, and verifies the day and contact count in the new System save. The host clock is untouched.

The timer component checks changes to the television during a posture wait, unrelated actor notifications and the exact moment of the next dream draw.

The **Wake** cells cover direct interaction. Run `ctest -C Release -R 'room-wake$|sleep-replies$' --output-on-failure` with silent mode enabled after rebuilding the room media. Each companion starts with two copies of a first-day save. In both, the player declines to wake the companion and waits for another sleeping activity. A second conversation request offers the choice again. A lesson wakes the companion directly. The new System saves must show one added conversation in the first case and no increase after cancelling the lesson.

The **Dreams** cells exercise the three response tables for waking, dreaming and sleeping. They select each entry under two draw policies, check both draws that skip a reply and start one lesson per character. These component tests check the posture change, camera request, mood and return to the caller. The counts describe a fixed dictionary and calendar.

The **Types** cells cover the 18 word categories and the option to enter another word. Rebuild the room media and run `ctest -C Release -R 'lesson-categories$' --output-on-failure` with silent mode enabled. Each actor uses its own lesson procedures and dictionary filters. The test supplies the same kana at the editor boundary, checks the primary category and subtype, then replays choices to explore a different answer at each new question. Every path checks the learned spelling, reading and return to the caller. The 633 paths per character use one fixed draw policy and coalesce repeated questions with the same message and options. Other words and combinations of earlier answers can expose more paths.

Each of the 19 starting choices also has a second lesson. Four answers on a repeated spelling test agreement and disagreement, both directly and after asking for an explanation. The original reading and category must survive. Offering a new spelling with the same reading must produce a separate entry. These 95 cases per companion use the editor result directly. The **Place** checks enter the word again through the keyboard after a restart.

## Invitations after a long pause

The idle timer now dispatches row zero of the room event table. It shares the actor approach and input controller with ordinary conversations. The player has two game minutes to respond. Ignoring the invitation leaves the contact count unchanged. Accepting it runs the active character's callback.

After rebuilding the game media, run `ctest -C Release -R 'invitation-answers$|room-invitations$' --output-on-failure`. These tests use no audio device or window.

* Each of the five `room-invitations` checks starts from a real first-day System save and runs three independent continuations. The component clock advances by 121 minutes. One route ignores the invitation, two routes take different first answers. Each checks activity resumption, a cancelled lesson, the new save and the contact count. The six donor files must remain unchanged.
* Each `invitation-answers` check replays the interactive options with eight fixed draw policies, including every column in the dog's two procedure tables. The current cold-dictionary fixture executes 16, 24, 22, 50 and 63,200 paths in actor order. The frog's repeated three-way battle choices account for most of them. The test cancels requested editors. These totals count executions, including repeated selections. Random histories and different learned dictionaries can produce other paths.

## Open coverage

Continuous routes across all characters and optional branches remain unverified. Some special branches remain open. Physical controller input, peer compatibility with a PSP and byte-accurate matching outside individually recorded checks remain unverified. The [Windows build guide](../README.md) describes the checks available with locally prepared media.

### Passing a guest question to the player

The Guest test follows a second branch after the first visit and its report.
A returning guest enters a subject and selects the first preset ending.
The next process loads those six save files and lets the player answer.
On the third visit the guest hears the same question and the recorded response
before the list of actions opens. That delivery clears the seven fields of the
pending card. Each save preserves the other 19 cards.

Run the five `visitors$` checks with the rebuilt media and silent test settings.
The exchanges are local. Network visits remain unverified.

### Missing Windows playback device

If WinMM reports no driver, an unavailable device ID or an allocated device,
the voice keeps its PCM duration on a monotonic clock. Characters can finish
speaking and a one-shot can release its channel even with no sound card.
A failed open for a format, driver synchrony, memory, parameter or generic
error still reaches the owner as an error.

The effect voice test uses the null backend before opening any output.
It injects the three unavailable codes and five failures, then checks the
cursor, loop boundaries, pause, release and reuse across five playbacks.
The manual clock is scoped to the silent test and has no access to the
desktop audio device. Physical playback remains a separate check.

### Title audio and overlapping voices

The Windows timer and game-audio-frame share SubmitRoomAudioFrame.
The normal title sequence checks the silent lead-in, the title and guide music
requests, the order of the two menu cues and the selected character's voice.
Music falls from 105 to 52 while the character speaks and recovers to 105.
The null receiver measures the queued samples and the cursor of each voice.

A separate stress case holds the test clock while issuing menu and carousel
commands. It pauses six active channels together and checks five one-shot
completions, two music loop boundaries and simulated device unavailability.
The stress timing is artificial. Speaker output and the Windows mixer are
outside these measurements.

### Diary archive after departure

The restricted menu opens the archive even when all ten slots are empty.
Choose its first command to copy the current diary. Empty slots accept a copy
directly. Occupied slots ask for confirmation. Closing the list after one or
more copies requests a single save. The notebook opens the read-only list,
and the full room menu shows this entry once an archive exists.

Run game-room-memories against the private completed Toro slot. The first
process browses an empty list, copies the diary into slots 1 and 10, declines
an overwrite and accepts another. It compares all ten banks and the current
dictionary. The second process receives the six saved files, reads both
copies and declines another overwrite. A third installation uses the same
controlled friend card and settings as game-readoption. After adopting Robo
and reloading, it checks the archived Toro diary in the full notebook.

The image index records offsets and digests for 680 entries. Pictures are
read as needed from the local data archive. These checks cover one change of
resident and two saved positions. They do not establish that all ten diaries
have been filled through ordinary play.

## Current diary pages

Use `game-diary-pages` with the local notebook resources. Each companion has a three-day journal. The test covers a replacement before the second entry is visible, the evening boundary on the third day, departure, a date change in both directions, a gap before a filled row and a full 28-row bank. It turns every page through the controller and checks the direction repeat delay and malformed records.

For each of 680 picture descriptors, a fresh page is rendered at stride 512. The 110 by 80 pixels starting at (16, 32) in the picture are checked in descriptor order against hashes of the original GIM rectangles. The three layouts put the photograph on the left, right or across the page. For the 25 large pictures the test draws the same page without its heading, then adds the two expected lines at the CB2A caption anchor. This checks that the heading appears above the image. These samples cover the renderer and the page controller. They do not measure how often each event writes a diary entry in ordinary play.

## Room menu dispatch

Run `game-room-menu-matrix` on local media. The packer checks the two navigation tables and both result tables in BOOT. The test drives the room menu through the 16 combinations of location, archive availability, storage availability and resident presence. It checks every selection, skips disabled rows in both directions, verifies wraparound, backs out of popups, compares the highlighted frames and dispatches the returned codes to the room controller. There are 104 selections in the full menu and 68 in the restricted menu.

The 16 reachable results include all four local friends commands. Neither table selects result 12. The test covers the handoff to the next owner. Actions inside those owners, including external meetings, need separate checks.

## Selecting the evening diary

Run `game-calendar-diary` against the packed tables. It checks the calendar filters, priority, word substitutions and fallback entries on 625 ordinary descriptors across all five companions. Scheduled events have separate conditions. Script selection uses the contact count and daily room state. The room writes the selected entry into the active diary bank before saving.

Each `game-*-diary-evening` case starts with a private first-day slot. Use the game calendar input to resume on day two, finish ten contacts, and save through the system menu. A second process receives only the six files in the new slot. At 19:00 it must recover the same entry, open the second page, turn to the previous day and back, then resume a room activity. Reading must leave the six files untouched. These checks cover one controlled day change per companion. Other dates and all possible diary messages have separate coverage.

## Meeting records in the evening diary

A successful card exchange now records the remote companion, player and nickname from fields 22, 1 and 21 of the received card. The local companion is restored from the adopted profile on load, including when a previous Windows release wrote zero for the sender. Loading leaves the received cards intact. A tagged zero identifies Toro and is distinct from an absent meeting. A second meeting keeps the old selection on draws 0 through 6 and replaces it on 7 through 9.

Run `game-card-diary` to check all 25 sender and recipient combinations. It compares diary text, descriptor selection and RNG state, then checks all ten repeat decisions for each pair. The `game-peer-card` local two-process exchange writes both slots through the system menu. The two fresh processes verify the saved fields against each received card and open the notebook. The linked route keeps the same cards through a cancelled gift, a completed gift and a word game. These are local process checks. Physical network loss on separate hosts is still open.

## Audio from profile creation to the first room activity

Run `game-audio-frame` with the packaged assets and a private empty save directory. The test continues the same title session through profile entry, character adoption, the first gift, the inventory and the return to autonomous activity. The game selects one of five midday banks. The test requires the inventory track between two starts of that same bank, the cue order of all eight bag events, and the original gains for confirmation and menu effects. It compares the queued samples and completion times on the silent sink. The platform mixer and an actual output device remain unverified.

## Single-byte KSC dispatch

BOOT reads a byte at 6B95C and sends the default entries to 6B9B8. The
native interpreter accepts 0x08 explicitly and continues without a stack
operation. The script-index check finds one such byte after a referenced
three-local prologue in each actor file. The next instruction reads local
zero. An isolated command and a spawned task test both paths through the
room dispatcher. Unregistered opcodes still fail, including 0x01. The
default entries on the map do not add active BOOT targets.

The single-local timer procedure uses 0x03 on the same default path. All
five scripts resume at the zero literal and set the timer base. The test
keeps an unrelated operand live over the literal and the timer update.

An explicit 0x00 takes the same one-byte default path. In the five actor
files all eight occurrences are alignment after a terminating 0x38. Tests
check that execution stops before either length of padding. Dispatch of
0x00 is exercised only by deliberately feeding it to the interpreter.

## Full actor script index

Run `ctest -C Release -R "^game-actor-script-index$"` in the configured build directory. The reader opens the five original scripts in the local DATA.BP. It validates reference boundaries and checks the published instruction, built-in and service histograms in [native-actor-scripts.json](native-actor-scripts.json). It also checks a digest of every ordered service site with its argument count and selector. The index contains counts and hashes only.

Across 528,619 decoded rows and 5,940 separate switch records there are 41,941 built-in sites. All 743 GAME calls use two arguments. The reader resolves the service literal only within a straight-line expression. The five scripts each use the same 66 selectors. A changed input, missing actor, shifted call site or unknown argument shape invalidates the result.

The HTML and README show direct room-dispatch comparisons separately from those counts. The three observed default opcodes include alignment bytes. Some services live in a different controller. For example, the room commits a dated page for GAME71, while the direct GAME41 comparison validates an inventory slot. Open a tile for its five per-actor counts and related tests. Static presence is separate from eligibility, execution and complete behavior.

## Two-note delivery and background music

Every outing gift test checks both accepted answers at the live delivery event. The current effects setting is submitted first. Four isolated replays cover the other levels after the voice ends. The queue checks cover port 59 ending at frame 49,224 and port 57 playing until frame 50,416. Each run validates both stereo channels, the last 1,192 frames, the mute setting, channel reuse and retirement at the sample boundary. Five characters and two answers yield ten live events and forty replays.

The audio frame test separately submits the same effect at all five settings while the guide music continues. It checks the music cursor and queue generation before, during and after each voice. Both checks use the null output.

Run `python -B tools/room_away_audio_reference.py <path-to-iso>` from the Windows source directory to reproduce the five PCM hashes directly from the two control sequences and source wave. The calculation uses rational interpolation and writes no audio files. It checks the signal submitted by the port. Mixing on a physical device remains unverified.

## A visitor compares two subjects

The third visit can now offer the fourth question. A visitor enters two subjects in separate editors, chooses a prompt and leaves the question with the companion. Separate copies of the saved question let the player choose either subject. A new process then delivers the chosen answer to the same visitor on the fourth visit. The checks inspect the question's owner, timestamp, both subjects and prompt before delivery, and all seven cleared fields afterwards.

The sixth prompt choice returns to the preceding menu. The fifth choice and the prompt timeout return to visitor identification. An unfinished draft holds the first row until the introduction closes. The completed retry uses the second row, while both the visit and contact counters advance only once. The test checks the 19 other rows after each save. These are local guest visits. No network connection is required.

## Music on the way out of the room

The last room transition used to replace a live music fade four updates after it began. The scheduled farewell now starts that fade with the closing wipe. The five characters each exercise three departures. All fifteen paths issue one request 40 updates before the ending score. The calendar transition test repeats the ordinary departure for Toro.

The audio frame check replays the handoff at all five music settings, both before and after the room loop wraps. Four ramps finish before the score and the zero setting is silent. The check compares both channels of every one of the 9,416,482 frames of the final song at each level, including the last sample, then checks that the track stops.

A second path uses System to save, then return to the title. The room hands off its final audio request before releasing the scene. The test checks the normal save leaves the room bank playing, compares its closing 39,730 frames with the source at the current cursor and checks nine quiet updates before bank 0 starts on update 37. The existing replacement test still checks inheritance of the muted setting. These observations use the null output only.

## Decorating the room with outing rewards

The Windows package used to carry 25 gift layouts. A reward could already be
in the bag when placing it hit a missing layout. The packer now reads all 170
gift records, their meshes and the permitted room positions from the local disc.
The catalogue test exercises 201 item and position combinations. Each must draw
with an isolated camera, survive a graph round trip and release the model when
stored. The test also checks 19 overlaps with calendar decorations.

The five outing gift checks follow two reward decisions per companion. Ten
placements and ten removals go through the bag and System save. The checks
read the six files in another process and compare the room images before and
after removing each item. One school reward can be curtain 61. In that case
Usagi stands to the right, with the entire curtain outside the camera view.
The live image must stay identical. A separate pair of wide views renders
the same two restored inventories over a shared depth-tested background.
Only the view to the left may change, inside the projected curtain bounds.

These checks cover room placement and storage. The full range of interactions,
alternate animation clips and reflective materials remains open.

## Using the bag away from home

The bag now follows the destination flag. Opening it on the roof offers three
actions in the game's order. Mark the item for exchange, discard it or cancel.
Only the home list has the two additional actions for putting an item in the
room or back in the bag. Declining a discard keeps the correct row selected
in both menus.

The inventory component checks the labels, both wrap directions, held input
and the two confirmation answers. Six separate Toro visits take two placed
souvenirs through each of the three outcomes. Cancelling leaves the model in
place. Marking it puts it back in the bag and discarding removes the row. Each
visit returns home, saves, reads the slot again and checks the result. These
are local actions. They do not exchange data with another player.

## Earning the full 24 days with Toro

`game-toro-earned-stay` follows a new profile through 25 launches of the
same headless Windows component. Day one adopts Toro from the title, meets
him, accepts his gift and saves through System. Each subsequent installation
receives only the preceding slot's six files. The driver checks their bytes
before launching and again in the previous directory after the new process
exits. It checks the executable digest after each run.

The driver supplies dates and controller input. Days 2 through 11 complete
39 lessons each and day 12 completes 41. Each lesson checks the soft keyboard,
its spelling and reading, the real answers and the dictionary row. That leaves
431 words, 432 contacts and four diary pages. The guest visit on day 13 brings
the count to 433. This route never writes an extension threshold or edits an
existing save.

On day 14 the game grants ten more days. The checks cover the first credits,
return to the room, the normal saves and reloads through day 22, the visit on
day 23 and the last day with its credits and illustration. A final cold
Continue opens the empty room with 431 words, 435 contacts and six diary
entries. The active day is cleared on leaving the finished slot. The separate
ending fixtures still cover both choices with controlled prerequisites.

This covers a scripted path through the native game components with controlled
dates. It does not measure continuous desktop play, elapsed wall time between
dates or unrestricted choices across every conversation.

## Motion cues with no sample

`game-audio-frame` follows the actor to five sound commands on the private
game data. ASC 309 produces one sampled effect on step 8. Four other commands
from ASC 309, 445, 444 and 39 have no bank entry. They reach the mixer at the
expected step and gain, leave the effect queue empty and keep the music
queue alive. This checks how a missing sample behaves in the game. It does
not measure a physical playback device.

## Placed items with two motions

The inventory loader now binds both motions of items 113, 114, 165 and 169.
The first track lasts 90 updates. The second runs for 19,000, 180,000,
175,000 or 165,000 updates respectively. The last sample belongs to the
current cycle. Each clock advances once after the scene has been drawn,
including the shadow redraw.

`game-gift-motion` checks twelve samples per item against direct draws
from the game data, including each endpoint and its neighbour. Removing
either track changes the picture. The same test closes the active stay,
checks the static item in the empty room and binds both tracks afresh.
The catalogue test covers the remaining items and their available clips.

## Clocks in the room

Three placed clocks read the current game time. Their minute hands use the
minute of the hour and their hour hands move in ten-minute steps. Clock 49
has a pendulum. Clock 44 starts a sequence at the top of the hour. Repeated
samples in that second restart it. A later hour can interrupt it.

`game-gift-clock` compares all 1,440 minute settings for all three models
and checks 5,117 draws in total against the original tracks. The checks
include one, three and twelve hourly movements, repeated endpoint samples
and the pendulum loop. They cover the visible movements. They do not prove
a sound cue at the top of the hour.

## Light emitted by the material

The room mesh loader keeps the RGB term at DVS material offset 16. The
lighting calculation adds it before clamping. The sign panels keep the
colour supplied by their script. No extra light source is created.

`game-room-emission` checks 20 face centres in a dark rig. They include
ten materials on nine gifts, five parts of the room and five unlit
controls. Each comparison covers an eight by eight area. The checks
exercise 1,280 pixels with the source material and texture values.

## Front and back faces

The native room renderer uses DVS flag 0x10 to disable back-face culling.
Flag 0x80 belongs to the environment path. The earlier renderer used it as
the two-sided switch. The first failing control used item 77.

`game-room-culling` checks both orientations of five double-sided and
four single-sided surfaces. It checks which triangles actually reach the
depth buffer as well as which colours appear on screen.

## Environment maps on room models

Room packaging retains the second texture in its own model archive. The
renderer uses the transformed normal for the second texture coordinates.
The pass has its own address modes and fixed blend weight. It adds the
reflection to the first colour and clamps each channel. Its shading uses
the viewer direction of the native room renderer.

`game-room-reflections` checks six views with 384 samples on two gifts and
the room. It covers rotation, filtering, repeat and clamp, and addition on
a lit surface. The 840 scene comparisons independently reconstruct colour
and depth from the accepted fragments on three different backgrounds.
These tests do not establish pixel parity with PSP lighting.

## Calling a companion in the room

A fresh press starts the ordinary contact. On admission, one update later,
the native room requests effect 5/0/4 with the source volume 128 and the
player's effects setting. A direction that opens the lesson editor follows
its own route. The checks for all five companions distinguish the ordinary
action from a lesson.

The title-to-room audio check holds Circle through the invitation and counts
one confirmation with gain 96 at the selected setting. The existing music
queue count stays at nine. It consumes PCM through the silent test sink.

## Ordering translucent geometry

The room collects deferred geometry across models. Within the same priority
it keeps submission order. A transparent surface still tests depth and does
not write it. Flag 0x20 in the blended pass adds source RGB scaled by alpha
to the existing colour. The other sampled surfaces use source over. The
environment pass follows its own base geometry. The home background cache
retains these layers alongside the previously drawn surfaces.

The stencil is built after the first four offsets. Only receiver geometry
runs through the second lighting pass. The four late surfaces in each of
models 63 to 65 then draw over the result. Across the 15 poses on these
models the late pass visibly changes RGB and preserves both depth and alpha.

The six material probes use normal and saturated backgrounds, occlusion,
and two successive depths. They cover 192 additive and 128 source-over
fragments, 32 control depth writes and 416 rejected fragments. Every
additive material in the sample has the depth mask set. Reverse subtraction,
all object registration offsets and exact GE rounding remain unverified.

## Interrupting a visitor introduction

Calling a companion during a guest introduction follows its own wait and
unwind. The event skips the action reset but still requests effect 5/0/4
through GAME73. The ordinary room contact and this event each have their
own admission point.

The visitor checks hold Circle for the delivery update, then release it.
All five companions must request exactly one confirmation on the following
update at source volume 128, with effects gain enabled. The mixer must
accept the request without occupying a character voice. Each actor has
three answers to a prepared question and a fourth visit with no question
prepared. The test uses the null output only.

## Ten-minute home music changes

A successful start in the home room arms the timer. The room keeps the
music group it selected on scene entry. If the controller is occupied at
the deadline, it retries three minutes from the observed time without
drawing a song. The next selection skips the current bank on a tie. This
reaches banks 8, 14, 17 and 24, which the first draw cannot select.

The headless check uses the real title, adoption, gift and first activity.
It opens the menu before the deadline, exits it and follows the old queue
until the final sample. At the default gain the old track takes 53 ticks
to fade, the incoming track receives its initial level and then 27 gain
updates. A new ten-minute interval starts at the actual handoff. A menu
press on that exact update comes after the selection. The test compares
both channels against the dry bank samples and checks all 84 combinations
of current bank and draw index across the four music groups. It advances
only its own calendar and null clock. Hardware timing remains unverified.

## Alternate draws inside a conversation

The roster checks run two draw policies. A separate set drives all
outcomes of six random switches through their original conversation
entries. The tests consume the packaged procedure and text, issue
actor commands and select answers with the normal buttons. Each trial
checks a direct return and one specific entry in the history ring.
A refusal followed by success on a different topic fails this test.

Toro contributes 5 draws times 2 replies. Robo, Usagi and Inu each
contribute 3 draws. Kaeru has 4 initial draws, 4 follow-up draws and
3 possible answers. That gives 67 direct returns with 58 answers.
These cases do not enumerate the rest of the script switches.

## Conditions inside a conversation

Robo's phone topic uses GAME36 to choose the next line. Tests with a
prepared contact cover all six room periods and the 24 applicable answer
paths. Four cases check a scripted refusal and a second selection. The
positive inputs combine a number and relationship flags explicitly. The
test of a received card checks the outcome before a relationship has
been registered.

Kaeru's test starts with the prior-visit flag set. Four earlier entries
from the day selector bring row 38 into reach. The test drives two
postures through actor commands. All 16 answer sequences in each posture
must result in the corresponding command pair at GAME23. The setup does
not count as a playthrough of the preceding days.

## Room save fields for five companions

The local script layout check follows GAME46 and GAME47 to the same
field builder in each of the five scripts. Each builder places its
version before 26 global references. The test verifies the exact order
against the field list in the native test.

For each companion, a second check assembles expected values directly
from the owners of the dictionary, rooms, inventory, calendar, contacts,
questions and histories. It compares all 26 fields on export. It then
restores an independently assembled graph and compares the 26 live
values. Each wrong-shaped field and an invalid version must be rejected
without changing the original state. These tests run in memory. The cold
save and restart scenarios exercise the disk path separately.

### A guest's phone number

Use Introductions to prepare the third question for a first-time visitor.
A visitor can use the numeric keypad and confirm the result, or decline to
answer. The local card stores the text in field 25 and records the question in
field 29. Declining writes NIL. The value stays in the player's save. There is
no dialing or external service.

Each of the five visitor-phone tests checks the pending question, opens two
copies of that save and follows both answers. The test enters an artificial
string with a leading zero and a hyphen through the editor. Each run compares
the other 99 cards and all 140 question fields, then reloads the six saved
files in a fresh process. The journal includes the card number and the
outcome. It omits the entered text.

### Correcting or cancelling the phone entry

The second answer on the review screen reopens an empty editor. Only
the replacement is stored. Cancelling the numeric keyboard and withdrawing
at the review screen take different paths. Both store an empty string in
the card and question. Declining the question before opening the keyboard
leaves NIL in the card. The visitor-phone-revise checks replay all three
editor paths from the same pending question for each companion and check the
stored type again after reopening the slot.

### Phone privacy in friend cards

Card exchange asks whether to include the profile phone number before
opening the Windows meeting channel. Left or Right changes the choice and
a fresh Enter sends the offer. Esc cancels. Each meeting starts with No.
The decision follows the two replies at ROBO 6A4AB. The Windows overlay is
a local rendering. For privacy, Windows omits the number from the outgoing
record when declined, instead of sending it for the receiver to remove.

The headless card check reads the default and selected options back from
the framebuffer. Two separate installations on loopback use different
choices, reload their notebooks and check that the original profiles still
have their own numbers. A third installation cancels while waiting.

### Robo uses a local guest's answer

The shared and private replies come from two branches of the same prepared
phone question. The guest is registered in the room. No test writes the
phone, eligibility flags or relationship into the saved card. Robo first
reports the visit through 1168F. The next ordinary contact uses dispatcher
5BDB8. A shared reply lets 35023 display the field 25 text from row 601 at
350DE. With the private reply, the predicate fails and the dispatcher tries
3A142. The test checks the visible message, the reply order, the pending
report and the usage counter after another save and restart on each branch.

The test controls the calendar at noon and initializes the normal random
generator for each contact. The two paths, including the initial adoption
and the pending question, use eight headless processes.

### Registering friend cards

A visitor's name can change. A second player may also use the same name.
The notebook looks for the 28-bit DOKO-ID in field 19 before considering an
unused row. Renaming a player clears the old alias and restarts the visit
count in that row. A new phone number, birthday or companion nickname keeps
the count. The comparison includes the highest ID bit. A tagged zero is
valid. Missing IDs are rejected.

The PSP takes the ID from a participant's hardware address. Windows creates
a random installation ID at `savedata/dokodemo-card-id.bin` when the player
chooses to send a card. It does not expose a hardware address. Keep this
file with that installation to retain its meeting identity. Moving just the
six files of a slot to another installation keeps the saved contacts and
uses the destination's meeting identity. Treat each installation as a
different participant. Two copies of the ID file share an identity. As with
the original 28-bit identifier, distinct installations can collide. An
unreadable or invalid ID file stops the exchange. Older builds that omit
the ID cannot register a new card.

ROBO 690AD and 691C0 distinguish the incoming fields from the receiving
notebook's flags, usage counters and relationship. The other four scripts
use the same layout. The game passes 600 words to GAME10 and 100 cards to
GAME11. BOOT 2DFE4 obtains the word count through 1B9D4. No card belongs
on a word tab, even when its flags share a bit with a learned word. The
card diary check compares the 30 fields, all 13 word tabs and all other
cards after edits. The linked test reopens the two notebooks after card
exchange, gift exchange and shiritori.

## Returning card partners

Use `game-peer-card-repeat` with the same private input as `game-peer-card`.
Two disposable installations exchange cards, reopen the peer from both slots
and meet again. The second invitation starts with sharing off. The sender who
previously opted in now withholds the number. The other sender chooses to
share it. Both readers must see row 601 once, with its previous installation
ID, two meetings, and the current phone field. The reader also compares the
transferred fields in both directions after each restart.

A separate run cancels at the sharing prompt before an ID exists. Four more
try a wrong header, an out-of-range value, an incomplete ID or a trailing
byte on a copy of the slot. Neither the channel nor a replacement ID is
allowed in these five cases. No public server or physical device is involved.

## Introducing someone from a card

The first visit now runs the recognition prompt, the five relationship
choices and the seven ways to address the player. The chosen form of
address belongs to the local player. The normal conversation records the
diary after the answers and then finishes the contact once. The channel
closes before the questions begin.

Use the five `game-*-friends-menu` checks to cover one relationship each.
They supply a registered partner at the handoff and press the buttons
through the script. Inu types an ending and Kaeru cancels its editor. The
test compares the card fields and checks the caller resumes. The separate
`game-peer-card` and `game-peer-card-repeat` tests use real loopback peers.
Both choose the first response and the first form of address. The repeat
must keep the relationship without asking the introductory questions
again. Neither exchange supplies a message from another player. The
interview currently returns before the collection award.

## Removing a friend

Open the friend notebook and select a name. The menu offers details,
removal and cancellation. A protected contact only offers details and
cancellation. Declining removal restores the command. Confirming it applies
event 30 to the selected card after the prompt closes. The holder of the
other card keeps a separate notebook.

`game-card-diary` checks the protected menu, changes to protection during
the close animation, removal on a sorted tab, related questions and the
word links in column 16. It checks all 30 fields on re-registration and
the unrelated groups and records. The checks include both ends of a full
notebook for all five companions.

`game-peer-card-removal` pairs two local installations and uses the real
friend list and System save. Both keep the card on the first attempt.
One then deletes the contact. Fresh processes inspect the different
notebooks. When they next exchange cards, the first player registers a
new friend and the other keeps the alias and increments the count.
These are independent Windows processes on loopback.

## Notebook gifts during a card exchange

A first meeting now continues from the choice of nickname to the gift
decision. The game checks the current bag and counts registered friends.
At 10, 30, 50 and 99 it checks the corresponding bit in the player's
notebook record. It records that bit before drawing a matching gift.
The catalogue has 170 entries. A matching condition group contributes
one candidate, so a later group can supply the selected item. Item text
uses the stored name. The announcement uses the chosen form of address.

Each companion's friends-menu check runs fourteen local script continuations.
Four deliver a gift and open the inventory at the new slot. Four restore the
records and reach an already claimed threshold again. The others cover
counts just below each threshold and an empty or full bag. These checks use
controlled cards and random draws at home. They do not require 99 peers.

## A friendship gift while away

When a first exchange reaches the gift threshold on an outing, the script
announces the item, requests a trip home in mode 3 and waits for the scene.
It then plays the receipt animation and opens the new item's slot. The
contact remains active until the inventory closes. The initial animation
flag is true in all five original scripts. A prior ordinary souvenir can
change it.

Each companion's friends-menu check chooses the available destination,
verifies its descriptor, then registers the tenth friend there. These
controlled script and actor checks cover five destinations, the initial
moves 261 and 263, the return message, the same gift name and slot and one
return to the contact. Toro waits for the inventory callback. The other
four use their scene transition to bind the home models. The check supplies
the scene acknowledgement and the received card locally.

## Returning card greetings

A returning player now receives a greeting instead of skipping straight to
the farewell. The same script looks up the stored local nickname and visit
count. Counts through ten and subsequent multiples of ten appear in the
two-choice greeting. Other counts use the short form. In the absence of an
incoming question or message, the script plays the closing line and waits
30 ticks. The diary draw follows this interaction.

In each companion's friends-menu check two cards have the same name but
different IDs. Both choices are tested after restoring visits 1, 9, 10 and
19. The greeting uses row 602, field 13. At the end of the interview the
only graph changes are the two timestamps and the visit count. At the end
of the parent contact, a farewell can also update usage and search marks.
The checks track that change separately using the spoken word.

The two-process checks cover repeat registration and returning to a player
who removed one side of the friendship. They use local peers with independent
saves. The directed question and rumor payloads are separate features.

## Opening and receiving a card

GAME61(0) opens the MEISHI screen before the phone question. The card
requests SE_SYS group 1, sequence 6 on this update. The request
is unscaled, with setting gains 0, 15, 45, 70 and 105. A change to the phone
choice leaves the sound alone. Once both peers approve, GAME53 opens
the received card and requests the effect again. The original routines
share the same entry in the sound player. GAME62 closes the card and
event 33 resumes the script.

A cancellation before receipt has only the first request. The effect check uses the null queue and a controlled
audio clock. It validates the 13,412 frames of wave 11 at 15,382 Hz, the
two PCM channels at all five settings, the final sample and the one-shot
channel. No audio device is opened.

## Single-note effects

The packer scans all six sound banks in their original sequence order.
It keeps all 282 single-note sequences, including 27 with a source level
of zero, and the two-note outing sound. The four missing motion keys remain
separate. A note with zero gain still occupies its channel for the duration
of the original sample.

The null-output check covers 14,150 scaled clips plus 75 menu renders.
It also reads 1,749 commands from the packaged motions. Their 527 available
key and volume pairs run at all five settings, including volumes between
the fixed test points. Group 4, sequence 5 now appears in all five actor
banks. Each motion uses volume 80 at its own source tick.
The test checks the five source timings and runs each note to completion
on the silent queue, separately from the other 71 catalogue cues.
These are sample and channel tests. A playable note
alone says nothing about when a scene requests it.

The gift wheel also adds 52 motion tracks with 687 key components across
four actors. The curve test checks five intermediate samples in each of
the 531 new intervals, bringing its total to 521,105.

The 283 records exclude the two multi-note sequences below and fourteen
stop-only commands. The stand-alone stops need separate checks.

## Questions for a specific friend

With at least one friend on file, choose the second recipient option in the
introduction menu. The notebook picker hands its selected row back to the
script. The question can end with a preset or compare two names. Each
completed question stores the target, game minute and typed fields. The
test picks the second card in descending order, so accepting the default
card by mistake would address the wrong friend.

All five companions exercised both forms with the keyboard, including
three edits and two visits per actor. The test restores the dictionary
and question tables, picks the same friend again and leaves without
editing. It checks all 140 question fields and both contacts after the
normal farewell. This covers preparation and in-memory restoration.
Delivery at a subsequent card meeting is a separate step.

## Birthday, phone and relationship requests

Each of the five introduction menus can now address those three requests
to either of two contacts. Repeating the same request refreshes its time
in the existing row. The filter excludes completed replies and checks
the recipient as well as the request flags. A phone request contains
no number.

The test covers 30 new requests and 30 repeats, with a restore between
visits. It checks every question field and the flags on the selected
friend. An independent fixture supplies two earlier replies so the
script can consume one before the menu opens and show the other inside
it. Both declining and asking again are exercised. That fixture does
not measure delivery between processes.

## Two-port effects in the word game

The two remaining multi-note SYS sequences use the CComCap player's
unscaled argument of 128. For sequence 1, the second port starts at
frame 3,925. Both ports repeat the marked portion of a single source
wave. Their separate stop commands fall on frames 70,075 and 73,162.
The timeline ends on frame 76,249. In sequence 3 the ports start
together at two pitches and end at frames 16,660 and 33,320.

Run `python -B tools/room_cap_audio_reference.py path/to/game.iso`
to derive the ten reference buffers from the source bank. The C++
voice test compares stereo samples at all five settings and checks the
queue at the end of each cue. The new data belongs to a separate file.
The 283 earlier note records are unchanged.

These timings describe the digital player. The test does not exercise
the on-screen word exchange or verify a physical audio device.

## A second record for card meetings

The local Windows channel can exchange an additional record after the
receiver validates the first card. This lets a sender choose a question
for the actual peer. Extended offers have their own message type. A
peer using the older protocol cannot be mistaken for a recipient of
the second record. Both records have to pass validation before either
side sends its receipt. A local change waits for both ready messages and
for the channel to flush the outgoing one.

The record-stage test uses two in-memory endpoints. It checks ordinary
and extended completion, rejects malformed or reordered records and
exercises interrupted transfers. Separate loopback checks cover discovery
and the existing card, gift and word games. These checks do not guarantee
simultaneous disk writes or connectivity across physical machines.

## Questions across card meetings

The first meeting creates two contacts. In the introduction menu, each
player can address a question to the other. The second meeting delivers
both questions. After the interviews, each player can save a reply. The
third meeting returns those replies and clears both pending rows.

The sender looks up the peer's installation ID before choosing a question.
The recipient stores its own contact row and game minute. A missing or
unknown contact receives an empty record. Neither a request for a phone
number nor its answer can carry digits. Only the current card disclosure
choice can include a phone number.

The `game-peer-mail` test uses two independent installations on loopback.
It prepares a custom question and a comparison with the editors, follows
the visible questions and responses, and checks the 140 saved fields
after a restart on each side at each of four stages. Both participants
need a version with the extended card record. This local protocol does
not authenticate a remote player or test a physical network link.

## Word game sound timing

In Shiritori, accepting a word queues the slot sound. The count follows
the displayed word, with 30 extra updates for an answer to the local
player's previous word. A pass has a slot sound but no count. The turn
passes to the next seat even on the thirtieth word.

The test covers a loss and cancellation through the room and the digital
sound player. It also checks 31 and 62 words, invalid replies, a blocked
send and a disconnect with a controlled channel. In this Windows view the
word appears in one update. The original delivery animation and physical
speaker timing are outside this comparison.

## Birthday, phone and relationship answers

The paired script test starts with the first meeting, then uses a new
request and a new reply on successive visits. Each of five companion
pairs completes 23 meetings and 11 reports. The test checks the date
previews, four combinations of phone sharing and interview answers and
four replies about relationships. The last reply includes a highlighted
name. The test also checks the empty rows after the reports.

This component drives both script controllers with an in-memory exchange.
The separate loopback test covers the custom and comparison questions
with saves and cold restarts.

## Stand-alone port stops

The six sound banks contain fourteen one-command sequences that stop a port.
Each new sequence starts with an empty list of ports. A stop on that list
succeeds without starting a voice. It must leave an unrelated note playing
even if that note happens to use the same port number.

The packer checks the original port allocation and stores these records
alongside the two timed sequences in `room-ports.bin` (RSP2). The native
reader also accepts old RSP1 files for the two timed sequences alone.
`game-effect-voices` sends the fourteen requests at five SE settings with
both volume modes. The test checks nine parallel voices, including a note
using port 73 and the timed sequence. It checks pause, resume, playback
position, completion and sample buffers under the null sink.

These are catalogue checks. An entry in a bank does not demonstrate that
a normal room event requests it.

## A new companion after the last day

The linked ending test follows Continue back to the title for each of Toro's two departures. It chooses the new companion row, accepts the prompt and finishes the new profile. One branch welcomes a second Toro, the other welcomes Robo. The old six-file slot remains intact until System save. The new first day has its own diary page and nickname. Reading that save also returns the original nickname and sender index 0 from GAME75.

GAME20 fields 8 and 9 now read that sender on adoption and restore. The room script presents the greeting questions before the first normal contact. The script test runs all five introductions with and without a previous resident. In each of the ten cases it proceeds through the gift, diary request and three lessons. A previous name occurs three times in the first lesson's memo. A fresh stay instead gets its ordinary memo on lesson two. Neither repeats in lesson three.

## A conversation that crosses midnight

Run the five tests matching `-midnight-contact$`. Each starts with a new first-day System save. The first copy crosses into day two. The second keeps the same room and changes the day counter in memory to 12 to exercise the approach to the penultimate day. The test clock advances after Circle, while the companion is approaching and before the first topic. The machine clock is unchanged.

The accepted conversation keeps its original day until it finishes. Its return registers the calendar change before the 60-tick wait for the next activity. The penultimate event runs once and gives back control. A fresh Circle then starts a second conversation before a new activity. Ten crossings yielded ten diary timer resets, five scheduled returns and 28 answers to those scheduled questions. Each test reopens both saves and checks that the reset and scheduled scene do not run again. The ordinary morning and sleep tests use their own saves.

## Continue with a save from a later time

The title compares the clock when the second slot read completes. An earlier time or the same timestamp leaves both menu rows available. Choosing Continue opens a five-line notice from BOOT. A new confirmation closes it with Continue still selected. New companion still opens the replacement prompt. Both wide panels use the center of the display. Profile confirmation retains its original offset.

Run `game-title-clock` with a completed local stay. The test holds the opener, tries directions and Cancel, checks 2,528 fully opaque glyph pixels, declines replacement and reaches the carousel. It also advances the calendar by a single game tick, changes the time during the second read and verifies that the accepted result holds until the next media query. A later Continue enters the empty room. The six files and timestamps are checked up to entry. Test dates are supplied directly to the game.

## Ordinary topics after a card exchange

A recent partner gets a chance to enter the ordinary conversation after
earlier scheduled and penultimate-day choices. The room reads the current
card each time. Removing it also cancels this opportunity. A deferred
question from the card takes priority over a random partner topic.

The room script test prepares two local card owners for each companion.
It supplies each eligible rank separately, plays the source procedure
and checks its return. The five lists contain 48, 40, 33, 31 and 30
topics. The 20-entry history belongs to this selector. It survives a
save round trip independently of the ordinary list. Seven additional
cases remove the phone number, keep the pending partner on refusal
and allow the ordinary selection to continue. Toro also checks the
next selection and the generator state against a control.

For each companion the test forgets a former contact, receives the same
visitor again with an outstanding question and obtains a response at
the next ordinary contact. Four later reports per companion include
the phone disclosure choice and an empty entry. These are controlled
script and card tests. The four alternate companions use the shared
partner selector directly. They do not prove all five controllers have
taken those choices in ordinary play.

## Room camera after a previous stay

When an earlier companion has left a letter the right shoulder button
(R on the keyboard) toggles the home camera between the wide view and
the moving actor. This follows the GAME80 branch. The input gate uses a
new press in the free room. It consumes no menu navigation. An ordinary
contact resets the scripted mode.

The linked Toro ending test loads two copies of each room in memory. An
uninterrupted hold changes the camera once, and two copies return to the
same visible RGB surface after the second press. Tests include a menu
press held through close and a complete contact followed by another
toggle. The original newly adopted Toro has no previous resident and
keeps the same view. The two replacement rooms use Toro and Robo. Their
System saves remain byte-identical throughout the camera checks. This
tests the controller mask. It makes no claim about physical controllers.

## Shiritori points and trophies

A completed two-player word chain awards both players the number of
accepted words. The winner also receives two points. The room applies
the result once, after the peer confirms the outcome. Disconnect,
cancellation and rejected moves leave the previous rank unchanged.
Tests include a refused acknowledgement, pending transmission and a
failed model load followed by a retry.

The award owner clamps at 1,000. The six thresholds are 20, 50, 100,
250, 500 and 1,000. Tests check the rank row, date, mesh and placement
for models 202 through 197, including a deferred attachment away from
home. All five companions start action 288 once on promotion and return
to ordinary activity. Two private loopback players start at 19 points.
They cross the first threshold, save through System and read back their
own trophy fields. The linked route keeps its actual starting points.

The Windows exchange commits the rank and score together. Intermediate
multiplayer reports, learning from an opponent, and original timing
between the two writes remain outside the check.

## Two-player Shiritori sound

Each Windows room uses its own companion bank. A change of seat requests
system 0/6. An eliminated player requests the unscaled actor 4/10
sequence. The paired test checks both queues, repeat frames, acceptance
and pass acknowledgements. All five banks and five effects levels go
through the null device. This checks generated PCM and cue timing only.

## First free contact after registration

In the two-room Toro check, both players finish the interview, reopen
the card in the notebook and save. In the same running room each then
presses Circle after the controller returns. Each conversation uses
89A8A, displays the other participant's name and resumes an autonomous
action. Neither conversation issues a second save. A clean process
reopens each notebook from its six files. The two processes communicate
over loopback. A remote host and the PSP network are untested.

## Participants in the word game

Two rooms draw the seat ring from the owner's SHIRITORI.CB2A, indexed
textures and seat tables. Both roles check the local player name and
nickname, a turn change in each direction and the final one-seat view.
Both seats display the player name, companion nickname and character
from their own side of the match. The far seat comes from the remote
player in the current connection.

GAME76 starts the smoke clip. After 55 updates the ring contracts to
one player and submits the removal cue once. The result remains for
90 updates. The in-memory test measures both rooms, the local labels,
the opposite seat, cancellation and a broken connection. The null
mixer checks actor 4/5 in all five banks at all five settings. These
are tests of the Windows peer implementation and the supplied clips.
Original wireless sessions and eight-seat rendering were not tested.

## Long word chains

The two 30-field records in each script hold word data. After accepting
a word the script tests how many players remain, then starts another
turn. The Windows match now keeps the shared history until a player
runs out of eligible words and the peer confirms that pass. Nothing
changes on the wire. An older client can disconnect at its old limit.
An unconfirmed match earns no points.

Two controlled pairs complete 31 and 62 words. The first pair scores
33 and 31, the second 62 and 64. Each checks local ownership, count,
turn cues, a delayed 31st transmission and a delayed final acknowledgement.
Two more tests repeat the first spelling or reading after 30 moves.
Both reject the replay and leave the score alone. The room tests cover
the shorter user-visible exchanges separately.

## Gift exchange in two rooms

Both rooms use the sector order agreed for this exchange. With two
players the source shift is one. An offer from seat zero lands on one
after 232 updates. From one it lands on zero after 239. The room waits
for event 36 and the KSC presentation before delivering the item.
Cancellation before approval does not start the wheel.

The local packer reads PRESENT, the wheel tables and the camera and
pose for the foreground companion. Each companion has a test on both
sides of a completed exchange. One side offers slot three and receives
the gift in an empty slot zero. Two separate room processes then check
the order of approval, the stop and delivery. A clean process reads
each saved bag after success or cancellation. The two-player gift
channel does not include participant names or a portrait. The separate
GAME67 item viewer is outside this check.

### Alternate paths in the five ordinary conversation lists

The **Sweep** column follows the actual pauses in all 3,118 starting entries. For each
entry the test starts a clean contact and replays the prefix that reached a choice.
It tries every observed menu label and a timeout, submits and cancels in each editor,
and follows calls and draws. The original three-position sample of large indirect
draws left 207,451 untried values. The test now enumerates every value at each
observed choice. One choice can belong to many larger decision trees.

| Companion | Starts | Replays | Direct returns | After retry | Protected exits |
|---|---:|---:|---:|---:|---:|
| Toro | 1,057 | 135,481 | 134,826 | 655 | 0 |
| Robo | 512 | 90,233 | 89,900 | 333 | 0 |
| Usagi | 490 | 43,809 | 43,807 | 0 | 2 |
| Inu | 512 | 38,392 | 38,361 | 31 | 0 |
| Kaeru | 547 | 52,925 | 52,160 | 765 | 0 |
| **Total** | **3,118** | **360,840** | **359,054** | **1,784** | **2** |

All 407,031 planned choices were exercised. The test records the direct instructions
separately so unseen branches remain visible.

| Kind | Direct sites reached | Alternatives reached |
|---|---:|---:|
| Ask | 2,060 / 3,088 | 4,407 / 6,559 |
| Random draw | 433 / 547 | 1,777 / 2,240 |
| Phrase | 801 / 1,264 | 5,585 / 8,824 |
| Dynamic call | 14 / 28 | 42 / 84 |

Toro and Robo now read the value of the current speech ending at the opening
comparison. Robo can select the preset, edit it, or time out with a nil value,
then resume the subject on a later visit and choose the default. This changes
the number of alternate paths for Robo and the calendar branches for Toro.

When Usagi times out before a word choice in `3EA2A`, both subsequent answers
can reach a protected transfer in the original script. Windows unwinds this contact
at `3EBD6` or `3EC84`. The test checks the entire serialized word table and the
start of the next conversation. The two paths exclude an ordinary farewell.
This handles these two call sites only. Other selections, dates and previous
vocabulary can reach different instructions.

### Player names in Shiritori

The Windows game reads the player name, companion nickname and character
number from fields 1, 21 and 22 of the meeting card. The word game sends
only those three values after both rooms confirm the protocol version and
opposite seats. A previous client cannot start this version of the match.
The channel must finish sending the local descriptor before play.

The two-room board test draws player labels and portraits for all five
companions. It also checks nine invalid introductions and twenty invalid
name records, plus backpressure, disconnection and a fresh match.
The loopback tests use two local processes. Separate computers and the
original handheld network protocol are outside these tests.

### Four ordinary stays through Continue

The **Stay** column follows the original 24-day Toro test and four new
14-day routes. On the other four routes a new profile meets the companion
and receives the first gift. The test visits on consecutive game dates
and chooses System save on each of days 1 to 13. Each fresh installation
gets just the preceding slot's six files. The first diary page, profile
and inventory must still match after the visit, the farewell and Continue.

| Companion | Day 13 answers | Farewell answers | Processes | Files copied |
|---|---:|---:|---:|---:|
| Robo | 5 | 2 | 15 | 84 |
| Usagi | 12 | 1 | 15 | 84 |
| Inu | 5 | 1 | 15 | 84 |
| Kaeru | 2 | 0 | 15 | 84 |

The day 13 visit checks both actors and the return to autonomous play.
The automatic save on day 14 precedes 166 credits rows over 6,690 updates.
The fifteenth process opens the departed room and word memo before returning
to the title. These are controlled, headless Windows runs. The test supplies
the game date and drives input. It leaves the system clock alone.
Each route follows one set of answers.

### Choosing a gift and viewing the result

GAME67 opens the gift tab before the channel starts. Switch to stored
items, select a gift and confirm. Event 35 carries the offered slot back
to the waiting script. The item stays in the bag until both players
approve. After the wheel stops and the exchange commits, the same
viewer focuses the slot that actually received the item. Players may
browse the list. Closing it returns -1 through event 35.

The component cases exercise both seats with all five companions and two
additional receipts while the first slot is occupied. These include an
offer from slot 3 that appears in slot 1 after the swap. Each successful
loopback participant held the receipt for 96 updates. The other three
cases ended without a receipt. A cold read checks all 170 slots after
each outcome. The Windows gift route still excludes placed items. It does
not exchange a personal card or add a partner diary entry.

### Received cards

The MEISHI viewer reads the controls and indexed textures from the
owner's image. The preview has no remote fields. Both players must approve
before the room shows the newly registered row. Event 32 finishes the
opening. After event 33, the companion resumes the interview with the
current friendship history.

In five headless checks two local Toro processes complete nine exchanges.
The 18 individual receipts include new contacts, repeat visits, a one-sided
deletion followed by a new introduction, and three meetings with mail.
For each receipt the test reconstructs the portrait and four displayed
fields at frames 4 and 9 using the stored row and authored layout.
These 36 comparisons use the Windows software renderer.
The separate Windows approval panel remains. Original participant
movement between seats and handheld network timing remain open.

### Extended stays with all five companions

The Stay column checks a 24-day route for each companion. The four
additional runs each include 431 successful lessons and 435 contacts.
In each run 25 processes exchange only the six files in the local slot.
The test checks the diary on the way, the final two days, credits and a
cold Continue into the empty room with the 431 words still present.

The driver supplies dates and choices. It uses each companion's ordinary
contact records to earn the extension. These are headless tests.
The shorter 14-day stays remain separate checks.

## Temporary files during long visits

The 14-day and 24-day tests keep two temporary installations at a time. The previous installation stays available while a new process loads its own copy of all six files, writes a new slot and checks the previous slot again. The following visit releases the oldest copy. The test only links immutable assets. On a normal exit or a Python exception it releases both temporary directories. The cleanup regression interrupts a 25-visit sequence and checks that an unrelated directory and the original media remain intact.

## Reuse the space occupied by temporary room tests

Room checks create each private installation when they need it. A session, reload or independent branch keeps at most two installations, even when it also runs across midnight. An independent midnight branch keeps a copy of the six initial files and compares it with the original first-day save before the older directories are released. The tests still run fresh processes and check the complete transfers. The output files and immutable game inputs have separate owners.

### Opening the room menu

GAME78 stores a per-room permission. The script index test checks all 15
calls against the locally supplied programs. Each actor disables Right at
startup, then enables it after GAME6 on both the occupied and departed
paths. Right takes priority over Circle only when enabled. The input gate
keeps button history when a scene changes permission. Disabling it does
not cancel an already selected notebook.

The gate test covers a held Right, independent rooms, a simultaneous
Circle, a pending notebook and the empty room. The menu matrix separately
exercises 172 selections in 16 contexts.

### Two gifts on one surface

The catalogue check exercises six shared locations in both placement
orders. The first object keeps its model handle and parent while the
widths and three gaps determine two new offsets. The test removes the
second gift, checks that the first moved on screen and compares it with a
fresh model reconstructed from the stored rows. All twelve comparisons
use the Windows renderer. They do not measure handheld pixel parity.

### Current and former profile fields

The five scripts read eleven GAME20 fields when building the profile
table. The native reader keeps the adopted player, nickname, birthday,
adoption time, gender, phone and blood group apart from the previous
player, previous nickname, previous companion and farewell flag. A sender
with actor number zero is valid. The previous player name has a separate
presence check.

The room test compares 330 reads across five profiles, their saved copies
and replacement adoptions. It also checks the independent missing fields,
the reset on adoption and an invalid index. The shorter stay and ending
checks exercise each companion's farewell handling.

## Two questions about the adoption date

Two ordinary conversations used the integer path for a calendar value. Both now use the same adoption clock as scheduled events. On a controlled room clock the two topics defer at 23:59 on day two, then show day 3 at 00:00 and 23:59. The tests also check days 5 and 12, the choices after the message and the return to play.

### Card participants

The Windows card exchange opens after the phone decision. Matching reads
the owner, nickname and actor from the three fields shared with Shiritori.
For cards, the existing installation ID locates the local participant by
field 3. Seat order comes from the connection. The other seat supplies
the ID checked against the received notebook entry. The four suspended
card locals are bound before GAME53 continues. A change of seats during
the exchange or a peer with the same ID prevents a commit.

All five script layouts check the matching table, participant loop and ID
reference. Ten two-seat permutations exercise all five actors, actor and
ID zero, both orders and the largest 28-bit ID. Sixty missing-row reads
clear the four identity fields and publish a numeric zero status. These
are two-player Windows connections tested over loopback. The original
eight-way radio service and movement in the waiting area remain open.
Neither the gift nor the word protocol adds an installation ID.

## Initial dictionary import

Before any saying search changes a word, `game-room-vocabulary` compares the
Windows dictionary with the five original DIC members mounted from DATA.BP.
It checks all 162 starting words per companion, including field presence,
signed integer values and all three text fields. Across five imports that
covers 12,960 numeric and 2,430 string fields. The profile keeps its own
rows at 0 and 600. Rows 163 through 599 remain free for lessons. This
checks the data consumed by the Windows GAME48 client. It does not measure
the PSP lifetime of the import buffer.

## Action handoff and word readings

The room input test follows GAME0 and GAME3 across four transitions to a
scheduled action with 0, 1, 7 and 60 busy polls. A stale completion cannot
release the new action. A fresh completion returns control through the
normal return phase.

The reading editor test covers the 83 katakana positions, 52 full-width
letters and ten full-width digits from 14E44. It also checks leading marks
and the callback arguments for a reading that needs word registration.
The unusual signed full-width digit result at 14E9C is discarded by
15054. Full-width lower-case letters use the same subtraction as capitals.
These observations cover the editor client of the GAME39 converter.

## Windows meeting places

The private loopback test now opens both sides of each of the twelve
(mode, venue) combinations. Each side waits for its partner and checks
the entire 2,048-byte message it received against the other side's payload.
One endpoint then observes the disconnect. Two further pairs intentionally
disagree about the venue or the activity. All four of those participants
remain in discovery. The run log checks the reported mode, venue, peer
number and received length for each case.

This covers the two-person Windows matching path on one machine.
Discovery between different computers and PSP wireless play remain unverified.

## Dispatch in direct conversation returns

A test can count instruction IDs in one conversation. The running room does
not attach this observer. It stores no arguments or dialogue text. Each
sweep starts a new observer on the untouched dispatcher before the contact.
It merges a set only when the first attempt returned through the source and
the requested branch, caller history and speech checks passed. The two
handled Usagi transfers and the 1,784 retries do not contribute any IDs.
The independent checks of a subsequent contact also run outside the count.

Across 359,054 direct returns the five sweeps reach 66 distinct opcodes,
13 built-ins and three GAME IDs. The five individual opcode totals are
65, 65, 64, 64 and 63. All five reach GAME21 and GAME22. The Toro sample
also reaches GAME23. Each actor's sorted lists must match the regression
expectation and refer to IDs actually indexed in that actor's script.

Counts describe execution in this set of conversations. Other commands run
in the intro, outings, the editor, meetings, departures and native room
controllers. Observing an opcode does not establish all operand cases.

## Invitation dispatch

All five companions exercised two home invitations each, with refusal, input cancellation and acceptance. All 30 cases dispatched GAME22. The ten acceptances also dispatched GAME6, 7, 21, 28, 36 and 40. Only the two accepted Toro invitations used GAME12 here. The other four companions entered the destination through their own controller.

## Souvenir script dispatch

The souvenir tests distinguish 32 deliveries from a cancelled lesson and a full bag. GAME27, 37, 41, 44, 45 and 73 occurred on each delivery and neither refusal. The host and visitor took turns, the received slot opened once and the room resumed. Only Toro dispatched GAME12 in this path. Each list describes distinct services per case, without inferring the call count.

## Friend menu dispatch

The five companions opened the recipient list and switched the title before and after restoring two questions. Each local meeting script reached GAME49 and GAME68 only after choosing a venue, across 60 tickets. The 25 preflight refusals and 15 cancelled venue lists used neither command. No remote peer is inferred from these local tickets.

## Menu mode at departure

The day 14 departure and day 24 departure change the profile menu word from one to zero before the screen closes. Each of the five extended day 14 scenes skips that write. The reader checks the actual restriction count, event, saved profile field and order through the credits. A separate calendar test also exercises a day 14 departure.

## Leaving home during an activity

The outing driver starts the actual home activity 395 during an early period. It follows the actor lock and interruption fields, consumes a single GAME26 request and waits through 61 busy updates before release. The actor turns the lit lamp off with command 154 before departure 174. The return script requests 153 between 176 and 157 on this trip. The original daylight case still returns without 153. The controlled setup leaves the probability of spontaneous selection unmeasured.

## Full ranges at observed conversation choices

The test holds a single prefix for each newly reached choice and advances through all its results in order. The 2,611 selectors with more than 16 results supplied 215,610 distinct site and value pairs. The largest exposed 20,001 results. Across 3,118 starting entries, 360,840 contacts exercised all 407,031 observed choices. Each recorded result needs a return through the dispatcher. The direct instruction totals are unchanged. Replaying a witness per choice still leaves alternative states and combinations open.

## Question after three unavailable topics

After three unavailable topics the dispatcher asks about a word. The packer now checks all four missing 58-byte handlers and eight filters in the owner's game data. Two ordered passes through the five lists consumed 6,236 entries in 6,164 contacts. Each companion kept its state across both passes. Five contacts reached the retry question. The test checked 5,736 expired topics and restored the 404-byte selection history 185 times around wraparound.

Fifteen additional controlled questions used a built-in word, a lesson and an empty filter that selects the player. Selected prior-contact flags are fixtures in those cases. A normal desktop session and loading an entire slot after so many contacts are separate checks.

## Which activities can follow another in the same scene

The five scene jobs compare every activity row with an independent analysis of the owner's KSC and ASC files. The check decodes 6,470 original command records and compares all 4,257 packaged controls with their source words. It follows ASC transfers, including cycles. Starting with an idle actor and no previous activity, it allows every posture and previous-activity assignment from each eligible command. It ignores timing, weight, mood, television state and correlations. This gives an upper bound for autonomous choices in a fixed scene.

The native walk matched that bound row for row. Across the 100 actor and scene combinations, 7,124 rows were linked to actual actor states under controlled selector inputs. Away from home, 95 rows require a seated actor. Command 309 already requires that pose and cannot produce the first one from idle. Another 99 rows in scenes 7, 13, 14 and 15 require previous-activity values with no producer in this loop. These 194 rows still have separate filter and motion tests. Starting a visit in another pose, player interruptions and outside events are beyond the bound.

## Dialogue after 18 lessons

The initial and taught sweeps each start from the same 3,118 entries. Across the five companions 90 free lessons and 410 answers opened 575 additional question sites and 1,172 additional choices. The union covers 2,635 of 3,088 question sites and 5,579 of 6,559 response edges. The taught runs also reached 933 phrase sites, 466 random sites and 26 call sites. Of 282,699 taught paths, 281,934 returned directly, 763 used a retry and two followed the Usagi recovery handler. The remaining 453 question sites and other combinations are open.

## Three hours on the room clock

Each companion plays through 180 successive contacts at one-minute intervals on a controlled game clock, then continues with one contact in a new process using only the six save files. Each of the five histories kept 99 of 100 cells after that next contact. The runs also include ten cancelled lessons and thirteen automatic returns. When the light changes at minute 818, Usagi and Kaeru finish an activity at frames 1,840 and 1,817 of the wait. The test deadline now allows both transitions to finish. Game timing is unchanged.

## Two words per learned subtype

Each companion learns two words for each of 81 distinct category and subtype combinations found across 633 lesson paths. The 162 registrations and 822 answers per companion come from the lesson editor. This third sweep reaches 2,812 direct question sites. It adds 180 sites to the previous two profiles, which include three sites absent from this one. Counting each script location once across all three profiles gives 2,815 of 3,088 questions and 5,958 of 6,559 response edges. Of the 356,301 paths in the third sweep, 355,126 returned directly, 1,173 used a retry and two followed the Usagi recovery handler. The other 273 questions and 601 response edges remain open.

## Answer history across six dictionaries

Three further sweeps use traits taught by repeating a lesson, five distinct preferences for each of the 81 learned subtypes, and both together. The game reverses seven pairs of replies for disliked words. Lessons follow that order and check which property changed. The new sweeps add 118, 46 and 4 questions. Across the six dictionaries, all labels of 2,983 of 3,088 questions led to a direct return on at least one path. That covers 6,333 of 6,559 response edges. A second attempt at one Usagi answer follows an accepted word instead of a timeout. The two protected transfers after a skipped entry are still counted separately. The test reads the original question positions and label counts from the local game and publishes only status bits by companion and ordinal. Changes of location, earlier conversations and other vocabulary states can expose different questions.

## Questions on a return visit

The five Revisit tests follow 528,716 paths with additional word roles and 73,076 focused replays. They keep each resident through two passes of the ordinary list, draw from the live history and resume 40 pending contacts after lessons. A second word can be supplied within the same contact. Separate cases use a later date, an evening speech change, an interview that discloses two fields, the other player profile and two sets of 20 first-day callbacks. These comparisons add 104 question sites and 224 reply choices to the six dictionary tests. In all, 3,087 of 3,088 questions and 6,557 of 6,559 labels have a witnessed direct return. The skipped question in Toro entry 973 remains in the total. The checks do not enumerate every conversation or combination of game states.

### Ordinary question counts by companion

| Companion | Asked at least once | Labels with a direct return |
| --- | ---: | ---: |
| Toro | 1,200 / 1,201 | 2,424 / 2,426 |
| Robo | 532 / 532 | 1,228 / 1,228 |
| Usagi | 512 / 512 | 1,119 / 1,119 |
| Inu | 377 / 377 | 808 / 808 |
| Kaeru | 466 / 466 | 978 / 978 |

Each row counts questions inside ordinary entry procedures, in original list order. Helper prompts and timeouts do not add labels. Distinct visits to the same instruction count once. A direct answer means that selecting the label returned through its own procedure before another fallback attempt. For the joined totals the two suites must belong to the same current run.

In Toro entry 973 (zero-based), the call at 1E58C tests flag 83 and sets it if clear. The next check at 1E597 therefore takes the branch at 1E59D. On both visits the first live question was 1E765. The test read flag 83 as clear before the first selection and set before the second. It was set at both questions. The two labels at 1E5E3 have no recorded direct answer.

Run `ctest -C Release -R "^game-(toro|robo|usagi|inu|kaeru)-roster-(sweep|revisit)$" --output-on-failure` in the configured headless test build. The report uses counts, per-question flags and a numeric receipt digest. Script text, addresses from the personal dictionary and player entries stay local.

## An interactive map of ordinary questions

Select Questions on the offline map for one square per question. Starting words, lessons and additional situations have different colors. The starting dictionary and five taught dictionaries contribute before the focused repeats. Arrow keys move the selection, and Find unanswered visits questions with no direct reply. The counts come from the current Sweep and Revisit test records together. The section stays hidden when those records are incomplete or out of date.

## Instruction coverage in resident conversations

The Procedures panel groups commands by the original procedure that contains them. Each actor has a separate address space. The native tests report locations only for a selection that returned without retry. A shared helper can be reached from several topics. Each visited command contributes once to the total, even if the tests reached it in different ways.

The Sweep and Revisit tests use multiple dictionaries and histories. The Conditions test checks a local interview, a remembered conversation, day five and the boundaries of two seasons. Its controls check that an ineligible topic still defers. The panel separates all procedures from those listed as ordinary topics. An unvisited procedure may run in another game mode or have a separate Windows controller. A fully visited procedure can still have an untested branch combination.

## Lessons and calendar dialogue

The five tables contain 626 references to 612 different procedures. The calendar tests check both the order of the references and that the native dispatcher actually entered the selected procedure. Two passes use the starting vocabulary. The third follows lessons about two people and an activity, then an in-game card interview. It runs each callback from a copy of the resulting state.

Five Toro procedures and one Usagi procedure declined on both initial passes. All six returned after the lessons and interview. One additional Toro procedure both returned and declined on the initial passes. Use Calendar events in the Procedures panel to select these groups. These tests invoke calendar procedures directly. They do not prove every possible date selects the right event during free play.

## Script overview in the README

The README plots each question in roster order and each procedure in script order. Colors on the question grid show the first test group with an observed answer. Colors on the procedure grid distinguish full and partial instruction visits, unvisited loaded code and procedures outside this runner. The interactive report uses the same counters. Neither grid changes the implementation badge. Unverified or stale runs do not supply tiles.

## The question skipped on both visits

The gold cell marks question 1,130 in Toro's ordinary list. On two visits to entry 973 the command trace went through the same condition. The first call set flag 83, the second used its previous value. Both took the jump to the following question and both returned. The verifier checks the actual commands and destinations in the local script. It does not award either answer, or rule out other ways to reach the prompt.

## The visitor who taught the word

A guest can accept the offer to teach a word on their first visit. The word records the guest as its teacher. The visitor card keeps a copy and the player's own saying stays unchanged. After the lesson, the guest can choose a preset ending, write one, revise it or withdraw the question.

Each companion runs nine additional first visits using its own script. Eight visits add a word. Six leave a question. The test restores the dictionary and questions from the two session tables and checks the guest ID, both strings and the farewell. The 392 earlier guest interviews per companion are counted separately.

## Two visits from one teacher

The Teach column covers real keyboard input and System saves for each of the five companions in the headless room. Both choices start with the same six files from the first guest lesson. On the second visit the player can keep the earlier word on card 601 or replace it with a new one. A separate process opens each saved result, reads both words on the same tab, returns to an activity and saves again. The four starting profiles with a word already on the tab retain it.

These are local visits under controlled dates. The tests check ownership, names, readings, the visit count and the unchanged question list. They require no other player or network.

## School and workplace visits in the first-day conversations

The first-day school and employer entries can send the companion to the place they just learned. The script owns the name, description, departure and handoff. The dialogue checks exercise both trips, the shop and other workplace lessons, and working at home for all five companions. Ten arrivals cover 55 occupied sign slots, both spoken lines and a manual return. These checks start at the corresponding catalog entries. They do not measure how often the entries occur.

## A return to the player's own school and workplace

The **Places** column covers a school and an employer for each companion. Each case starts with a new slot, follows the normal first-day conversations and selects the lesson through the room topic list. The tests control the draws before the contact. The player supplies the word, answers the questions, travels there and returns home. System Save writes the six files that the next process uses. After the restart the player chooses the destination from the travel menu, has a conversation there, checks both notebook tabs for the same word and goes home.

A previously opened location can have several descriptors. On the entries for the player's own school and company the menu and the departure phrase use the player's name. The underlying place label is still the short form. The **Trip** checks exercise both personal entries for each companion and check the title and description independently of the randomly offered alternative in **Places**. Each temporary installation is discarded after its lesson and cold visit.

## Which tests used a procedure

In **Companion programs**, choose Guests, Trips, Lessons or Invitations and sleep. Each view filters the procedures by the checks that reached them. The colors count commands across all groups that reached the selected procedure. The detail line lists those groups. Each position counts once per companion even if a loop, replay or another group executes it again.

These four groups cover twelve individual tests per companion and a shared test of card partners. The runner includes guest interviews and a guest teaching a word, earned destinations and manual trips, period changes, lessons and corrected readings, vocabulary capacity, invitations, sleep and room rumors. It records the actual command position before dispatch. A guest who declines or cancels an action can still execute commands. Only the resident program contributes to this map. The registered child scripts have their own address spaces.

The local wrapper checks each recorded position and operation against the original script. The report checks which program and scenario produced it, rejects repeated or foreign traces and joins it to the procedure boundaries. A complete tile can combine different answers. It does not show that every sequence of answers or every game mode was tested.

## Another question for a returning visitor

The first option on the next visit now plays the invitation and asks the companion to pick a new question. Each resident starts from a first interview in which the guest answered a relationship question. The test reopens the introduction, chooses the same card in the visitor list and answers an eight-option question about the player. It checks both recorded answers, the two distinct topic flags, one visit increment and the farewell before ordinary control returns.

The automatic choice uses a controlled draw from the live four-item list. This test continues in the same room and does not change a saved guest record.

## Two quizzes on a third visit

After two meetings the visitor can ask the companion to pick another topic. The native game now loads both quizzes and the seventeen category labels and word filters from that companion's script. One asks for the category of a word. The other asks which word does not belong.

Each test starts with two actual interviews. Copies of the resulting state exercise three answer orders and every button for both quizzes. The tests check the changed order of the labels, three word selections, the first line of the matching response, a third visit on the same card and the farewell. Two more cases have no suitable word. The companion asks a separate question, records the answer and returns control. Draws are controlled. These checks cover one populated group per quiz and a group with no eligible word.

## Asking a visitor about blood type

A card received from another player can offer the companion a question that a new local guest cannot. Asking about blood type used to stop the conversation before the answer menu. The Windows build now loads that question and lets the script update the visitor's record. Choosing a type records it, choosing privacy clears it and saying the guest has already answered leaves the value intact.

Each companion receives a card from another character's profile. The test selects it from the list and exercises the six replies on separate copies. It checks the response, the text saved in the history, the return of control and the saved tables after a reload in memory. The AB option uses full-width letters on the button and ASCII in the history. A separate check rejects writes to the resident's own entry, a vacant slot and two invalid numbers. These checks use a local card handoff and a controlled topic draw.

## The same visitor after two lessons

After keeping the first of two words as a guest's saying, the room test comes back twice with the same visitor. Each process receives the six files from the previous System save. The companion picks a topic using the ordinary room controller and a fixed test clock and random initializer. The test answers through the menu, checks a line from the response and a rendered speech panel, waits for room activity and saves again. A new process then opens the notebook and checks both words, their readings, the teacher and the visit count. The other branch still checks the choice to replace the first saying.

The invitation clock and the visible button have separate checks. In Kaeru's fourth visit the controller waits for 3,649 updates and the prompt is visible for 3,599 of them. Counting only the visible frames incorrectly reported an early return. The snapshot now exposes the existing wait state without changing the deadline.

## Remembering who taught a word

When the player types a visitor's word again, the companion remembers who taught it. The packer now follows the teacher lookup to the response in each script. Toro already had that response. The other four scripts stopped at the call. The original owner, name, opinion and word are read at runtime.

Each test gets a new word and teacher from an actual visitor lesson. A second lesson reuses the spelling. The five answers to the opinion question each lead to the expected saved opinion, with no second registration. Removing the card in a copy preserves the word. The companion now refers to a friend of the player and no longer names the teacher. The test checks the source of each name, the question, the actor's movements and the closing line.

## The first guest word after four visits

After the fourth visit a new process gets just the six save files. It enters the first guest word through the ordinary teaching keyboard. Each companion names the same visitor twice, accepts the second opinion and resumes an activity. The next save still has both guest words and four visits. The contact count rises by one and the original word holds the new opinion. The checks run headlessly with audio output disabled.

## Toro's invitation to play a word chain

After an ordinary lesson, Toro can offer a local word game. The scheduled contact reads the opening word and its pronunciation separately. A matching answer sets the initial kana for Toro's dictionary lookup and clears it when the lookup finishes. Nine rounds cover a normal reply, either player ending in N, unsuitable and exhausted choices, a wrong opening, reuse prevention, declining and cancelling. The tests follow the actual invitation through its return. This is separate from the meeting menu for playing with another system.

## Home word game on the coverage map

The Room life section tracks the local word game separately from the two-player board in Meetings and minigames. Its evidence comes from Toro's home invitation test. The two-player board keeps its own tests. The opening paragraph links to the generated counts so later additions stay visible.

## The two outcomes of a conditional jump

The optional test observer records whether each conditional jump took its target or continued to the next instruction. It reads the result where the game evaluated it. This also handles a jump whose target is the following instruction.

Each test keeps outcomes from the same completed runs used for the procedure map. The reader matches every observation to its script and command, rejects missing or misplaced outcomes, then combines duplicate visits. The public record gives procedure order and outcome digits only. Zero means unseen, one means continued, two means jumped and three means both outcomes occurred. A pair may come from different sessions. This count excludes unconditional jumps, switch tables and the separate registered modules.

## One square per two-way decision

The Branches section follows the same script order as Companion programs. A green square has run both ways and amber has run one way. The other colors distinguish unseen decisions in a loaded procedure and decisions outside the conversation runner. Use the arrow keys to select a square. Show procedure moves to the owning routine, and Show conditions returns to its first conditional. Filtered procedures restore the full view when needed. This section stays hidden when the evidence is stale.

## Conditional outcomes in the README

The last row of the README map uses the same order, colors and recorded outcomes as the interactive Branches section. The first fraction counts sites tested both ways. The second counts individual outcomes, so a site visited one way contributes one and a site visited both ways contributes two. The denominator includes conditional jumps outside the conversation runner. This measure is separate from the implementation and Windows requirement percentages.

## Teaching Kaeru a new move at home

The local invitation test plays two matches in one room, then repeats the pair with the other winner. It names a move after the first match. In the next match it verifies that the game prints the learned spelling in attack and defense messages. When the same name is entered again, the game asks for a replacement. The first row keeps its spelling and reading, and a second row holds the new move.

The test uses the scheduled event entry point and controlled draws. It checks four real returns, both guard reactions and eight uses of the move in battle messages. It supplies text at the end of the editor and advances the test calendar by 30 minutes between matches. Spontaneous scheduling, the on-screen keyboard and a later reload are separate checks.

## Usagi monthly rankings

A scheduled invitation chooses one of five rankings. The test teaches six names through the room editor, checks that the countdown uses five and verifies that the reserve name remains untouched. In four lists a draw from 1 through 14 can replace a name with the player. A place in the top five opens a three-way question. The fifth list keeps all five names. The test checks the displayed place, name, dictionary operand and reaction.

Two player profiles exercise 204 completed invitations, including ten runs with zero to four names, 120 player appearances and 324 accepted answers. The test provides the draws and typed text and checks the return to room control. It does not measure how frequently the event occurs.

## Robo guest news

A Robo room with a card from another Robo now loads the six story procedures selected by the bulletin. The package builder collects the procedure table, text options and word filters from the local game. The Windows loader checks the selector size and targets. Rebuild the local game media to refresh the room events and Robo vocabulary together.

The scheduled event test receives a card using the ordinary card code. It checks the player and companion fields in each report, both date labels, three closing reactions and each of the nine phrase choices where applicable. A card for a different companion and a removed card exercise the fallback. The check completes 246 guest stories and two fallbacks. It controls the draws and uses local cards without a network connection.

## Rumors on the procedure map

The Replies layer includes the dispatches in 2,112 completed conversations about a rumor. Its five tests check every response, consume the eligible pair and verify the cold fallback after copying the save. Only the completed conversation traces contribute. An incomplete pair with no response and the separate cold-room checks carry no command credit. The reader still accepts earlier maps that predate the decision grid.

## Card partners on the procedure map

The shared room test starts from a completed card interview. It checks each of 182 partner topics in a fresh copy of the post-interview room and records the resident's dispatches only after the conversation returns. The test wrapper validates five separate traces in companion order. The Guests layer joins their positions and branch outcomes to the existing visits. Commands already reached through any layer count once in the total. The seven refusals, later retries, card setup and deferred reports remain separate assertions. These checks use a local peer.

## Outcomes of multi-way script decisions

The five companion scripts contain 1,618 switches with 7,558 choices including defaults. The largest switch has 36 choices. The optional observer records the selected index during the actual comparison, so two choices with the same destination remain distinct. The final index is the default. Tests match each result to the original command, case count and procedure. The public record holds grouped flags in procedure order. It contains no case values, addresses or dialogue.

## Finding untested switch cases

The Switch cases section has one square per choice. It distinguishes a selected case, another choice of a reached switch, a switch with no observations and a switch outside the conversation runner. Use Find untested case, Find unseen switch or Find default to pick a square, then Show procedure for context. The same procedure can include more than one switch. Some thresholds and combinations may be unreachable.

## Switch cases on the repository map

The static map in the main README uses the same switches, order and four states as the interactive map. Each companion has a separate panel. Its count covers selected choices across the completed runs. The older two-way branch grid remains separate so a selected case contributes only once.

## Script and outcome totals in the main badge

Scripts counts distinct executed positions in the five companion scripts. Outcomes counts two possibilities per conditional jump and one per switch case including the default. The five scripts have 528,619 positions and 31,146 possible outcomes by structure. Repeated observations of the same position or choice count once across all test groups. The percentages describe the exercised script paths. Device support, full playthroughs and fidelity need separate evidence. A stale record supplies neither percentage.

## Disc reference for the Windows effect banks

Run `python -B tools/room_bank_audio_reference.py path/to/game.iso` from the Windows source directory. It reads the local disc and prints six checksums without writing or playing audio. The reader shares the SGXD layout parser with packaging. It separately decodes the ADPCM and derives the pitch, mix and gain. Each bank covers the sequence key, rate, region level, dry samples and both channels at SE setting 3 with event volume 127 (gain 93).

`game-effect-voices` verifies these checksums in addition to the volume matrix. The 283 clips include the two-port delivery mix. They contain 3,716,288 frames and preserve the original samples even in 27 zero-gain entries. The two timed port cues and 14 stop commands have separate tests. The output ends at the silent Windows queue. Trigger coverage and a physical device mix remain open.

## Returning after a speech change

In `game-toro-invitation-answers`, Toro chooses from three presets and a custom ending supplied at the editor boundary. Every selection reaches the spoken confirmation. Each returned room is copied to check ten follow-ups, including keeping the ending, changing it again, cancelling the editor, rejecting a preview, requesting another suggestion and restoring the original. A third visit after each immediate reset verifies the initial two-choice prompt. All 48 conversations and 120 answers use the script, actor and current speech field. This is a direct procedure check within one session. It supplies no evidence of retaining the ending across a cold start.

## The 17 subjects of the guest quizzes

Each `game-*-guest-topics` test brings back a local guest after two completed visits. It requests all 17 subject draws for each of the two quiz formats. An independent pass over the current dictionary fields predicts which rows are eligible, applies the low-usage preference and removes rows used earlier in the question. The test checks the actual draw limits, the answers in the odd-one-out menu and the usage increase for every selected row.

The five first-day dictionaries gave 111 complete questions and 59 scripted alternatives in these 170 visits. Of 364 successful word selections, the two in one Robo visit were followed by a missing third word. Across all five scripts, the observed switches reached every named category. The default case stays separate. The tests use a local guest and do not require a second computer.

## Two learned names in a visitor quiz

For each companion, a local visitor leaves after two interviews. The player supplies one new name through the free lesson, then a second. Each successful lesson returns to the room before the next test. In a copy of that state the category question works with a single name. The odd-one-out question initially has too few names and follows its alternate route. With the second name it offers the two learned names and an unrelated word.

Each actor supplies 16 lesson responses and 27 quiz responses across the snapshots. The test checks the menu text in all three orders, each right and wrong answer, the usage counts in rows 163 and 164 and the return to the guest menu. The one incomplete quiz also counts the first name it used. It is separate from the 27 questions.

## Usagi across the twelve months

The ordinary room dispatcher selects entry 384 for a resident adopted on the nineteenth of each month. The fixture supplies a calendar minute to the room and observes the actual bounded request. It checks five lines from September through February, five from March through May and four from June through August. The selected literal must occur in the displayed question. Both controller answers reach the last line and return in all 114 visits. Each switch has a final default outside its random range. Those defaults get no credit.

## The two subjects in Usagi's comparison

Entry 374 follows the player profile and a two-way draw. The tests compare the pronoun, job or name in the question, all three controller answers and both possible follow-up lines on the last answer. The first 16 conversations use the original fallback when a name is missing. In the next 16, one successful nine-answer lesson per profile supplies a matching name. Eight questions use the alternate spelling of row 163 from field 13 and the other eight use the literal. Each earned visit must return through the ordinary dispatcher.

## Inu checks the player's age

The room clock stays at noon on 19 November 2026 while the profile form supplies birthdays on the 18th, 19th and 20th. The years span ages 9 to 100. The first decade uses a fixed guess. A teenager gets a higher guess, and an older player gets a lower one. Each variable case checks all six offsets, both displayed numbers and both follow-up answers. A separate refusal skips the guess. Twelve profiles produced 67 guesses, 280 accepted answers and 146 returns. The test uses private profile values and leaves the system clock alone.

## Toro describes the four seasons

A room fixture for each month exercises both answers to the seasonal question at entry 773. The checks compare the season name in the first message, the phrase from the corresponding branch in the next message and the description reused in the last line. All 24 visits returned to the caller after 48 accepted answers.

## Robo's seasonal questions

Two different questions use the same local game calendar. Entry 287 checks the season name, two substitutions, the early exit and both endings for each follow-up answer. Entry 284 uses a different word during the summer months. The recorded controls include both answers and the short reply. Across the year 96 conversations used 168 answers.

## Usagi changes two lines at the start of each season

For each month, Usagi's account starts with the season name, follows the corresponding pair of message positions and reaches the common last message. The other three pairs stay unused in that visit. The room returns twelve times with no questions or injected answers.

## Toro at the start, middle and end of the month

We check both replies in two conversations on the ninth, tenth, twentieth and twenty-first of each month, plus February 29, February 28 in a common year, March 1 and December 31. Each visit uses the current day in the question and the full date on the second button. The message path must agree with the part of the month. Across 52 dates the room regains control after all 208 visits.

## Toro talks about the time of day

Four room entries check the hour and minute in the second choice and consume both replies. The cases include noon, the four offsets into the future and five into the past. They require the right day on either side of midnight and each of the three conclusions about an earlier hour. Across 24 hour profiles that is 1,872 answers in 1,392 visits. The tests set only the room clock.

## Robo follows the clock for five room events

The room clock changes the tense of the fireworks question after 20:59. Other conversations refer to sports day, the marathon or plans three to six hours away. The checks include all five star directions and both replies to the sighting. The second time choice shows the hour and minute from the room. All 2,448 visits with 4,704 answers reach the room again. The fixture uses one minute value for each hour, cycling through 0, 7 and 59.

## The five ending paths on the procedure map

Select **Endings** under Companion programs. Each selected square belongs to a procedure the room actually entered in an ending test. For each of the five residents the observer attaches to six rooms. They cover day 13, normal departure on day 14, the choice to stay longer, the return after reloading the extension, day 23 and the extended departure. It stops following a room on replacement. Before observing the return, the test checks that the first update has not already started its scheduled event. The test checks the final saves, credits and closing transitions before reporting. A subsequent adoption uses different rooms and contributes no commands to this filter.

The reader matches each dispatch, comparison and switch selection to that resident's script from the local disc. The six counts describe execution including loops. The map counts each command position once, even if a different check already visited it. These cases use controlled dates and branch fixtures. The 24-day tests that earn an extension through lessons give separate evidence.

## The scene before departure and the return after an extension

The day 13 tests verify the saved event flag and reload the slot to check that the scene stays finished. The extension tests save the decision and start a different room from the new slot. Each room reports its own command count. If either episode is missing, the map declines the ending evidence for that resident.

## The first room after adoption

The **First day** filter follows the resident from the completed title profile through the first contact, inventory and diary, ending with the first independent activity and its scheduled pause. It records only commands after the profile loads. The observer copies the dispatches before the first System save. The map also checks that the save transfers into day two and the same test completes the 24 days and cold return. An introductory check by itself earns no public progress.

## What happened at each script call

The five main scripts contain 27,705 call sites across the four forms 0x20 through 0x23. Each site belongs to the procedure containing the call. The private checks distinguish a packaged target, an unmounted direct target and an indirect call. They match every direct reference to a procedure start, and every observation to one original instruction. Registered modules have their own address spaces.

A frame match requires a new stack entry for this call, the expected resume address and the requested target after dispatch. The other outcome includes C++ handling, suspension or a redirect. A site may produce both. Dispatch by itself cannot certify a later return. A missing procedure or failed handler is ineligible for a successful trace. The public file contains only grouped status digits and totals. No game code or destination addresses are published.

## Following a call back to its owner

In **Script calls**, one square is one call instruction. Green marks sites that always entered the requested target in the observed runs, blue marks other handling, and amber marks both. Unseen sites distinguish a loaded caller from a caller outside the conversation runner. Use **Find indirect call** for a target chosen from the script stack. **Show procedure** opens the owner even when it is hidden by a filter. **Show calls** returns to the first call in that procedure. Arrow keys move within each character's grid.

## Call sites in the README

The **Script calls** grid follows each companion's program order. A site visited by several tests gets one square even when it used both outcomes. The percentages in the badge continue to count unique instruction positions and branch outcomes. Adding the call view cannot raise either total. These script calls are distinct from the 743 requests to GAME services.

## Robo compares a person from the current dictionary

Two player profiles each teach one person and answer nineteen property questions through the ordinary repeat lesson. Each run admits one name to the matching comparison filter and none to the other. In all four returned conversations the displayed name comes from field 13 of the taught row. The second answer also changes a later line according to the same player profile. The command map counts a position only once even if both responses use it.

## Toro remembers the direction of an action

A lesson distinguishes doing something for someone from having it done for you. Two player profiles each teach the corresponding action and answer the nineteen property questions. Both directions pass their own filter and fail the opposite one. All eight combinations of profile and answers display the spelling from the same word in two prompts and both second-button labels, then return after the closing line.

## Kaeru remembers two kinds of places

Two lessons introduce distinct place names. An ordinary conversation classifies one as a city or a rural area. The resident then completes 99 other conversations, including one retry, to consume the 100 intervening draws before the same question can select the second place. Only this second lookup requests the other word. The history check counts writes from the previous cursor so it still works with a full ring.

Three separate comparisons use the city and country spellings from the returned dictionary. Reversing both classifications swaps the names in all three. The intervening conversations establish the history interval. They do not earn coverage for a retried topic.

## Robo quotes a variety show

Two profiles for the named peer exercise the same conversation. Each teaches a peer and a variety show, then checks the dialogue without an eligible activity. Both mentions use the original fallback. With a third lesson, both mentions instead use the spelling from row 165. The name in row 163 and the title in row 164 retain their distinct display fields. All four visits reach both closing lines and return.

## Usagi talks about two jobs

Each profile teaches two occupations with different gender flags. Both titles qualify for the first line. Only the second title matches the additional profile constraint. Two direct conversations check both on-screen strings and their distinct word references after 24 accepted lesson answers.

## Robo and the two puzzle spellings

Teach Robo the katakana spelling of puzzle. If it is chosen first, the script requests a second activity that excludes both spellings. The test hears the built-in substitute with one spelling or both, a different learned activity when present, and the original word when the player starts with hiragana. Three replies and three draws in each setup give 36 returns. Each checks both substitutions, the reaction and the optional extra line.

## Changing a previously answered trait

Teach each companion a liked and a disliked word in separate sessions. Answer all 19 eligible questions consistently, first with negative answers, then in a fresh session with positive answers. Try each of the 22 draws on copies of each completed lesson. Answer directly or request an explanation, then agree or disagree. The three redirected draws, reversed labels on disliked words, stored values, spelling, reading and return to the room are checked on all 1,760 paths. Each path starts from an actual lesson and keeps the original row.

## What Usagi keeps after a second editor

The player can supply a second celebrity, the author of a joke or a singer, or leave the next editor blank. A separate pet question takes one word, with different reactions for owners. Across 17 conversations the test checks 82 answers, 15 successful word registrations and 12 notes in the save graph. It verifies the word classes and trait bits, the first answer after cancellation, both pet replies and which text reaches the screen. The note check is in memory.

## The neighbors in the chosen city

Choose either of two real place lessons as the city, with the other one in the countryside. Kaeru then talks about neighbors in that city. Repeat after adding a show, an occupation and an activity one at a time. Eight visits check the same city and the final reply, including 12 uses of the three newly taught words. The new occupation supplies its display name. The built-in occupation supplies the spelling instead.

## The invitation after a place lesson

First teach Usagi a location in the invitation dialogue. The initial contact records the word and enqueues the same topic. The test consumes that queue slot, then tries two introductions with each of seven phrases on copies of the resulting state. Both mentions of the venue use the spelling from row 163 on all 14 returns. These checks cover the queue and conversation, without scheduling a calendar event.

## Answer paths in the procedure map

Select Answer paths in the procedure map to find code reached by the two quick answer policies. The runner begins each path with the ordinary dispatcher and checks that the selected procedure ran. Only first-attempt returns contribute commands, calls and branch outcomes. Across all five companions the two policies returned directly on 23,102 paths and retried on 167. The 185,464 distinct commands in this group include overlap with other groups. The overall total counts each position once. The longer Usagi quiz suites retain their own completion checks.

## Toro's free time question

The player can describe an activity or leave the keyboard empty after both the busy and the free reply. The six conversations check cancellation before any registration and the written form of each new activity. Four lessons lead to a second word. The checks distinguish a built-in suggestion from the word taught immediately before the question, even when the new activity moves to the next dictionary row.

## Toro remembers the lottery question

Leave the purchase editor empty on the first visit. The next 99 conversations consume the 100 remaining draws in the exclusion interval, including one retry. The returning question uses all three greetings in separate continuations. Giving the same spelling for clothing and a name exercises two dictionary fields. Each of the six replies uses the selected word twice and fills the second note slot without changing the other four.

## Kaeru's TV question after a lesson

The first meeting teaches an entertainer or a show. Only the next meeting draws the invitation from the queue. Six generated titles run with each lesson, including both answers when the show offers a choice. The 18 continuations check 48 uses of the taught name across the two conversations. Usagi now uses the same queue and removal check for the show venue.

## Filter calls and branches by the owning procedure

The interactive map now separates ordinary topics, calendar events and other procedures on each of the three grids for conditional jumps, switch cases and calls. The ordinary topics alone contain 3,305 conditions, 2,657 switch cases and 15,401 call sites. Filtering by the owner preserves the original procedure number and counts each site once across all recorded paths. Selecting a site and opening its procedure works across filters. If the destination grid hides that procedure, the link restores the full grid first.

## Kaeru recognizes a neighborhood

Kaeru now goes straight to the regional dish when a dictionary lookup has returned a place. A missing place still opens the earlier question. The checks include naming both, declining to name a place and declining to name a dish. A saying and a neighborhood can be learned in successive conversations. Both the lively and quiet answers survive 100 subsequent draws and a new conversation about the same place.

The native KSC interpreter kept string content separately and left the numeric field at zero. Opcode 0x12 incorrectly used that zero for a successful lookup at 0x49EFD. In BOOT, 0x6BBA8 and 0x6BC40 test the low 28 bits of the same kind of value in opposite directions. A string carries a reference, even if its text is empty. The room now uses one test for jumps and logical operations. The isolated dispatcher checks seven operands for both directions and negation, and all 49 ordered pairs for AND and OR. The live Kaeru checks also require the selected 0x49EFD edge, row identity, registration count, response text and a real return.

## Two words in the same Inu conversation

Six topics ask for two different words. The tests teach a comic, a store, an animated show, a film, a song or a joke, followed by a person or a product. They verify the two written forms in their respective rows and check whether each displayed reference uses the ordinary or personal name. They cover all three reaction draws where offered and all twelve closings where present. The joke uses two independent reactions. In total, 207 complete conversations accept 1,710 answers and register 414 entries across independent sessions.

## Inu questions for both player profiles

The same eleven ordinary topics run with each player gender. The test checks the actual lookup or editor chosen from the player attributes, including lines where both lookups return the same word. Six lessons per profile validate the category, detail and gender flags of the new entry. Two of them queue a later question. Each question returns through both answer buttons with the registered name in its opening line. The two profiles account for 30 conversations and 70 accepted answers.

## Inu stories about places

Inu learns a different kind of place in each of three ordinary topics. After the queued question returns, the test follows all three greetings, both reactions where used and all twenty versions of the camping ending. The queue outside the store uses a literal zero after a random number. All six displayed lengths from 50 to 100 are checked. Across 144 returns from the queue the script shows the registered place 162 times.

## Inu returns to a familiar station

After the station lesson, 100 ordinary draws return the topic to the eligible pool. Inu now talks about filming at the learned station. The tests keep each of sixteen generated show titles distinct. A separate TV lesson then makes a seventeenth title available. On the five possible draws the script chooses that title once and a generated one four times. Both the text and the word backing the title are checked.

## Kaeru remembers the restaurant rating

A real lesson registers a restaurant. Its queued question asks whether the food is good. Each answer updates a different bit in the word. After 100 ordinary draws, Kaeru returns to the same restaurant without asking again. The test checks the restaurant, the second word chosen for that rating and the actual return to the room for each answer.

## Kaeru chooses a friend by player profile

Run the same Kaeru question with both player profiles, starting without lessons and then teaching two friends in order. With only one name available, one profile can already use it while the other still needs a fallback. Once both exist, one profile refers to the first name and the other refers to the second. Six visits check the rendered text, the source of each name, and a full return.

## The three condiment choices

Kaeru topic 355 requests a number below three. All three values reach different literal replies. Each run also offers the exclusive upper bound and verifies that the request remains pending before supplying a valid draw. The switch default would look up another word. That path has no matching draw in the tested sequence and receives no visit credit.

## Defaults after a bounded draw

The script index recognizes a narrow sequence. A literal positive bound feeds the random builtin, its result goes straight to the switch, and every possible integer has a distinct case. A separate jump into the sequence disqualifies it. The five scripts contain 498 such defaults. The recorded bit for each switch describes that input path only. It never gives credit for a selected case or a completed procedure. An observed default on such a switch requires investigation and stops the report.

## Find defaults excluded by the draw

Purple squares show where the random draw can only choose explicit cases. Find excluded default selects one of them and reports how many values the cases cover. Find untested case skips them. Both navigation and procedure filters keep each switch associated with its original procedure.

## Show draw defaults on the README map

The static map uses the same purple squares as the interactive panel. A note reports how many defaults follow an exhaustive draw. These squares remain in the denominator of the outcomes badge. The number of selected cases still comes exclusively from visits.

## Gifts on a trip in the script map

The Trips filter now includes the gift conversation at each companion's first destination. Recording starts at the delivery entry after preparation and the outward journey. Each choice checks the two speakers, the trip home, the visitor's motions and the actual inventory item. The negative cases on the roof also check a cancelled lesson and a full bag.

The five outing tests check 34 script cases. Each test also exercises both item choices in the room and reopens the inventory from the saved files. Only the component's script commands contribute to this trace. The two cold visits per actor are separate checks. The map counts a command once even when several gifts use it.

## Friends menu and custom questions in the script map

The guest filter counts two separate sets of commands from the friends menu. One includes the eligibility checks, venue choices, local handoffs, card interviews, repeat greetings and rewards. The other follows the custom editor through the saved question preview, withdrawal and the timed introduction. The runner checks both traces and reports only the one belonging to each test.

Across the five companions, the scripts handle 25 refusals, 15 menu cancellations and 60 withdrawn requests. Each companion also completes eight repeat greetings and two sets of notebook awards. The first question room checks save, reopen and withdraw a birthday request. A withdrawn local request gives no evidence about another computer.

## Visitor and lesson scripts across saved rooms

The Guest filter follows instructions observed during 19 visitor sessions and six lesson sessions per resident. It includes a comparison answered both ways from independent copies, saved requests, the effects of repeat visits, a new word and the next lesson after loading. The resident reads the six game files on each continuation. Only the measured sessions contribute instruction visits. Preparing the profile, duplicate name checks and subsequent notebook inspections contribute none.

The visit checks use local peers. These results cover script execution in the saved rooms. They do not demonstrate discovery on a second Windows computer.

## What happens when a topic does not fit

The five-resident condition test follows the live selector, the selected procedure, its return and the branch that handles the result. A decline must run the vocabulary reset and loop through the attempt counter before another draw. Each test also compares the cursor and all 100 history entries. A missing procedure or unsupported command fails the check.

Across the original 41 contexts, 705 paths return from the first topic and 1,644 return from the second. Two additional June conversations with Kaeru start with two out-of-season subjects. One accepts the third choice. The other rejects the third choice and returns through the backup conversation. The two controls are independent of the direct command map. These tests choose the requested draws deliberately and make no claim about how often these events happen in play.

## What the first choice actually did

Each of the five residents has a conversation list. For every position, the sweep records whether the first script returned directly, asked for another selection or used a guarded exit. It repeats that observation for seven vocabulary states. The three outcomes can occur at the same position in different conversations. The result reader checks the roster lengths, counts, guard locations and unused bits. The separate condition tests that target retries do not contribute to these sweeps.

## Inspecting the conversation list

The Topic selection panel shows one square for each of the 3,118 entries. Switch between vocabulary states and inspect any entry with the keyboard. The three search buttons locate a retry, an observed recovery or an entry without a direct return. The sweep and revisit links identify the tests behind each result. A normal retry counts as an observed selection. It does not confirm the dialogue that would follow an accepted choice.

## Conversation outcomes in the README

The README map groups conversation tiles by resident and combines outcomes from all seven vocabulary states. A tile with both a retry and a direct return has its own colour. A recovery keeps a visible marker even if another run also returned directly. This view does not change the instruction or branch counts.

## The last key in a motion clip

The isolated actor test plays 24 single-motion ASC entries from six models. It checks every update from the first request to the command return. The 25 keys include the last frame of Robo's motion 202 and both consecutive keys in Kuro's motion 16. An independent draw check for each key requires visible pixels, retirement on the expected descriptor and frame, and a clear buffer on the next draw. There are also checks for pool capacity, invalid resource IDs and scene reset.

The single-motion requests use an extra test bank. These results cover the timing and rendering of the individual clips. A request for an isolated motion does not show how a normal activity plays or repeats it.

## Overlapping effects during ordinary actions

The actor test uses the same media as the game for 40 sequences covering 35 distinct actor and command pairs. ASC89 repeats before it hands off to 90 with the last EF9 still active. The test checks the three and five repeats of ASC510, both keys in Kuro's ASC255 and both exits of 540, 902, 903, 1023 and 1024 on the applicable models. An interruption can skip the effect or play an exit clip. The check rejects an interruption that takes as long as a normal run.

All 79 instances have an expected retirement draw. Eight sequences overlap two effects, including two different resources during a handoff. The sequences are requested directly on the native actor and rendered into an offscreen buffer. This test does not claim that regular play selected each command.

## What the actor package includes

The game-motion-source test scans all 1,083 DAK files in six actor archives, including files with no command label. It checks all 990 packed actor clips, the bodies of all 4,320 packaged ASC entries, six actor models, five effect models and 119 texture bindings against the player's DATA.BP. Texture checks compare the base image after decoding. The test reads the shipping and isolated banks separately and never exports game data.

The command scan uses instruction widths so it cannot mistake an operand for a motion request. The 35 shipping commands with direct effect references and the 24 isolated requests match the actor test lists. A packaged command by itself is evidence of inclusion only. This check does not exercise every command or verify the final composed image.

## The gift visitor owns the two delivery commands

The delivery script selects the second scene record before it calls ASC255 and ASC256. The packer now checks the call sites in that script before adding an action to the resident's bank. The old scan also included those two visitor actions for Usagi, Inu and Kaeru. Directly requesting ASC256 exposed a loop with no animation to advance on Usagi. No regular session was observed requesting that loop on a resident.

All five companions still complete both deliveries with Kuro. The tests check 90 visitor requests, 60 dialogue panels, ten returns from saved visits and ten placements and removals. A fresh export also picks up Toro's ASC28 from the existing conversation scripts. The latest source comparison covers 4,315 bank entries, including pose selectors, in place of the earlier 4,320.

## What happens after an animation request

The source test reads each of the 1,294 positions on six models. A separate C++ test requests every playable entry on a fresh native actor. It waits for the actor to report readiness, checks transfers and lets repeating poses continue for another 120 updates before handing off to ASC39. The recorder compares the two results for each individual position.

Of 4,238 requests, 3,783 play and return, 380 release control while repeating, 67 transfer and eight end immediately. The other cells represent 77 pose slots, 689 empty entries and 2,760 source entries outside the current game package. Some actions belong to another actor. This test exercises the actor directly. It does not show which actions a story will request or establish that every pose looks right.

## Compare an ASC number across models

Open the animation section of the code map and enter a command number. All six rows highlight the same position, with a separate result for each actor. For example, 256 repeats on Kuro and is absent from the five resident banks. Use the arrow keys to move or jump to the next transfer, loop or source entry outside the package. The two test links open the independent source scan and execution records.

## Animation cells in the README

The static chart includes a strip of 1,294 positions for each model, in the same order as the interactive map. The legend distinguishes returns, transfers, repeating animations and immediate exits. Pose slots, empty entries and unpackaged source entries remain visible but add nothing to the count of tested requests.

## The gift speaker during local exchange

The host now waits for PRESENT to draw its background and deliver event 32. The script runs ASC272 at point 344 before the connection opens. The meeting uses a separate actor state so the player's interrupted activity, coordinates and facing survive a cancellation or receipt.

The test covers a successful exchange, cancellation while waiting and cancellation after both offers were prepared. Five openings and five restorations are checked across the participants, including two receipts and three cancellations. Each of the five companion scripts also runs against the waiting event in isolation. This covers local participants on one computer.

## Position the speaker before the card preview

The meeting now runs ASC266 and waits for the actor to settle at point 341 before opening the card. Previewing a card no longer keeps the pose from the previous room activity. The interrupted actor returns before event 33 on completion, or when the player cancels.

Two local participants and a separate cancellation exercise three entries and three restorations. The checks bind the placement to the original command, coordinates and ready event. The peer card is shown only after both participants have agreed.

## Keep meeting prompts in the visible frame

The waiting hint previously ran off both sides of the screen and the phone question covered the speaker's face. The shorter network instruction fits the 480-pixel frame. Card prompts sit below the face, and the gift prompt sits above the speaker. Other notices keep the centre layout.

The unpaired participants wait for the transition to finish before cancelling. The tests compare the rendered letters in all three lines of each waiting notice against the UI font. The card decision is checked separately, including the selected phone option.

## The two positions in a local card exchange

A card used to appear on the next update after mutual approval. Now each script looks up its seat in both rows of the exchange table. The speaker walks to point 342 or 343, pauses, plays the four-part handoff and introduces itself. The walk back to 341 finishes before GAME53 reveals the other card. The local record channel has already committed the row and closed when the walk starts.

The two speakers use different sides of DIALOG. Style 3 follows the offset, panel and tail choices at 167C0, 168A4 and 16B10. The five actor banks add 25 commands and 20 animation clips. In the first two-process check both seats ran their own actions and both messages. A disconnected player made no handoff. The six command maps cover 4,273 requests, with another 77 entries reserved for internal pose selection. The progress map still separates unmounted source entries.

## Read both speakers' introductions on the frame

The tests follow the actual actor coordinates from the centre to opposite points and back. They compare the glyphs from the two on-screen introductions with the local player's name, the companion nickname and the game's font. Reading the card still requires both approvals. A separate process cancels before pairing and returns to the room without receiving a card.

The journal checks that a successful pair used opposite seats and completed both handoffs. The tests reject missing greetings, misplaced actions, an extra participant and a missing room restoration. Across the first visit, repeat visit, removal and mail tests, eight pairs completed 16 handoffs and rendered 32 messages. Each pair used two processes on a single Windows host.

## The five companions exchange greetings on repeat visits

The repeat-visit component used to register the other card immediately at the venue request. It now runs the live actor and the script through placement, the phone question, approach, two messages, return to the centre, receipt and closing. The test supplies two independently populated cards and the display events. It uses no sockets.

Each companion takes both positions on visits 2, 10, 11 and 20. The 40 presentations include 80 messages with the local names. They return to 30 numbered greetings and ten short greetings, the corresponding choices and the existing notebook checks. The component observes the script bodies and motion requests. Pixel checks for both greeting positions use Toro in the two-process test.

## The outing menu plays each companion's full prompt

Robo, Usagi, Inu and Kaeru now run the two procedures called by their outing menu. With no available destination the actor explains why in five messages, changing pose three times. With a choice available, the actor asks the question with motion 41 before the list opens. The menu still owns the shuffled destination list. Older packages with only the final message retain the previous fallback.

In a headless room test at 17:00, a new Usagi slot with no lesson showed just the apology on the previous build. The updated package shows all five messages and returns to a new home activity without leaving the room. Noon checks on separate profiles covered the four initial trips and the roof, with manual and automatic returns. The new Kaeru motion adds one clip and one looping command to the verified animation bank.

## The five outing refusals and the cancel choice

A headless test uses two destination masks in copies of the room state. With no destinations, each companion must show the five refusal messages in order and issue motions 48, 52 and 36. With places available, the actor asks the question with motion 41. Selecting the last row cancels. Both paths leave the original room and its unlock flags intact.

Kaeru has three possible opening messages. With the component's continuous draw stream, five refusals reached all three. Across the five companions the test observed nine refusals, seven distinct openings, five cancellations, 50 messages and 32 requests to the native actor. The number of attempts depends on the component's starting state.

## The sound cues in card exchanges and outings

The new motion files added 26 timed requests and six combinations of an existing sound with a new volume. The previous effect test rejected the larger bank. The source reader now fingerprints every sound key in the shipped motions in playback order, including the actor, clip position, duration, key tick and control word. An independent native walk of the loaded meshes must produce the same fingerprint.

The native check covers 1,749 keys up to the final tick, plus four keys beyond their clip durations. Of the 198 distinct sound IDs, four have no samples. The other IDs give 527 combinations of note and volume. At five SE settings the PCM checks cover 24,450,440 stereo frames. This test measures prepared buffers and key tables. It does not claim that a player has seen every scene or heard the output from a physical device.

## What the actors actually play during a request

The command test checks the sounds emitted by each actor against a fresh read of its motion bank. It checks every update, including empty queues, holds, blends, loop restarts and the handoff to ASC39. The comparison uses the motion cursor before the update because the script can already be on a different clip when the caller resumes.

Across 4,274 requests and 1,004,561 updates, the default starting conditions trigger 39,907 events at 1,688 of the 1,749 available positions. They include 460 events on a clip's last tick and four events on a key between frame boundaries. There are also four keys past the end of their clips. Repeated keys and identical sound IDs retain separate positions. This is coverage of the actor's requests before mixing.

## Walk and run sounds across moods

The five residents each walk to point 16 and run to the exit under all six mood values. Each route uses the regular actor request. The check follows the movement cursor, verifies the selected clip, compares each sound with its own timeline and waits for the standing pose at the destination.

The 60 requests include mood 4 selecting variant 3 and mood 5 selecting variant 2. They emit 766 sound events at 80 positions. These add 42 distinct positions to the starting conditions, bringing observed actor requests to 1,730 of 1,749 playable keys.

## The sound of closing the refrigerator

ASC168 and ASC171 enter different activity commands at the refrigerator. Both normally transfer to another command before the closing motion. The tests issue GAME26 first while the door-opening action is locked and then, on a fresh actor, just after the lock clears. In each case the actor must play the closing motion, clear the busy flag and return through its own end marker.

All five residents complete those four cases each. The 266 emitted events cover 50 positions, including the 17 closing-motion keys missing from normal returns and gait tests. Together they reach all playable positions in the five resident banks. Two positions in the visitor's walk remain separate.

## The guest's short walk

Kuro runs to the end of ASC234. From the resulting position, an isolated actor test supplies a clear 400-unit approach to the room center. It goes through the normal route, stride and clip owners. The short approach emits two footsteps before the actor stops at the center. This tests the walking code on the guest model. It does not show that a game script offers the guest that approach.

The combined component tests reach 1,749 playable keys. The parent test already covers 1,747 without the isolated approach. Neither count includes the four out-of-duration records, motion files outside the package or physical audio playback.

## From a motion key to the Windows sound queue

The actor test and the Windows audio test independently run the same 4,355 command sequences. Both record the sequence boundaries, update number and actual sound arguments. The second test submits the live requests to TitleEffects at the 1001/30000 second frame period. It inspects the actual voice and PCM on every start, follows the play cursor and checks that old voices can finish while another starts. Separate test cases drain the previous queues before their clocks advance.

Both runs observed the same 40,941 requests over 1,019,777 updates. The player queued 40,922 clips and skipped 19 requests with no underlying note. The check compared both channels for 148,150,744 stereo frames. There were 1,365 starts while another voice was active and at most six simultaneous voices. All comparisons use the null output at the default SE setting, before any device or operating system mix.

## The first sound of a repeating expression

The old motion reader kept type 6 and dropped all 20 type-7 keys in the installed banks. The actor callback at 8850 sends type 7 through the same sound owner at 889C when the playback counter at +0C is zero. On a repeated motion B624 seeks to tick 160. Exact-position events at 899E0 see the previous counter before B63C marks the repeated pass. Loading a different motion enables its first-pass cues again.

The regression holds poses 37, 44 and 49 for 100 updates each, twice for each resident. The old implementation triggered none of the 30 starts. The fix emits all 30, plus eight exact-seek events, with no spurious repeats. The wider command and audio runs agree on 40,993 requests, including all 1,769 positions within the installed clips. The null player started 40,974 clips. Nineteen requests have no underlying sample. Both audio package files are byte-identical after rebuilding from the same banks. These are native frame and PCM checks against the recovered control flow. They do not measure host mixer timing.

## Sound positions across the complete source motion set

Read section 0x40 on every motion in the six original banks. Preserve clip, object, section and key order for the 1,011 packaged motions and compare the timeline with the native mesh reader. The 1,769 positions inside a clip include 20 conditional sounds. Four more are after the last tick. Keep the 91 sound positions on 61 additional ASC labels and nine positions on 11 files without a label outside playback credit. Some of these files are silent.

## Validate motion sound positions and queued audio together

For each bank retain the source type, per-exercise hit counts (zero, one or repeated) and distinct positions credited to the first successful exercise. Compare the entire ordered event digest from two command traversals, the second with the null player, and check its voice allocations, overlaps and missing samples. Reject reordered or missing banks, misplaced past-end positions, and shifted sounds across 30 pose requests. A hit means an actor requested a sound. Playback counts are reported independently.

## Motion sound grid for the six actor banks

The interactive map now shows 1,873 source positions. Select a sound to inspect which command, gait, interruption or guest test triggered it, including repeated hits in each exercise. Keyboard jumps find first-pass and unmounted positions. The player panel reports clip starts, requests without a sample and overlapping voices separately. Old runs without these measurements leave the sound grid hidden.

## Motion sound positions in the README

Use the same per-position tests for the README and the interactive grid. Every source sound has its own square, including the small guest bank. Distinguish out-of-range keys, unmounted names and unlabelled files. The totals below the grid describe the silent audio queue. This grid does not add feature credit or certify physical audio.

## Toro's first-pass voice in two room visits

The sixth ordinary conversation before the school and workplace lessons runs 8506D. In both tests pose 44 starts at update 6,508. Its scaled group 3 sound 29 at volume 60 appears ten updates later, then once at the same-motion seek 16 updates after that. Require both triggers between contacts, even if an answer is submitted on a sound update. With the old sound reader, the same controlled conversation returned without issuing either request. These are headless room tests with planned day-group draws. They measure game requests before the player.

## All six actor command banks

The primary package now keeps every record in the six ASC tables, including all 1,072 named motions. It binds guest and resident requests to the right script before including direct commands. The separate effect fixture retains its narrower selection. Eleven motion files have no matching ASC name.

BA60 scans 64 words starting at a record payload. Kuro has empty entries before the second animation channel. Reading only the current entry broke command 449. The selector now counts the omitted four-word headers when moving between payloads. A request containing an empty unlimited loop is refused before replacing an active command. That refusal guards against a dispatcher that cannot yield. It does not establish how the original game would handle a direct request for an unused placeholder.

## Empty repeats and busy actors

Exercise commands 1 through 1,294 on each model. Check the logical motions of all six actors against the 102 selectors and distinguish the 17 empty repeats. On each rejection the actor must keep its cursor, advance its current animation, and honour a queued walking command. The same guard checks cover requests 0 and 1,295. An empty repeat differs from a finite no-op that immediately returns.

## Per-command classification from the original motion tables

Read the original 64-word selector windows and all 7,764 command records. Check every packed word and motion label. The source walk distinguishes 6,309 direct finishes, 697 no-ops, 657 repeating commands, 84 transfers and 17 empty repeats. Check that the isolated fixture and the primary banks agree on the 35 timed sequences and 24 single-clip entries.

## Volume checks for the additional actor motions

The 61 additional motions have 91 sound positions. Reference data now identifies 204 distinct requests, including four with no sample. The 200 available sounds give 552 note and volume combinations at five settings, covering 25,113,340 stereo frames. The remaining 65 sounds in the catalogue have their own completion checks. The null queue test submits the timed events in actor order and keeps missing requests separate from starts.

## Full command and sound measurements

Require all 7,747 admitted commands to release the caller, count the 17 refusals separately, and check their exact positions against the original plan. Include every source entry in the activity comparison. The sound reader verifies the six new timelines and continues to read the earlier partial-bank report. In the complete package, direct actor requests reach all 1,860 sound positions inside an animation. Four positions are past the end and nine are on files with no ASC label. Controlled command playback and ordinary encounters have different scopes.

## Curves in all labelled actor motions

The actor inventory now includes the extra motions for all five residents and the guest. Independently count the channels, keys, changing intervals and stepped values from the original DAK records. Together with the room, destinations, roofs and effects, the interpolation test checks 550,130 interior samples. The actor activity checks also compare the 6,470 resident command records and start, release and repeat the 7,318 scheduled rows.

## Empty repeats in the interactive command map

The map shows 7,747 admitted requests and 17 refusals. Select an empty repeat to compare the same number on the other actors, including Kuro. A selector still works as a direct ASC request. Gait, interruption and approach controls also find the sound positions reached by those tests when a direct command already has credit for the first hit.

## README coverage for the full ASC tables

The README uses every original record number as a position in the actor grid. Totals exclude the commands refused by the player. A no-op remains distinct from an empty loop. The adjacent sound grid counts first triggers separately from positions without a label and keys past the end. Additional exercises at the same positions remain accessible in the interactive map.

## Seated expressions in all three postures

A seated reaction can move the face and arms while retaining the leg pose. B800 resolves logical motions 13 and 14 to idle before choosing the mood variant. Modes 3, 4 and 5 keep their own lower-body track at B9B8, B9E4 and B9F0. The actor test checks the two tracks during requests 261, 722 and 509 on each resident. It also checks both selectors at all six moods and eight posture values on the five residents and the guest. The effect fixture reads the same selectors, including the empty headers before Kuro's motions.

## The joint behind each sound

The DAK reader keeps the destination joint with each sound key. The source test and the silent player independently include it in their ordered digest together with bank, clip, duration, trigger time and sound word. This distinguishes a footstep from a cue on the face even when both use the same note. The check covers 1,860 keys within the duration and four after the end.

## Sounds from the visible motion

When an expression shares a model with a seated pose, each motion can author sounds for the same joint. The player follows the complementary weights set at BE90 and checked at 8A120. The 686 test hears the upper-body sounds on each resident and excludes five sound keys on joints held by the seat. The second track also contributes its own keys when Kuro uses a shared lower-body motion. The actor and null player compare complete ordered event streams across all six banks.

## In-place turns during conversation

The command dispatcher and the in-place conversation approach share the same turn request. A heading difference of at least one degree selects logical idle with eight blend ticks. B990 supplies the lower-body turn while standing, B9D0 and BA00 use full-body turns for postures 3 and 5, and posture 4 keeps the chair pose. The test visits both entry paths, eight postures and six models, then checks the return to idle and a second request at the settled heading. Rotation still uses the Windows angular step. Exact original frame timing remains unverified.

## Turn speed by posture

The turn introduced above now follows the posture-specific limits in 9D78. The entries at D7E80, D7E84 and D7E88 limit rotation to eight degrees with posture 0, ten with posture 1 and two with the other postures. A seated half turn takes 90 updates. The checks cover every step of the half turn, a second request facing the target, and a negative turn across the angle boundary. The five activity tables additionally exercise 12,113 in-place approaches without a change of position. This checks heading and completion on Windows. The timing of individual PSP display frames is still open.

## The first step of a repeated turn

A turn can last longer than its animation. B5FC and B624 seek the two controllers independently to tick 160. The player now starts each repeated turn at that first step. For example, Usagi's movement 510 reaches the same two marked steps 24 updates apart. The regression checks every turn sample on all six models, including three triggers of Robo's first-step note during a seated half turn.

## A missing second word after a free lesson

The second lookup in a conversation can fail even after the first succeeds. The lesson checks use ordinary category answers and draw 52 Toro, 13 Robo, 22 Usagi and two Kaeru topics through their resident selectors. For each of these 89 topics one visit declines and a separate visit opens the editor and cancels. Both must consume exactly one answer and return without queuing a replay. The known row retains its spelling and reading, gains one use and keeps the dictionary serial. The editor case observes a fresh reservation for the next row. Both paths leave the row available for a future lesson. The checks read the ordered returns of the word-status helper in each trace. They do not set a script flag, select an alternate entry point or seed a dictionary row.

## A requested word depends on a remembered opinion

Two Toro and four Robo conversations need a prior opinion as well as a matching word class. Each starts with one ordinary lesson, then repeats the word to answer the 19 eligible questions. Robo's rank 18 (zero based) also needs a negative answer to trait nine. The tests check both refusal and cancellation of the next word. Each must return directly, record one use of the original word and leave row 164 free.

## A third lookup in an ordinary conversation

Two Toro, five Robo and four Usagi conversations have a third word check that earlier profiles only continued past. Each case teaches two separate words. Six cases also answer 19 questions for each word. Two independent continuations reach the third lookup after using both retained rows. Declining the request and cancelling its editor both return to the owning caller and leave row 165 available.

## Empty requests in the second player profile

The profile's row 600 changes the direction of Toro's verb question and the name filter in Robo's comparison. Other tests already exercised the replies with matching lessons for both profiles. Here a newly entered room with the second profile has neither word. Each topic must allow an immediate refusal or a cancelled editor and return with the first free row still available.

## The second visit to Toro's question about a person

Toro's first visit to rank 970 stores an answer in two independent flags at bit 86. For each of the two answers the ordinary selector consumes 100 intervening draws. On the next eligible visit it offers the name editor if there is no suitable word. A refusal and a cancelled edit must both return without adding a name. The test looks up the current rank on a copy of the pool, then checks the selector consumed it on the live conversation.

## One classified city in Kaeru's notebook

One free place lesson and its trait answers start with an unclassified place. Kaeru asks about the place and the city answer changes its detail from 32 to 96. A new city-only story consumes the row and returns directly. Three different city and country comparisons now make it past the city lookup and need the missing second word. The six refusal and cancellation paths are separate visits from this state.

## A learned place after Usagi's deferred announcement

The original show lesson is followed by the queued announcement. One of the fourteen announcement cases keeps the actor and word table at the actual return. The ordinary selector then draws a separate conversation whose initial rank was 296. Row 163 matches the location lookup, while the second filter is empty. The later question must allow declining or leaving the editor without losing the place.

## Refusing a word and leaving the editor

The headless room tests now pair declining a word request with opening the editor and leaving it empty. Across the five residents, 114 pairs reach 113 distinct sites. Toro revisits one after each of two previous answers. The test reader checks the roster position, order of lookups, helper call, result read and selected branch against the same actor trace. It emits aggregate counts and a digest of ordinal choices. Inu has no supplemental pair. His existing topic tests already take both paths at all 102 of these lookups.

## Word requests in ordinary conversations

The topic reader finds 1,361 checks in 1,197 of the 3,118 ordinary topics. It accepts a direct call to the resident's word helper followed by the result read and the zero test. A known word takes the jump. A missing word continues to the request. The map uses the original conditional outcomes and an ordered position mask with a boundary for every ordinary topic. Calendar and helper procedures are outside this subset. The additional breakdown contributes no new sites to the parent count.

## Word request regression checks

The source reader checks the five lookup continuations and their owners. Each supplemental request summary must immediately precede the matching command trace. Synthetic regressions reject crossed topics, skipped lookups, a missing editor exit, another actor's call frame, changed branch results and the same number of word checks moved to different positions.

## Find a word check on the coverage map

Select Word checks in Conditional jumps to see only the ordinary topic branches that ask for vocabulary. The grid preserves the resident, original procedure and conditional ordinal. Keyboard navigation, the procedure link and the return link stay in this subset when available. Totals distinguish a known word, a missing word and both outcomes.

## Vocabulary checks on the README map

The README plots each word lookup below its parent conditional grid. Green means both the known and missing paths ran, blue means only the known path ran and amber means only the missing path ran. Each resident has a separate panel. The script totals and the top badge continue to count the original conditional once.

## Usagi's single-use questions

For 21 ordinary topics, the first answer sets the corresponding history bit. The test lets the dispatcher draw 100 intervening topics before it selects the same entry again. The script now returns a refusal and the dispatcher selects a replacement. Each second visit runs on both the live state and a fresh contact owner restored from the history and ordinary selection tables. This is an in-memory restore of those tables.

## Toro's remembered answers

The first and later visits traverse the original dispatcher for three Toro topics. Each exclusion interval takes 100 selections across 99 completed conversations, including one redraw. Both live and restored histories retain the first-visit bit. The original procedure returns its refusal, the next topic runs and the actor returns to the room.

## Remembered Robo topics

These five Robo topics mark the answer before returning. After the same 100 intervening selections, trying each topic again reaches its own refusal and the dispatcher successfully redraws. The branch and return are checked twice at each site, with the live actor and after loading the saved contact history and selection ring.

## Kaeru's single-use vocabulary questions

In each of seven separate conversations Kaeru opens a word editor. Leaving it empty keeps the question available. Completing the lesson writes row 163 and the topic's first-visit flag. After 100 other draws, both the live character and a separate contact-table restore now decline that question. The script chooses another topic and returns. These checks cover 14 replacement conversations.

## Robo's second greeting

The first and later meetings enter the same topic and return directly in each of seven cases. After the ordinary exclusion interval, Robo reaches 9FF6 and skips the first greeting. Five cases continue on a line shared with the first meeting. The other two give returning players their own line. The test checks the actual message positions, history bit and direction of the conditional.

## Robo's follow-up conversations

The three ordinary questions require bit 70 in Robo's first flag table. Before the lesson they return a refusal and a replacement topic runs. After learning the name of a shop other than a restaurant, rank 269 is deferred and the new word is present but the flag is still clear. Both replies in the later story set it. Each of the six follow-ups must select a direct answer and display the correct message.

## Contact history in the verification report

The report checks the order, actor and counts for the repeat visits, including the number of intervening conversations and the restored histories. It also checks the trait answers on the way to a word request, Kaeru's follow-up after the city lesson and the two sets of Robo follow-ups. A record with word checks must report these observations for the same companion. Inu participates in the lesson sweep but has no single-use topics in this group.

## Room contacts after an initial refusal

The condition runner separates 705 first-choice returns from 1,644 contacts that finish on the second choice. It also checks one June contact that succeeds on the third choice and another that requires the backup. The program trace covers each contact from the initial selection through the return, including the declined subjects. Protected exits and later replacement answers cannot satisfy a first-choice case.

## Selection paths in the procedure map

Each procedure gets four independent marks for contacts that finished on the first, second or third subject or on the backup. The tests verify the original dispatcher, the retry jump and the two different exits. A mark records participation in the whole conversation. It does not assert that every subject in the trace accepted. The condition count is the union of command positions. The first-attempt count stays separate.

## Selection report regressions

The report tests exercise all four exits and reject missing, duplicate and foreign contact traces. A small overlapping example checks that recording the same command under several outcomes adds just one command to the total. The per-procedure marks preserve those different outcomes.

## Following a subject change on the map

In the interactive map, open Topic selection and choose Explore procedures by selection. The controls show all outcomes, first choice, second choice, third choice and backup. A procedure can participate in several outcomes. Its square stays in original script order. Color and command totals cover all groups that reached it. Selecting a square shows which of the four outcomes it participated in.

## Selection paths at a glance

The After a decline strip on the README map covers 107 procedures in 2,351 controlled contacts. Each companion panel counts procedures seen in a retried conversation out of those seen in the condition tests. Blue indicates a procedure visited in both a first-choice contact and a retried one. The eight purple cells occur only when all three draws decline. These contacts are a subset of the script checks and do not increase the denominator of the badge.

## Toro remembers the answer about heartbreak

Give Toro an action through a regular lesson, then answer the question about a breakup. Accept a name, say no or back out of the editor. On cancellation Toro remembers the initial answer but leaves the question open. After 100 other draws, verify both recollections and the new offer on a cancellation. Each case runs with current room state and again from the exported contact, selection and dictionary tables. This is a component restore within the test.

## Toro recognizes a visitor in the partner question

Answer both relationship questions with a new name, an existing local visitor and the name on a received card. The ordinary editor learns a new name only in the first case. Check the relationship fields, answer history and the different replies for an introduction and a reunion. All six exchanges use the selector and return to the room on local component data.

## Two birthdays in a Robo conversation

Robo asks about a birthday from the local card interview. Run both answers with the birthday of the visitor, the player, both or neither on the current room date. Set the profile at adoption and move the component calendar over New Year. Check the different lines and the final prompt that is skipped on the birthday of the player.

## What Robo learns about school and work

Use two sets of answers to the group one questions. Each runs the full catalog of 20 selections. Then ask about school, work, adulthood and a meal. Repeat the ordinary questions with no catalog answers just before and on the 21st birthday. Check the two alternatives at each of four age prompts, 20 direct conversations and four replacement topics.

## Toro chooses words for the player and a friend

Visit five topics on each player profile. Teach a friend of the same gender for one question and play 100 intervening draws before a follow-up about a person. Check the conditional instruction and its actual successor on each path, including the cases where the selected wording is assembled later.

## Robo at the birthday thresholds

Use an adopted birthday and the ordinary age calculation on adjacent dates. Robo changes the food reply on the 20th birthday and the proverb on the 23rd. Check the three-option food prompt, the two-option follow-up to the proverb and both player branches after a shop lesson and its trait questions.

## Whose name Usagi is asking about

Play seven topics with both player profiles. One asks about a friend. The first decision belongs to the learned entry and the second uses the player only on one side of that test. A separate conversation uses the learned person alone. Give the player and that person opposite values and check both outcomes.

## Wording in the Inu conversations

Run sixteen conversations on each of two profiles. Include a second question after the game chooses the middle variant and teach an occupation when asked about a partner. Verify the selected message and exclude the other one in both cases. The setups supply answers and bounded draws in a local test.

## Two ways Kaeru addresses the player

Complete the profile set with Kaeru. Use both players, select the same ordinary question in two independent rooms and check the first instruction after the wording decision. Across all five residents the component now checks 31 distinct sites in 30 topics, with an additional friend case for Usagi.

## Lesson and player profile checks in the report

The report checks the companion and count for both player variants and keeps the card interviews ahead of the birthday responses. A missing, extra or altered result invalidates the run. The profile suite includes 62 direct conversations with both forms of address plus separate checks of dating, work, school and birthday replies. These are local component runs.

## What Toro wears in September

Teach clothes and an illness in separate rooms each month. The script starts asking for autumn clothing in September while still warning about heat at night. Check the learned spelling, return and exact line in each branch. The calendar subset now covers 48 conversations and 72 answers.

## Inu checks the date before discussing study plans

Offer Inu both replies on days 9, 10, 20 and 21 of each month, plus four dates around February and the year boundary. All 104 visits check the day prompt, the date on the second button, one of three study plans and the return to play.

## The sale sign in Kaeru's date question

Kaeru asks for the date, describes the start, middle or end of the month and advertises a sale. Both replies on 52 dates must name the month and use the spelling of the selected item. Inu's 104 study-plan visits run alongside the 104 sale visits.

## Inu estimates a finish time

Both answers must show the room clock. Exercise all four duration draws at each hour and check the finish time in the actual line. Of 192 conversations, 36 cross midnight, including a finish exactly at midnight.

## The two hours when a snack topic is declined

At 03:00 and 15:00, Toro and Kaeru decline the topic. Trace the first return, the next draw and the replacement's return to the dispatcher. At the other 22 hours, check the hour in both lines and all four combinations of clock and snack answers for each speaker.

## The first minute of day three

Follow both subjects across the last minute of day two, the first and last minutes of day three and the first minute of day four. Both early visits must select another topic. Each of the twelve later visits must show the correct day and follow the selected answer to its own line.

## One activity for each remaining hour

Teach an activity, answer its 19 trait questions and select the hourly plan on day two. For hours 0 through 22, alternating minute 0 and minute 59, the line must name that activity and show the number of hours left. Repeat with the other clock answer. At 23:59, check the return and the replacement topic.

## Timed questions in the dialogue report

Require the two snack-time rejections from each speaker, the two day-two declines and the final-hour rejection. Record direct visits and replacements separately. Exclude an incomplete question or missing replacement from both counts.

## Inu asks about childhood memories

Choose the second answer in each question about manga, animation, television, idols, sweets, songs, films and toys. Check both sides of the age test using two player birthdays one day apart. Require the exact branch and the matching reply, including the displayed age on the younger path and the age in the television reply.

## The age check on Toro's recipe

Before the birthday the first subject must return without showing the recipe and the replacement must finish. On the birthday the same subject must accept all four combinations of answers and finish with the proper closing line.

## What Toro remembers from the first day

Play the 18 calendar callbacks with four combinations of answers about relationships, school and work. Reuse each resulting player record in the topics about skipping school or work and an argument. Follow both replies to each question and check the wording selected from the current script.

## How Usagi asks about school and commuting

Answer all twenty first-day callbacks in two rooms. Usagi uses past or present tense for two questions about school subjects, reacts differently to the third answer in another conversation and uses school or work as the destination when asking about transport. Check all eight returns.

## Inu remembers the player's routine

Let each of four first-day calendars finish all 19 callbacks. Use those player records for five ordinary conversations, including different replies about family, taking a break and snacking at work or while studying. Check the actual branch or displayed word in each response.

## Inu asks what helps the player relax

Teach an activity after the first-day interview and answer all nineteen trait questions. Submit it in the two free-time conversations. Check both player profiles and the exact operand that supplies the written word.

## Toro talks about next month

Verify the current and following month in the conversation about feeling low. Follow both prompts to a real return for each combination of replies, with all twelve calendar months in separate fixtures.

## The television show Toro missed

Use a new word for a person and compare the title, clock and show start time after every combination of replies. Exercise all three offsets at every hour and count the 36 cases that cross midnight.

## Inu subtracts four years from the player age

Try the third, fourth and fifth birthdays. For both follow-up replies check the printed age and the exact branch after subtraction. Ages three and four both give zero for different reasons.

## Inu asks about old comedy routines

Add the comedy conversation to the birthday checks. Declining to enter a line at age fourteen should mention the current age. The same choice at fifteen should ask about interest in old jokes.

## Inu checks the names already learned

Teach a name through each of the six relationship choices. Distinguish both predicate groups and check the initial request or the return to the ordinary topic selector, including which new topic actually ran.

## A station name carries over to the flea market

Run all three purchases before and after the station lesson. Require the second station filter and the exact operand that introduces the place. Match the chosen answer to the purchase in each reply.

## Kaeru remembers an activity and a family name

Teach an activity, answer its trait questions and add a name. Test four relationships and distinguish the actual name operand from the default term for a family member while keeping the activity unchanged.

## Toro names the organization in the bonus story

Teach a name through each of the four organization choices. Follow both replies, check the selected noun in the closing line and verify the word still belongs to the same learned record.

## Usagi remembers who went to the party

Teach two names in separate rooms and verify the profile filter. For each answer confirm either the same learned record in both lines or the generic phrase followed by a pronoun.

## Robo asks who won the match

Teach a large animal and a small robot. Provide a different animal either immediately or after Robo rejects the familiar name. Check all four combinations of guess and winner in both cases and require the new animal in the result.

## The market is part of the invitation test

Read all three choices with a name and all three without it from the invitation test. Reject a missing or duplicated line and any reallocation of the six visits between cases.

## Decision coverage in ordinary conversations

Count conditional instructions owned by a conversation entry once, even when it runs repeatedly. Count a branching topic as paired only if every local condition ran both ways. Keep topics with no condition separate. A shared helper can have its own decisions. The new reports also require the lesson, interview and calendar tests for all five companions.

## Which ordinary conversations still have a gap?

Choose Ordinary topics under Companion programs. Filter topics with missing outcomes, open the first gap and follow the link back to its procedure. A separate filter keeps topics without local conditions out of the denominator.

## The ordinary topic grid in the README

Each square follows the conversation order for that companion. Green means that testing reached both outcomes of every local condition. Amber marks missing outcomes. Gray marks topics without a local condition, which are excluded from the count. The interactive map links amber squares to the first gap.

## Inu and the pink thread

Teach Inu a gift and its positive traits, then introduce two people in separate visits. The relationship controls whether the person appears in the story. Both answers reach the final line and return in each version.

## The same reading with two spellings

Give Toro the same reading in two free lessons. The hiragana form leads to a replacement conversation. The katakana form reaches the original question and both answers use the learned row. The kanji form already belongs to the starting dictionary.

## The thread and romance reports

Check the spelling decline and the two accepted answers separately. The Inu report requires the nineteen positive gift traits and an even split between the two story versions. Reject missing, duplicated or mislabeled results before crediting their outcomes.

## The full conversation after a declined subject

The conversation runner records commands only after the subject and its replacement return to the dispatcher. It checks the original choice, the decline, the second draw and its return. Protected exits stay separate from retries.

## Vocabulary groups in the command report

The report keeps the two first-attempt sources and the seven replacement groups in each procedure. It counts shared commands just once. The validator checks the runner, group order, input sizes, visit flags, overlap and the measured procedure sets for every companion.

## Follow the second conversation by vocabulary

Use the link below the topic map to see which procedures ran during a completed conversation that started with a decline. The selected vocabulary group follows the link. A shared procedure has one tile even when several groups visit it.

## Two different retry counts in the overview

Topic selection uses all seven vocabulary groups. The next comparison of first and later choices uses a separate set of controlled conversations. Its procedure totals include both the declined subject and the eventual response.

## The reading question follows the current destination

Each companion learns a word at home and another on a return visit. The first reading question at school should use the word linked there. Once that reading is confirmed, the same request falls back to the home word. After an employer visit the ordinary home order applies again. All five actors previously used home order while away.

## The two words and their use counts

Each test records the two selected row numbers and the scene where the character asked the question. The chosen row must gain exactly one use and the other row must remain unchanged. Reject a missing reading, a reversal or a correct row in the wrong scene.

## The five destination selectors

The script index checks both lookup procedures after normalizing the actor-specific table addresses. It also checks the active descriptor, output array and the four predicates independently. Only the data supplied for this installation is read.

## What Toro plans to buy

When the player has not bought anything recently, Toro can ask what they plan to buy. Cancel and teach a wearable item on separate visits. Check the exact menu sequence, the return after cancellation and the spelling Toro repeats from the new row.

## Where to buy it

The next shopping question accepts an item and then a destination. Cancelling just the second editor keeps the item. Finishing both leaves two different words. The test checks the rows and spelling used when Toro mentions the place and then the purchase.

## What the player likes about their face

The two lessons put opposite answers to the same trait questions on different body parts. Check both masks, the last spoken word and the two editors separately. Cancelling the second question leaves the traits of the first word intact.

## The action star and the title

Inu asks who starred in an action film and what it was called. Check both name substitutions against the name field, then the title against the spelling of a separate word. The test stops at each editor on independent visits before completing both.

## The matchmaking question

For both answers, compare two profiles with birthdays one day apart. Before turning twenty the player hears their age. On the birthday, the first answer leads to a remark about being in their twenties. Declining still prints the exact age.

## Feeling older

For the first answer, Inu adds ten to nineteen but subtracts ten from twenty. The second answer quotes the actual age. Check both calculations, all four replies and the common ending about getting hurt.

## Timed changes between all 19 room tracks

The timer has 84 combinations of a current track and a draw across four groups. Skipping the current track gives 73 distinct ordered pairs. For each draw, advance the private sample clock to ten minutes, prepare the chosen track and inspect the two consecutive streams. Compare the dry track with its reference hash and check both channels of the steady loop, the outgoing tail and the new track. Check the last sample of the tail, the replacement queue and the first wrap in the new loop. The comparison covers 254,239,301 stereo frames before device playback. The separate room input test still exercises the menu delay and the two following selections.

## Overlapping voices during a track change

This queue test distributes all 283 available effect keys over 84 changes. One microsecond before each tail ends it also starts the character channel. Compare both PCM channels, queue generations and buffer identities. At each effect deadline check the previous sample and the finished state while the next song plays. All 367 voices must finish. The controlled overlap tests the Windows queues without assuming these effects all occur during ordinary room music changes.

## The music transition report

Check the numeric report against the queue and sample totals, including every tail and every independent character start. Reject missing or duplicated sections, altered fields and noninteger counters. Earlier records still load as history.

## Who controls the room at the next music change

Separate a menu request with free controls from the same deadline during an invitation. Finish an expiring idle pause before advancing the component calendar for the menu. In the independent invitation scene the same conversation retains control and the previous music queue continues. Record the before and after playback positions for each timed draw.

## The sample cursor for every room track

Recompute the ten-minute sample cursor from the nineteen loop boundaries. Match each draw in order to the track, outgoing frames, first restart and simultaneous voices. A missing row, a substituted neighbor or a wrong sample offset leaves the run unverified.

## The menu and invitation checks in the run log

Tie the free menu to its current live track. Require the independent invitation to retain the controls, with the same song and no pending replacement. Missing rows, mixed sessions and a swapped menu result invalidate the record.

## The room soundtrack by time of day

Read the current track down the left side and the draw across the top. Each tile contains the next track. Fifteen draws skip the current song. The selected tile shows the observed cursor, fade and loop in PCM frames and the number of simultaneous effects.

## The music matrix on the README map

The overview carries the same 84 cases as the interactive map, grouped by the time of day. Blue means the random draw matched the current song and the next track played instead. Each square represents one draw, including draws that finish on the same pair of tracks.

## The scope of the silent music tests

The queue checks compare the music and effect samples sent by the game. They cover the first wrap of each replacement track and the end of each voice. Other scene triggers and the final operating system mix stay open.

## When all eight answers are known

The check re-enters topic 903 through the live selector. Every answer updates the same word that Toro showed. After eight distinct words and 800 intervening draws the list is empty. The next visit takes the scripted refusal and another subject returns control.

## Two answers for each of 48 words

In topic 951 Toro asks twice about each word. The second answer records the trait. Forty-eight real visits consume the available words, with 4,800 intervening draws under the ordinary history rule. On the next visit the topic declines before either question.

## The last eligible word in a set of 62

Run the question to the end of its candidate list with alternating replies. The test checks the displayed word, its answer bit, all 62 exclusions and the actual refusal followed by a different subject. The 6,200 intervening selections use the same history as the ordinary contact.

## The three completed trait histories

Require 118 distinct word and trait combinations across three independent histories. The topics receive 166 replies in all. Their 11,800 intervening draws occupy 11,682 contacts because some conversations select more than one subject. The counts exclude the subsequent retries.

## The name in Kaeru’s childhood story

A local introduction and a received card can have the same name. Only the received card qualifies. All three replies return from both openings, including after a dictionary restore and after deleting the card. The test uses two local profiles and makes no network connection.

## The five states of a friend card

Require six answers after receiving or reloading a card and nine answers without a qualifying card. The local name alone, a blank notebook and a removed card each account for three fallback replies.

## The first lessons after a companion leaves

Every companion can arrive with a letter from any of the five, including a previous companion of the same species. Five controls start without a letter. The one-time memo appears during lesson one with a sender and lesson two without one. The greeting, gift and first diary check finish before the lesson trace starts.

## The five sender histories and a control

All five profiles check the slot without a letter and each of the five senders. An early or late memo, repeated answer, missing sender or changed greeting count prevents a successful result.

## The player's town

All five companions ask for a town, accept the edited name and use it in the first reply. Usagi and Kaeru each have two possible replies. All seven paths check the place classification, the residence flag and the return from the script.

## The town in Kaeru's creature question

After each of the two answers to the calendar prompt, declining to name a creature makes Kaeru refer to the current town. A fresh profile skips the two location lines. The two paths rejoin at the same closing line.

## Evidence for the place the player lives

The report checks the active companion, accepted place and number of possible responses. Kaeru also requires two town references and one conversation on a profile without the town. Each lesson result carries its own counts.

## Declining a link to the current place

During ten repeat visits, each companion accepts one association and the player declines the next. The declined word stays in the notebook without a place. At school the linked word goes first. Back home the earlier word goes first. Both routes use the new unlinked word third and increment its use count once.

## The third reading at each stop

The test log checks each destination, the previously selected word and the scene where the third word was read. A missing, extra or reordered reading fails validation. These ten readings belong to the same ten visits as the earlier pairs.

## The same place twice

Respond to Toro with the same spelling and reading as the active location. Both names appear in one message. The script recognizes the duplicate without creating a row or linking the word to itself. The visitor still delivers the second souvenir and the room returns home.

## One more gift trial and its services

The first ten trials remain separate. The additional case contains the original name check, the second souvenir, one editor and a single return. The reader checks the actual service list, including GAME21, and refuses swapped gifts and duplicate lines.

## The last free space in the bag

Each of the five outing scripts faces both limits. With 170 gifts it refuses the delivery before the visitor arrives. With 169 the first souvenir fills slot 169, the inventory opens at that slot and the four warning lines precede the common farewell. The tests compare the fields and both strings of every earlier item.

## Two capacity outcomes per companion

The reader checks the companion, previous count, slot, refusal, warning, service list and home transition for each visit. A refused gift retains 170 items. The last vacancy case adds exactly one. The two existing saved visits still track their own item IDs.

## Temporary installations during souvenir tests

Four private installations suffice for a branch that used to keep up to sixteen. The test removes the cold viewer before placement, releases each trip on return and rechecks the input save between branches. An interrupted trip also releases its files.

## Discarding a souvenir on arrival

Choose the second gift with only the final slot open. Decline the discard question once, return to that action and confirm it. Event 16 frees the same slot. The script sees the missing item, uses the companion's discard line and closes the conversation. The other 169 items keep their original data.

## Which souvenir was removed

The report connects each second gift to the declined question, the subsequent discard event and the empty slot the conversation observes. This is a separate script and inventory check alongside the two independent cold visits.

## Counting souvenir outcomes

The five gift checks include 49 script trials. Toro has 13 and each of the other four companions has nine. The room tests also use two cold visits per companion, one for each answer. The slot number in a script trial is zero-based. The first 169 gifts occupy slots 0 through 168.

## Two gestures for a guest question

Each of the five guest topic tests follows a visitor who teaches a word and writes a custom question. A separate conversation reads that question, displays the two gesture labels and accepts a pat or a flick. Both paths check the requests reaching the actor, each script's reply and the return from the conversation. Restoring the two tables preserves the selected answer, the visitor's ownership of the word and the unrelated question. This is a local component check. It does not involve a second machine.

## Typed replies to a visiting friend

Each companion also accepts an answer through the third choice. The test supplies text at the script's editor boundary. Canceling once reopens the same question with the answer field still empty. Both the direct reply and the retry require the quoted text in the spoken line and the unquoted input in field 6 after restoring the question table. Keyboard rendering and delivery to the returning guest are separate checks.

## Verifying each guest response

The reader checks the four reports in order for every companion. It requires the guest row, the taught word, both motion requests and the exact message count. That includes Usagi's extra line after the flick. Together the 20 paths contain 105 accepted choices, 96 lines from the question to the closing remark and 20 checks after restoring the tables. Their counts stay separate from the original guest visit matrix.

## Returning visitors hear the stored reply

After each of the four player responses, the test invites the visitor back through the normal local menus. The visitor hears the actual question and the matching pat, flick or quoted text. The script clears all seven fields before the next menu. Opening a new question then uses the released slot with no old answer. Canceling it leaves the word, the visitor's second contact and the unrelated question intact. These 20 returns run in memory with no peer or device requirement.

## Matching deliveries to the reply that produced them

Each reply must be followed by its own second visit in the trace. The single-line pat ending gives five messages including the question sequence. A flick or text reply gives six. The verifier checks 23 messages per companion across four visits and rejects a missing, duplicated, reordered or mismatched return. Clearing, reuse and cancellation are verified separately from the original question.

## A full friend notebook

Fill slots 601 through 699 with distinct locally offered cards. The first menu allows cancellation or continuing with a full book. Continuing and selecting a new guest produces each companion's refusal and no visitor contact. Both paths check all 700 joined rows against their starting contents after the conversation reset of field 11, including tagged zero in previously empty cells. No real peer or user notebook is needed.

## One free friend row and a repeated name

Remove exactly one guest from the full notebook at absolute row 601, 650 or 699. In each introduction the player first supplies a name still in the book. Its owner is near the end of the search. The companion warns the player and opens the editor again. Only the next name fills the vacancy. Check the relationship question, one visitor contact and all 98 neighboring cards after restoring the dictionary and questions.

## Full notebook records by companion

The reader separates refusal with no contact from a successful new introduction after deleting one guest. Across five companions it checks 10 full-book paths and 15 replacements with 1,470 comparisons of unaffected neighbors. The same 98 neighbors are checked per replacement. They are local synthetic identities, not a population of network users.

## Local guest tiles

The Guests section has one row per companion. Use the arrow keys to inspect four deliveries, two full-book responses and three replacements. Each tile leads to the corresponding guest topic test. Its source link opens the tested C++ scenario. These are parts of existing tests, so they add no requirements to the headline counts. The section hides when results no longer match the source.

## Local visits in the README

The README shows one square per local outcome and companion, using the same order as the Guests section on the interactive page. The set covers four deliveries, keeping a full book when declining or trying to add a guest, and three successful refills per companion. A missing companion hides the section until a new full record is available.

## Birthdays on received cards

Each companion receives a card with a January 1 birthday. In separate scenarios the guest hears their name at 00:00 and 23:59 on January 1. The minute before and the first minute after the day give the regular farewell. A repeat visit at noon reads the restored dictionary and question tables and skips the greeting. All five visits per companion use the scripted closing menu. The tests supply calendar inputs directly and leave the system clock alone.

## Guest birthday records

The guest test reader checks the five visits in each companion's trace. Ten birthday visits produce 62 greeting lines across the five companions. Ten visits on adjacent dates and five repeat visits produce zero birthday greetings. A missing record, a duplicate greeting or the wrong companion's line count invalidates the report.

## The guest calendar on the map

The January 1 birthday grid shows each companion's two matching visits, the same-day repeat, and the two adjacent dates. Each column represents one check in a local guest test. Use Tab to move between the conversation and birthday grids. The arrow keys move within a grid. The selected tile shows the guest card outcome and links to the registered test and its source.

## Birthdays in the README

The five squares at the end of each companion's row show visits on December 31, the first minute of the birthday, a repeat at noon, the last minute of the birthday on an independent card, and January 2. A regular farewell is the expected outcome on adjacent dates and on the repeat. The two fresh birthday visits include the greeting.

## The school word game

After a return trip to a learned school, each companion first plays with three associated words and then with fifteen in an independent branch. The game announces all three or stops at the eleventh, with a numbered line for every answer. A word learned at home and a word whose association was declined stay out of both lists. A full bag leads to two different responses and leaves the companion at school.

## Answering the school question

The companion asks for a related word at school. Giving the place itself triggers a three-line response. Entering the word learned at home adds it to the school's group and names both in the response. Both branches use the three-choice request, the editor, the full-bag menu and a return to the same scene. Reloading the dictionary and question tables preserves the original rows and the expected links.

## The next round uses the answer

The player can offer the word whose link was declined during its lesson. This attaches that word to the school. Play another round after restoring the dictionary and questions. A repeated school yields the one original linked word. Giving either the home word or the previously declined word yields two linked words, including the answer. Across five companions the test checks 15 replays and their 25 spoken words.

## The school checks in each invitation test

The five home offer tests check ten independent rounds, fifteen answers to the editor and fifteen subsequent rounds. After reloading the tables, each game speaks exactly the words linked to the school. The reader rejects missing or repeated records, mismatched places, a wrong spoken count or a return on another scene. These local runs exercise the controller with the inventory at capacity.

## Two sides of a card exchange

The room test follows both residents through eleven card forms and four deferred requests per pairing. The sender and recipient each have a native program trace. The owner check uses the two script identities in the meeting and the return from each conversation. A separate keypad cancellation and a subsequent birthday probe stay outside those traces. Each actor has five masks including the original partner topic pool. Overlapping instructions count once in the coverage map.

## An unanswered report on a new friend card

The sender removes a card while another resident holds a reply. The returning card starts a first interview and leaves that answer pending. Four cases per pairing cover a disclosed date, a declined birthday and two relationship answers. From each unread row, both reactions show the prior reply, clear the old row and offer a fresh request. The two sides then meet at visit counts two and four. The recipient answers again. These 40 continuations use local game state and the card handoff, with no network or disk transfer.

## The second reply can change

The recipient gives a different answer to the same question. A date replaces a refusal or a refusal removes the date. The two relationship replies also switch places. Each pair reports the new reply back at visit counts three and five, reacts and checks both question queues are empty. The 40 continuations verify the new text and the birthday field on the sender's card.

## Counting a changed reply on a returning card

The log reader requires the exact resident pairing, original and replacement responses, both reactions, visit counts and two empty queues. There are 20 unread cases, 20 birthday reversals and 20 relationship reversals. The original 55 immediate reports and 20 deferred requests have their own counts.

## The five conversation traces for each resident

A current run needs the topic pool and four exchange roles for each resident. The record checks the native runner, reply totals, visits and changes of answer. The map can report how many commands each role ran and which of them had no earlier owner. A zero contribution can mean all those commands already ran in other tests.

## Exploring card exchanges

The Cards section has 25 program tiles and 40 changed answers. Select Ask or Reply under Direct or Deferred to see the resident, the other participant and the number of commands reached. The changed answer grid names each respondent. Both reactions link to the room test and its source. Use arrow keys within a group or Tab to move between them.

## The card exchange strip in the README

The static map shows one partner pool, both sides of two request paths and eight changes of answer per resident. The colors distinguish those five roles and outcomes. This strip shares its observations with the interactive Cards section. It adds no features, Windows requirements or test registrations.

## Shorter lifetimes for visitor test data

The visitor and guest lesson tests keep only the save donors they still need. After checking both sets of files, they release the previous installation, retaining shared parents through the last branch. ExitStack also cleans up on errors. A failure during the third launch tests that the original save and the shared media survive.

## Sharing a remark on the next visit

Start with an empty five-entry notebook and one acquaintance. In each script an ordinary topic writes a private remark. Usagi learns a word and gets the same word back through the editor. On the next visit the guest consumes the note before speaking. Four pairs of answers per resident check the actual text in the third of four messages, the return to play and an empty notebook. Each pair starts from the same saved-in-memory conversation state.

## What the visitor says after telling a secret

Restore the full contact tables before the second visit and the spent tables before the third. All four reply pairs run against the same acquaintance for each of the five residents. The third visit plans its quiz from the current vocabulary, including the word Usagi learned. It takes the four standard messages without repeating the private remark. This checks the table round trip in memory.

## Checks on the guest remarks

Every guest test reports its own ordinary topic and the two answers for each of four return visits. The checks reject a wrong resident, missing or reordered pairs, a remaining note, a repeated secret, or an incomplete third visit. Historical results without this check do not contribute these counts.

## Shared secrets on the guest map

Four columns next to the birthday checks show all pairs of answers. Selecting a tile identifies the ordinary topic, the guest and the later visit after the contact tables were restored. The two grids use the same keyboard controls.

## The guest strip in the README

The guest strip now has 18 tiles per companion. The last four cover both replies to each of two prompts and the follow-up visit. These are paths in the five existing guest tests. They do not change the overall feature count.

## The first question across three saves

The preparation, confirmation, removal and duplicate-name checks now keep only two temporary installations beside the original donor. The next launch reads the previous six files before that folder is released. The tests also interrupt the duplicate check and confirm that all temporary paths disappear while the original save stays unchanged.

## The first five presents for each resident

Exercise all 25 choices both on a fresh adoption and after a previous companion left a letter. Keep each gift or decline its removal once and then discard it. Event 16 frees the first slot. The script sees that vacancy, reacts in its own two or three lines and sets mood 1. Keeping the gift preserves its fields, name and description. Each of the 100 introductions returns with exactly one diary request. These are component runs using the room actor and inventory.

## The gift script for each resident

Keep each introduction separate from travel and guest exchanges. Collect both choices across all five draws with and without a previous letter. Each command and each branch must agree with the corresponding actor script. The trace is cumulative for that resident, so one draw never receives credit for all the others.

## The first inventory visit in the report

The test reads its candidate order from the local game and compares all 100 outcomes in order. The report checks a digest of those 25 identities and retains only outcome masks, counts and script coverage. Each discard has two spoken lines, or three for Inu. A missing selection or a single changed field rejects the record.

## Opening gift choices on the interactive map

Five numbered draws per companion lead to a kept or discarded present. Compare the first stay and the stay after an earlier resident left a letter. The panel links each choice to its test and separates the outcome from command totals for the whole introduction.

## Opening gifts in the README

Each resident has twenty tiles in the same order as the recorded paths. First come five pairs for the initial stay. Then come five pairs after a letter. Both the interactive grid and the static image omit this section without a current and complete check.

## The previous companion's letter on day four

All five readers receive a letter from each of the five previous companions. Each pair gets both replies after loading day four and both after passing midnight in the room. One actor can succeed a previous companion of the same species. Check the two questions, diary text and descriptor, return to activity, manual System save and independent cold read with no duplicate letter. The component supplies a prior adoption and a day-three slot. The installation and save are temporary.

## The letter script and the saved diary

Each reader has twenty return-letter traces. Check the sender-specific page against the digest of that reader’s five descriptors, and require every script trace to be nonempty. The program map counts their union once in the invitation group. Each trace starts in the mounted room and ends at activity resumption, before the explicit save and independent reload.

## Day-four letters on the interactive map

The row identifies the current resident and response. The column identifies the earlier companion. Both tables link to that reader’s own test. Letter and first gift choices share the same keyboard controls. Actor totals are unions of commands over the whole set of twenty visits.

## Day-four letters in the README

The first pair shows both replies after loading day four. The second shows them after midnight in the active room. Each of the five readers has one set for each possible sender. Every visit includes a manual save and an independent cold boot reading the slot without replay.

## The sixth visit

After an introduction and a second meeting, the same visitor completes quizzes on visits three, four and five. The automatic question list then grows from five to six options. For each of the five companions, try an activity, a destination and a meal. Match the dictionary spelling inside the question and both responses to the saved guest and question tables. Each of the six alternatives starts from the same five-visit state. No peer is involved.

## The seventh visit

Restore both tables after each sixth visit and submit the same invitation again. Check the actual branch that recognizes the earlier question, the skipped offer and the call that picks one of nineteen player traits. The same word's usage increases once. The old reply remains in slot two and the new question occupies slot three after another table restore. These are local guest visits.

## Checks on returning guests

The reader checks the first eligible activity, place and meal for the resident. For each subject, both choices must return on visit six. The next visit must recognize the same word and record a different question. Reject a missing, repeated or reordered line, a mismatched resident or word and a missing restore. Older results omit the invitation counts.

## The guest invitation tiles

The left table follows the initial six decisions for each companion. On the right each arrow opens the matching seventh visit. The detail names the word row and the outcome after restoring both tables. Arrow keys move within each table. Tab crosses between them. The section requires a complete current record for all five residents.

## The invitation strip in the README

Each resident gets twelve squares. For each of three subjects, show the first Yes and No and the return after each answer. The strip stays hidden without five complete local invitation reports. A repeat is successful when the game skips the old offer and records a different question.

## Remembering a relationship answer

Give a local guest two real questions on separate visits. Identify the guest through the request picker, hear the other report first and open the remaining relationship answer. Check all three lines and the actual decision in all five scripts, including all four original answers. Dismissing the reminder clears both questions. Asking again keeps just one new request on the original card after a restore. These are local guest records without peer transport.

## Verifying repeated guest questions

Require eight ordered reminders per actor between topics two and three in the indexed trace. Each shows three lines and ends with a restored card. Four choices clear both old questions and four retain one new request. Reject missing, repeated, misattributed and reordered results as well as a mismatched pending count. Older reports without these fields retain their original scope.

## Following a remembered answer

Choose an actor, the relationship answer on the card and the next action. The Reminders grid shows whether the local guest card cleared or retained one request after the other report played. Keyboard selection links each outcome to its guest test. The grid appears only when all five actors have complete records from the current revision.

## The reminder pairs in the README

Each actor now has four pairs of local relationship decisions in the code map. Each pair starts after the player has heard the other report. Dismissing the reminder clears both questions, while asking again retains one. These forty cases have their own legend and never add to the count of distinct script outcomes.

## Two missing words for roof souvenirs

Start on the roof with an opening gift and no words for the two souvenir groups. Teach a place and a person, either in one contact or by cancelling the second editor and finishing on the next contact. Check the intervening message, the menus, the two word matches and the unchanged bag across each dictionary restore. A subsequent gift contact can deliver item 112 with the place in its name and description or item 115 with the person in its description. Both choices reach the ordinary home transfer and inventory. The component selects the later contacts directly and does not measure their scheduling interval.

## Counting gift lessons and deliveries

The Toro gift test now has 23 script contacts. Six handle the lessons and four later contacts deliver the resulting items. Check each editor, restored word count, answer, intervening prompt and service list in order. The original cases, including cancelling without teaching either word, remain separate. The two cold inventory visits still come from the independent session test. Historical runs keep their original counts.

## Alternatives after a card exchange

Use the completed interview as the starting point for each previous-partner topic. For every interactive prompt, remember its script position and menu size. Advance the last choice with an untried answer and replay its prefix, checking each cursor, acknowledgement, exclusion and return. The five lists contain 182 topics. With the disclosed local card and fixed random stream they give 301 completed paths, including 119 alternatives to always accepting the first option. Other card histories and random streams can lead elsewhere.

## The source positions of partner replies

The room test independently reads each companion’s partner table in the installed DATA.BP. Check all 182 callback targets in rank order, including two Robo questions in a shared procedure and the extra question reached through Toro’s three-way table. The post-interview stream takes the third child. Compare every prompt position and every binary answer in the native trace with the resulting 301 paths. This check covers the selected local card and does not require another device.

## Recording menu depth for every partner topic

Each script rank gets one bit in exactly one of three groups. The controlled contacts contain 77 statements, 98 single questions and seven topics with two questions. Each rank must retain the same procedure and prompt positions on replay. The report checks all 301 completions, 252 confirmed inputs and 126 selections of the second answer. It rejects missing and extra records, changes of order and incorrect totals. A historical result without these masks cannot populate the new tiles.

## Exploring partner decisions

Open Card topics to see a panel for each resident. Each digit on a tile identifies the selected answer in order. A dash marks a path without a question. The arrow keys follow the current grid width, and Home and End reach the first and last path for the resident. These local conversations are counted separately from physical device checks.

## The post-interview route grid

The README separates the 301 partner conversation paths from the card exchange itself. Each resident’s block uses the callback order. A statement takes one square, a single question takes two and a second question takes four. This measures the recorded interview and control stream. Hardware checks and general decision coverage keep their own denominators.

## A familiar word in a visitor lesson

Teach each resident a word at home, then have a visitor offer the same spelling and reading. Each resident says the word before asking for another. Declining and leaving the second editor blank both preserve the original entry. Accepting a different word adds a second entry credited to the visitor. All three paths check the restored dictionary, including the first word's spelling, reading, type and attribution.

## Verifying duplicate word lessons

The current run requires three separate outcomes per resident. The reader checks the retry choice, editor and answer counts, word row, teacher and round trip in order. A misplaced line, an unexpected teacher or a repeated success cannot fill a missing outcome. Older reports without these fields retain their original scope.

## Word classes on a familiar outing

Of 383 invitations for open destinations, 142 ask the player to choose between related word classes. The five familiar-trip tests select all 582 rows on these first category screens from separate copies of the pre-invitation state. The 440 class selections check the new dictionary entry, its subtype, travel and return. The 142 Back rows reopen the editor. Cancelling leaves the next word slot free. These counts include the 142 first answers already used by the title-length checks. Later questions take their first answer.

## The first question at each destination

For each of the five scripts, the familiar-trip test reads the two word filters for the actual destination, decodes the lesson dispatcher and finds its first question. It checks every multi-category reply in screen order against the original question address, category mask and row count. The check covers the first category menu. It does not enumerate every possible sequence of later answers.

## What each outing answer teaches

Each invitation requires an ordered result for every row of its first category menu. The reader checks the question, follow-up count, written class and subtype, slot, trip outcome and restored word. Back must reopen the editor and release the slot on cancellation. Completed choices are counted separately from the title-length tests. The totals overlap and do not increase the number of registered tests.

## Exploring outing menus

Outing words groups the repeat invitations by resident, then by destination number. Each green square gives a category and the stored word fields after returning home. The blue arrow shows what happened after Back and Cancel. Each selection links to the resident’s own test. Old reports without the ordered choices omit this section.

## The outing choices in the README

Each resident’s block uses destination order and the menu order within an invitation. Green squares cover the chosen word, trip and return. A blue square ends each menu with Back and an empty editor. These local runs exercise 142 category screens from 383 invitations. They do not measure every conversation branch or a physical controller.

## Changing the word after Back

Each category that permits travel now gets a second path. The player chooses Back, replaces the draft and selects the same category on the reopened menu. The resident visits the same place with the second word, returns and keeps a single entry. The test checks the labels in order against the original script pool and confirms that the first draft never occupied a slot. The 142 separate cancellations continue to leave that slot free.

## The second word on the map

Show the second word after Back switches the same invitation rows between direct travel and a new editor followed by travel. The selected square stays in place. The number of replies and the description change for a replacement. A blue arrow always represents the one cancellation path for that menu.

## The two routes to a word

The README pairs the original visit with a second visit after replacing the draft. There are 440 pairs across five residents. One blue square for each of the 142 menus shows the separate cancellation. These are 1,022 completed paths through the first category choices. Later answers, physical devices and other routes have separate coverage.

## The full list in a repeat invitation

Of the 383 repeat invitations, 41 let the player choose any of the 18 categories or start over. The tests take each choice with the first word and a replacement, then start over and cancel on a separate path. They read the label order from the original shared menu and the prompt from its caller. The full menu and the shorter menus now account for 183 invitations, 1,178 pairs of completed trips and 183 cancellations. The 200 invitations without this category screen remain separate.

## Finding a word menu

The map separates the 41 invitations offering every category from the 142 with a shorter list. Each filter preserves the choice of first or replacement word. Within a menu the numbered squares follow the game’s list, with an arrow for the final option to start over. The README shows both trips and the one cancellation for each menu.

## The first question when the class is fixed

For 200 invitations the destination already sets the class. The next question can change a shop, place, action, food, object, or form of address. Some invitations go straight to confirmation. The five tests follow all 881 travel choices on both drafts and all 200 cancellations. The name menus check the five displayed suffixes against the current word and the saved form, including the separate editor for a custom ending.

## The first prompt on every repeat trip

The script check now covers the first word question in all 383 invitations. Seven kinds of follow-up cover the 200 fixed classes. Names in the list use the current draft. The test removes that prefix before comparing the five suffixes in order with the original menu. A custom suffix needs another editor even after replacing the draft. There are 2,059 pairs of visits and 383 cancellations. These choices do not enumerate all later decisions.

## Comparing all repeat invitations

The interactive map has resident and menu filters for 41 open lists, 142 limited lists and 200 fixed categories. The first row of a fixed prompt may confirm the proposed word or choose a qualifier. The map keeps the first and replacement visits together, with a separate cancellation at the end of each menu. The README shows all 4,501 outcomes.

## Changing a form of address before an outing

All 91 invitations with an address menu now exercise four endings on both the first and replacement words. Accepting a custom suffix and replacing a rejected draft both display the current name in the confirmation. Leaving the suffix empty, including after a rejection, skips that confirmation and appends the default honorific. The lesson must survive travel, a return home and a dictionary restore. The rejected ending must never become part of the final name.

## The decisions behind a custom address

The private installation check locates the confirmation after each resident's name menu and verifies the two labels, the jump back to the editor, and the empty suffix branch that writes the default to field 13. It matches each invitation and both word drafts to the three additional correction paths. This check uses scripts supplied with the local installation.

## What the address count includes

Each address prompt contributes eight paths. For both words the test either confirms the custom suffix, cancels, corrects the suffix, or cancels the replacement. The reader checks the edit and answer counts, the destination, the dictionary row after returning, and the order of the paths. Reports made before the editor checks retain their original scope.

## The four address endings

In Words for a repeat outing, select Custom addresses to compare the four endings. Each group of four follows the same invitation. The word switch repeats the comparison on the replacement word. Blue tiles show where a blank editor selected the default honorific. The directions and the extra filter are available only with the corresponding evidence.

## Robo's constellation question

The calendar test visits the original callback with a separately initialized date for every month. It checks which season appears in the second answer and which month Robo repeats. For each of the eight compass directions, the last line must contain the selected direction and one of the nine description phrases. Both answer keys must be consumed and return normally. These component cases share the resident calendar trace and leave the computer clock alone.

## The new date in Robo's late-night conversation

Two answers in each month check the highlighted month in the menu and the season in Robo's reply. On leap day, March 1, New Year's Eve and January 1, the callback also combines four openings and four endings. Every combination checks both choices in the follow-up question and the repetition of the current date where appropriate. Each execution starts from a separate room state.

## Robo's reasons for staying awake

In one Monday-to-Sunday week per season, both replies lead to three possible reasons for staying awake. The test checks the actual word for the season, the weekday written in Japanese, or the highlighted hour in each ending. It covers 168 returns and keeps the separate star and date conversations intact.

## The last two night topics

Each of the nine adverbs appears in two more conversations. The first pairs each one with three ways to end the remark about being alone. The second keeps the same adverb in the advice before bed. All 36 callbacks finish without showing an unexpected answer menu.

## The six night topics

Robo's six night topics have 2,084 additional component returns. The test report checks each month, each boundary date and the Mondays of the four sampled weeks. It records counts for the sky, weather, dates, wakefulness, midnight remarks and advice. These cases are separate from the 404 resident calendar paths and do not increase the number of unique topics.

## Alternatives in the resident calendar

The calendar suite starts from a resident with three lessons and a friend interview. It replays every value at newly observed choices in all 626 catalog entries, including the 5,400-update SELECT timeout, edits and cancellations. A scene request must match the current outing descriptor and can be acknowledged only once. The check then requires the actual destination and return deadline. The route count covers separate witnesses for each observed choice. It does not imply that every combination or every possible calendar state ran.

## The source order of calendar visits

The installed scripts supply the callback list. The reader pairs every resident decision record with its position and procedure before accepting a trace. If a conversation appears at more than one position, each entry needs its own record.

## The resident calendar record

Each row records its script entry, returned paths, decisions and transfers. The journal requires 30,092 direct returns at 6,137 decision sites across the five actors. Each site has a first visit and a replay for every additional option. Changing a count, exchanging two different rows or dropping a record invalidates the calendar evidence.

## The calendar entries on the code map

Calendar conversations keeps separate squares for repeated entries. The detail panel shows the script address, decision sites, paths, reply buttons, timeouts, draws, word lookups, text input and scene changes. Use Tab to move between residents and the arrow keys to select a square. These records add detail to the existing script checks without adding to the implementation percentage.

## The calendar inspector on narrow screens

After a report is replaced in a tab, the old media query releases its listener instead of moving the new report’s inspector into a detached dialog. The calendar can isolate entries without dialogue choices and entries with at least 100 return paths. The detailed counts remain visible when following a test link.

## The resident calendar in the README

The static map shows the same calendar order and path ranges as the interactive map. Brighter shades mark entries that needed more runs to exercise their alternatives. Each row contributes one square even when it shares a procedure with another entry.

## The calendar before any lessons

The calendar now also runs from the original household before lessons or a card interview. Of 35,833 paths, 35,826 returned directly. Six Toro entries and one Usagi entry declined before presenting a choice. Only direct returns contribute commands. The separate resident check reaches those same seven entries after three lessons and a friend interview.

## The same entry before and after lessons

Switching the household keeps the current calendar position when it matches the filter. Select An initial refusal to find six Toro entries and one Usagi entry that require more vocabulary or a friendship. Amber marks the refusal. On the same row after lessons, the inspector shows the returning paths instead.

## Before the first word

The README groups early and later results in the same actor and source order. The first-visit row shows 619 entries that returned and seven expected refusals. The interactive page uses the same path ranges and marks the matching squares in amber. The two rows represent different households for the same set of entries.

## What opens the seven conversations

The five catalog tests include every subset of two lessons about people, one activity and the first card interview. In the 112 comparisons, 75 combinations opened the conversation and 37 declined. Two Toro entries needed two people. A card counted as a person. Usagi’s entry required the interview in every tested combination. The checks exercise these four inputs with the original callbacks. Other words and relationships can have different effects.

## The calendar input controls

In Calendar conversations, choose An initial refusal. Select any of the seven affected entries to compare 16 households. The two name lessons, the activity and the card interview can be switched independently. Each square shows the result of a recorded run and the number of paths that returned.

## The seven calendar comparisons in the README

The first eight squares of each strip cover the subsets of three lessons without an interview. The next eight repeat the same inputs after a first card interview. The label uses the same one-based calendar position as the interactive map.

## The calendar selector after restoring its history

The five catalog tests compare each selection with the same draw after restoring the five history words in memory. January 1 overlaps a holiday. February 29 exercises leap day. For each birthday all 475 single entries retire after one pick and all 151 choices in 20 repeatable groups occur. Of 18,200 queries, 3,918 find no candidate and 198 have more eligible rows than the eight slots can hold. The reader rebuilds each shortlist from the supplied scripts. This checks calendar selection and history in isolation. It does not simulate years of play or a restart from disk.

## One-time and repeatable topics

Use One-time selections or Repeatable choices in the calendar to see the source row and the number of picks per test birthday. A multi-choice entry also shows its place within the row. A repeated procedure can occur in two different rows. Only the selection history determines whether a row can be picked again.

## Reopen a test from the same link

On narrow screens the test inspector now opens again when the same link is activated after closing the dialog. A second visit to the same fragment does not fire a browser hash change. The map handles that click locally and preserves modified links.

## One square per calendar row in the README

Each square in Calendar history represents one source row. Green marks single selections removed from later draws. Blue marks repeatable groups. The calendar detail view expands each group into its child choices. These rows explain the selection rules within the script tests and do not increase the number of implementation milestones.

## Two conversations on January 1

Five headless room tests start on January 1 with a birthday on the same day. Each companion completes the introduction and receives two ordinary talk inputs with an autonomous activity between them. The controller chooses the topics. The checks require a revealed line from each topic, a nonblank frame, the first answer when prompted, completion and the next activity. Toro, Robo and Inu started with the birthday. Usagi and Kaeru started with New Year. These first-day sessions use the game renderer in memory with a fixed test date and no system clock changes.

## January and midnight on the companion map

The Windows companion matrix has separate Jan 1 and 00:00 columns. Choose Played in the room on Jan 1 on the calendar. Each of the ten entries shows the contact order, a message site, answer count and next activity. The entry points to its own headless room test. The catalog checks remain separate. The midnight tests cross the day boundary and exercise a save and reload.

## Directional repeat during menu animations

A held direction now moves the selection as soon as the menu is ready and the repeat is due. BOOT 128D4 and 12C80 read the controller counters through 94F90. The initial press can wrap the selection, then repeats start at age ten and recur every two samples without wrapping. The 16-context input test holds a direction from the opening sample or one sample later. It also covers early release, a new press while a submenu unfolds, and the disabled save row. This check starts with the input seen by the menu owner. It does not measure a direction held before entering the menu.

## What each room menu choice actually dispatches

The room menu report ties each physical row and column to its result code, receiving input event and delivery step. The 16 contexts expose 192 positions. Four travel positions are hidden at home, four while away, four memories entries need a previous profile and eight saves need mounted storage. Of the 172 selections, 124 go to their recipient at closure and 48 on the next step. The test also checks releases and repeat timing during opening. BOOT tables D8410, D8480, D9818 and D9874 provide the layouts and handler addresses. A correct handoff alone does not establish that the screen or activity it opens has finished.

## The room menu on the code map

The interactive Room menus section lines up commands across all eight full and eight restricted menu setups. Select a result to compare the same command across locations, prior profiles and available storage. Green marks delivery on close. Blue marks delivery one update later. Gray identifies the condition that prevents the choice. The details name the input event, BOOT handler and associated Release test. An unavailable command receives no delivery credit.

## The two room menus in the README

The README places the full and restricted menus next to each other. Each panel keeps the original result order and eight rows for location, past profiles and storage. Gray squares are intentionally unavailable. The 172 verified selections use the same timing and colors as the interactive map. A stale report hides this layer until the Windows test results are current.

## The seated follow-up away from home

For each of five companions and nineteen away scenes, command 306 seats the actor. The native selector now takes the current live posture, previous activity and screen flag and chooses the actual row for 309. The test waits for motion completion and checks a repeat request. The independent media reader checks the row, the producer and the seated state. The first seated motion is a separate setup. It adds no autonomous reachability from idle.

## The previous activity after a walk

The actor runs the original walk, reaches the point and updates its previous activity. A separate probe feeds the resulting actor state into the normal selector. Across the five companions it selected 79 rows using commands 842, 871, 872, 900 and 901 as setup. The reader matches the producer to its source ASC and the final coordinates to SEQUENCE_COORD.BIN. All 79 follow-up commands ran to readiness. The walking controls are requested directly. The ordinary autonomous walk remains a separate test.

## Four scene 7 choices per companion without a previous action

The scene 7 rows for 327, 360, 361 and 336 require previous activity 62. A scan of all 6,470 ASC controls, including words after stop commands, found no assignment of that value in the five resident banks. The native selector excludes these rows for the idle actor both before and after the first choice. The test still checks matching inputs and runs each motion independently. The source check makes no claim about other producers outside those banks.

## The activity selector across the scene filters

The selector test crosses eight poses, six time periods, six moods and two television states with every distinct previous value in each scene plus one value outside that list. Of 522,432 input combinations, 38,688 produced a nonempty list before any reset. The largest list held 46 candidates. Clearing the previous value changed 101,168 lists. Each check covers the first call and both later random decisions. Ordered candidates, multiplicities and draws agree with an independent filter. Many combinations are artificial. These counts describe the input domain and do not predict how often a player sees an activity.

## The scene and command behind every activity row

All 7,318 positions retain their source order. The report checks 7,124 links from the idle walk, 95 selections after sitting, 79 selections after another walking control, and 20 separate filter and motion probes. It checks every input summary against its own scene and preserves repeated commands as distinct choices. The report also checks the number of releases, repeated starts, approach paths and physical controls before it shows the rows.

## The conversation approach after the previous walk

Every activity row now records the conversation approach on the home background or on all three versions of its destination. That is 12,113 turns in place, 8,009 straight walks and 924 detours. The 79 controlled walking setups add 237 comparisons. In 70 of those rows the previous walk leaves the companion outside talking range. All three backgrounds require a walk in those cases. The other nine rows still turn in place. Each moving step must clear obstacles and reach all its waypoints.

## The approach paths in the saved test report

The report keeps the full order of the home and destination backgrounds. It compares all 21,046 baseline approaches with the scene totals. The 237 further paths after an explicit walking setup stay separate, including the 210 that changed from turning in place to walking. Missing backgrounds, exchanged paths or invalid setup records prevent the report from crediting the scene.

## The scene activities on the interactive map

The activity panel keeps all 7,318 source rows in order. Select a companion, scene, setup or approach and open the exact motion and setup commands. Compare a walk with its control on each background. There are 7,298 linked rows, including 174 that need a setup command. The 20 other rows have separate selector and motion checks. Each scene shows its input counts, the longest candidate list and the effect of resetting the previous activity.

## The five activity tables in the README

The README and interactive map use the same source order. The numerator counts rows linked to the actor through a selector choice, including the two kinds of controlled setup. Amber rows stay outside that numerator. All five tables depend on current test results.

## The approach before and after a walk

Colour the interactive activity map by starting state or by approach. Switch between the measured approach after each setup and the result without the previous walk. The selected row stays in view while the counts follow the active filter. The Changed after a walk filter isolates the 70 differences.

## The conversation paths in the README

The second row of five panels keeps the same square positions as the activity map. Across 21,283 paths there are 4,163 rows with a turn in place, 2,777 with a straight walk and 308 with a detour. The other 70 change from a turn to a walk after a setup command. Each row counts once even when the actor tested three backgrounds.

## Holding directions in the name and telephone editors

The profile keyboard now counts button samples while its controls open. In BOOT 212AC and 21AC4 the first held direction owns the frame even between repeats. Previously, holding Down and then adding Right on the numeric keypad could enter 9 instead of 8. The headless test checks ten press offsets, the lower edge and a new press, the phone keypad, the player name and a companion nickname. The room visitor test also enters a phone number and restores its saved contact.

## Directional priority in lessons and reading edits

The word editor shares the direction counters with the profile keyboard. A direction first pressed inside an opening clip waits until its repeat is due. BOOT 21DF8 gives the conversion list a different priority. A held horizontal button blocks the other axes, while a held Up without a repeat still permits Down. The tests use the cold list of 24 candidates and check the one-row reading group separately from the two-row word group.

## Carrying a press into the title keyboard

The title passes the number of samples already held to the nickname, player name and phone keyboards. Holding Down for 36 samples through character selection now moves the nickname cursor on updates 11, 13 and 15 after opening. It previously moved one update early. The test drives the title from its logos and checks repeat phases for four directions and 37 starting durations.

## Entering an editor from the room

A direction held on the way to a lesson now keeps its timing on the first frame that accepts a movement. In four room sessions the player adds Right a frame after Down and releases Down at the keyboard. Three cursors used to move a frame early. All four lessons now cancel and return to the correct empty memo. The same handoff covers the visitor phone, the word notebook and reading corrections during a conversation. The editor test checks 37 hold lengths in each of the three word entry modes.

## Opening the room menu while holding a direction

Holding Down for one update before opening the menu with Right now selects the next row on the first input frame after the ten-frame opening. A before and after frame check in Robo's room found the last opening image unchanged and 5,798 changed pixels confined to the first two labels on the next image. The test also checks 37 hold lengths in all 16 menu contexts, including the hidden travel row. Held repeats still stop at the edge.

## The first cursor movement in Options

A held direction now keeps its repeat phase through the fade into System > Options. After an 80-frame hold the cursor moves immediately on the first interactive update. With 81 frames held it moves on the next one. Both cases continue through the existing sound preview, cancel and apply paths. The slider and row controls also cover 37 starting durations each and stop at their endpoints.

## Holding a direction in the friend list

The list checks Down and Up before choosing a tab, as in BOOT 2AD44 through 2AF74. A held key repeats after ten samples and every two thereafter, stopping at either end. Testing all five companions with 99 contacts showed 98 forward and 98 reverse moves in each session. The last selection reaches the same sorted contact row when inviting a visitor. The test also covers 37 tab hold lengths and empty lists.

## The four columns in the friend notebook

NOTE supplies the row, selection and portrait positions. The notebook reads each player name, companion kind, nickname and meeting date from the same contact. It displays the invitation controls only while choosing a visitor. The test changes six inputs independently for all five companions, checks where each change appears, and follows the paper through both directions on a full page of 99 contacts. These are native frame comparisons. They do not measure pixel identity against a PSP.

## Sorting contacts by last meeting

The tabs now use player name, companion kind, nickname and last meeting in BOOT order. The kind sort also preserves the original two sorting passes and their tie rules. Six contacts exercise the four tabs, including a local visitor, two equal dates and two shared kinds. Receiving another card updates the meeting time in the original slot. An invitation after sorting still points to that slot. Navigation with distinct dates and the byte check after deletion and reconnection use separate copies.

## Holding a filter button while opening the bag

The room passes the four current button ages into the bag, including the gift offer and receipt lists. With Right held on the opening frame, the first repeat now moves the filter at sample 11. The tests cover 37 earlier hold lengths in each of four modes, the final filter, and a fresh press that wraps to the first filter.

## Returning to the word memo with a held arrow

The list now receives the room button ages when it opens and again when the reading keyboard closes. An actual wearable lesson supplies the word. The test covers 37 incoming hold lengths on the opening tab and after each of accepting and cancelling a reading edit. It checks the word, the first move and the following frame before continuing through deletion and a new lesson.

## Turning diary pages with a held arrow

Left now retains its earlier samples when the diary opens. For each of five companions the test fills all 28 pages, opens on the last one and follows two turns for each of 37 hold lengths. The visible page changes only under the closed cover. Existing checks also exercise a sparse bank, hidden entries and the page boundary.

## Selecting a diary archive slot

The archive picker receives the room arrow samples before fading in. Both processes in the save and reload check run 37 durations on a separate copy of their own profile. A hold stops on the last slot. Fresh presses can wrap in both directions. The selected slot changes without a copy request, a confirmation prompt or any change to the profile bytes. The regular copy and readback checks still follow.

## Windows controller samples and release after a disconnect

The controller test carries all 65,536 Windows button masks through the native poll and checks 16 mappings to each of the 4,096 distinct chords. It exercises every signed value on each left stick axis with independently ordered pairs. Device sample loss and an explicit reset are separate cases. For both, a held chord stays suppressed until a real all-up sample. These checks cover software behavior. Testing a physical device remains open.

## What reaches the game after a controller poll

The current report checks 123 software measurements from `controller-input-tests.exe`, including 69 for the controller and 54 for the keyboard. Earlier reports can contain the controller block alone. Each of the 4,096 game button combinations has 16 Windows inputs. The analog check visits every value on both signed axes with 65,536 pairs. The report distinguishes an explicit reset from a missing sample and verifies neutral input before recovery. Attached device counts stay local. The hardware check remains open.

## The interactive controller map

The Controller section traces a game button combination to its Windows and raw button words. The four ignored bits change only the Windows value. Each stick grid gives the signed input range for each output byte. The top vertical bin includes the saturated endpoint at -32768 and contains 257 inputs. Software coverage has its own test link alongside the separate hardware requirement. Reports without a current controller measurement hide the grids.

## Windows controls in the README

The static map shows a 64 by 64 grid for the game buttons and two 16 by 16 grids for stick output. The center table gives the Windows, raw and game words for each button. The 16 Windows patterns for each delivered combination share one tile. They never increase the count of verified Windows requirements.

## The first visible response to a held arrow

The input regressions report the first cursor, tab, slider or page change after each of 37 incoming hold lengths. The 16 menu layouts, four bag modes, two option controls, five diary owners, two archive modes and three notebook handoffs each produce their own row. After an edit, the notebook measures the wait from the actual return to the list. The replacement test now allocates its large decoded profiles on the heap. This keeps the default Windows stack size even when it also records the Options timings.

## Button timing in the Release journal

The journal pairs 32 screen setups with 37 incoming hold lengths. It checks which update first moves a cursor, tab, filter, slider or page. The menu opening consumes ten samples, while the reading editor returns directly to the list. Each packed counter fits in 52 bits. The archive test also exercises both Options controls after loading a copy. The report verifies those rows and counts each control once.

## Windows meeting test profiles

The local exchange test keeps the initial slot and the independent reads after a match, gift or card exchange in owned buffers. Each slot stays alive until its last check, including the cold return from the saved copy. Both Windows peers use isolated installations and loopback. A physical network or a second PC is outside this test.

## Diary pages in two independent buffers

The diary page test uses two independent profile buffers. It still compares the normal and early reveal, checks a sparse archive, fills all 28 pages and rejects four malformed rows without replacing the open bank. The saved byte snapshots live outside the thread stack. The Release check keeps the same stack reserve.

## Arrow timing on the native map

Each Arrow timing column adds one held update before entering a menu, bag, list or settings screen. The selected square shows the incoming arrow, the duration, the opening delay and the first visible response. A release to the reading list can take up to ten updates because that transition has no opening clip. The two Options controls also run in the archive test and still have just one row each.

## Arrow timing in the README

Two blocks group the 16 menu layouts and the 16 other ways to enter a screen. Each of the 1,184 squares represents one transition from the native tests. Of those, 568 moved on the first update after control returned, 600 on the second and 16 after three to ten updates. The last group covers short holds on leaving the reading editor.

## Keypad and focus changes

The Windows game tracks the extended and keypad variants separately. Releasing a key with Alt held now ends its press. After focus loss or sleep, a repeat cannot type into a nickname or send a game button until that key is pressed again. The windowless regression exercises 20 press and release orders, ten short taps and both variants of every virtual key. The startup power check also clears held keys and pending taps without advancing the game clock.

## The twelve keyboard bindings and their test records

The keyboard now covers all twelve game buttons. L supplies the left shoulder and F2 supplies Select. The controls table in the Windows README pairs each key with its controller equivalent. The test scans all 256 virtual keys and checks the raw button word and delivered bits for every combination, including holding keys and releasing one key at a time. Individual screens decide how to use these buttons.

The controller report now checks 54 additional keyboard measurements. Each virtual key must reach the same raw and game bits as its controller counterpart. The loader can still read older reports with the controller block alone. A current run requires both blocks.

## Keyboard combinations on the interactive map

The Windows controller input panel shows the key for each of the twelve buttons. Pick a square to see the keys for that combination or select buttons to build one. Toggling any of the four ignored XInput bits changes the Windows controller value without changing the displayed keys, raw value or delivered game bits. The key combinations come from software tests. Actual keyboards can limit simultaneous presses.

## Windows controls with keyboard equivalents

The README lists each key beside its controller button and the three numeric representations. Each green square represents one delivered combination shared by keyboard and controller. The map keeps the same 4,096 squares and the same two independent stick ranges. The hardware requirements remain open.

## The nine replies after a visitor has used a note

For each of the five companions, play a guest's visit after each of the four possible answer pairs has consumed the private note. Start nine separate returns from that same state. At the last draw below 25, all 180 visits use the selected phrase, insert the dictionary spelling at the expected text control and finish with four lines and three contacts. The checks use each companion's own procedure and the spelling of the row selected during the visit. They do not measure random selection frequencies.

## The guest vocabulary draw at 24 and 25

Replay each returning guest phrase on both sides of the dictionary preference threshold. Across 360 third visits the script executes the write that drops the secondary filter on 24 and jumps over it on 25. Four residents narrow the last phrase to one row. Usagi still has 120 rows for it. A branch without a change of spelling is checked separately from the wording.

## Every dictionary rank in returning guest speech

Each third visit starts again from the state after the note was read. The check independently enumerates the eligible rows from flags, word category, preference and usage, then tests all 21,028 rank choices across the 360 cases. It checks the selected row, the usage increment and repeat flag, the inserted text and the return. The first test incorrectly expected only field 1. All 45 source procedures ask for the alternate form if present. Inu uses field 13 in 28 cases. These counts describe the tested dictionaries, with no extrapolation to other cards or remote visits.

## Returning guest evidence in the release log

The log reader now checks the procedure, draw, option, answer pair, row limits and name count for all 360 guest cases. The report stores per-option word counts and actual visit totals for each resident. Records produced before these cases were measured still load with no guest phrase credit. The latest run must cover all five residents.

## The third visit in the interactive map

After a shared secret groups each resident's nine guest topics by earlier answer pair and preference draw. A dark center marks the 16 cases where the extra filter gives fewer choices. Select a tile for its address, the number of eligible ranks, and links to the resident's release test and its source. Missing and stale results leave the grid hidden.

## Returning guest choices in the README

Each panel has 72 tiles. Within each set of eight, four prior answer pairs use draw 24 and the same four use draw 25. Gold marks the cases where the extra preference left fewer dictionary choices. These tiles describe the controlled guest tests and add no points to the main badge.

## Toro recognizes both names at three prompts

Start three conversations through the normal roster selector. One needs a previous lesson about a person. The six cases submit the nickname or the player's name at the word prompt, follow the callback at 9CB4, then check the next editor or the continuation. In the earthquake story the player name can be used as the known word. No case leaves a new word, a pending story or a gap in the dictionary.

## A joke about Robo in A5C8

Fallback rank 481 selects 185B0. Its word editor sends rows 0 and 600 through the indirect call to A5C8. The nickname prompts a three-line joke. The player name instead prompts a correction. The test checks the return to the story, the farewell and the next free dictionary row.

## A compliment about Robo in A807

Fallback rank 511 selects 1433E. Its word editor sends rows 0 and 600 through the indirect call to A807. The second of three reaction lines must include the nickname. The player name takes the short branch. The test checks the return to the story, the farewell and the next free dictionary row.

## An accusation that Robo denies in A8A1

Fallback rank 508 selects 14A00. Its word editor sends rows 0 and 600 through the indirect call to A8A1. Only the nickname gets the two-line objection. The last line has to include it. The test checks the return to the story, the farewell and the next free dictionary row.

## A modest reply from Robo in A910

Fallback rank 507 selects 14C51. Its word editor sends rows 0 and 600 through the indirect call to A910. Robo addresses the player before using the nickname in the modest reply. The test checks the return to the story, the farewell and the next free dictionary row.

## An unexpected impression in A998

Fallback rank 506 selects 14D8A. Its word editor sends rows 0 and 600 through the indirect call to A998. Check the nickname in the middle line and follow all three speech commands. The test checks the return to the story, the farewell and the next free dictionary row.

## Robo runs on electricity in AA35

Fallback rank 499 selects 15CF1. Its word editor sends rows 0 and 600 through the indirect call to AA35. Verify the four lines about being a machine. The opening question includes the nickname. The test checks the return to the story, the farewell and the next free dictionary row.

## An unwelcome comparison in AAEC

Fallback rank 302 selects 3119C. Its word editor sends rows 0 and 600 through the indirect call to AAEC. Two reaction lines lead to another question and a third line containing the player name. The player name skips it. The test checks the return to the story, the farewell and the next free dictionary row.

## Flattery and a snack in A64C

First-day catalog entry 78 selects 62494. Its word editor sends rows 0 and 600 through the indirect call to A64C. Check the snack lookup before the reaction. Both visits return to the same free word slot. The test checks the return to the story, the farewell and the next free dictionary row.

## A question about strength in A6D9

First-day catalog entry 79 selects 6260D. Its word editor sends rows 0 and 600 through the indirect call to A6D9. Verify the two speech commands and the nickname in the opening line. The test checks the return to the story, the farewell and the next free dictionary row.

## A question about size in A773

First-day catalog entry 80 selects 62741. Its word editor sends rows 0 and 600 through the indirect call to A773. Check the first reaction line for the nickname and confirm that the player name skips both lines. The test checks the return to the story, the farewell and the next free dictionary row.

## Name responses in the run record

Two inputs for each of 13 word prompts must reach the right callback, editor count, question count and farewell. The reader also checks the free vocabulary slot. Archive readers can still display older runs without these fields.

## Name prompts on the interactive map

Choose a name under Toro or Robo to see the response, story procedure, farewell and existing word row. One input continues the story directly. The other 25 reopen the editor. Each result links to its lesson test.

## Name prompts in the README

The README separates the regular questions from the three first-day prompts. Each pair of cells represents the two names tried in that question. Only the player name in the earthquake conversation continues without another edit.

## The guest phone question on the command map

A first-time guest can enter, withhold, revise, cancel or withdraw the number. The ten tests now record only those 25 conversations and still verify the restored card in separate processes. Every displayed draft needs its own script call, line and return. The map counts the union of commands for each test.

## The five guest phone replies

The grid distinguishes entering a number, refusing, revising a draft, canceling in the editor and withdrawing at confirmation. Each tile shows the number of read-backs and the saved outcome. The detail panel gives command counts for the whole test that contains the case.

## Guest phone outcomes in the README

The five columns show what survived saving and reloading the guest card. Sharing and correcting a number retain the confirmed value. Refusal keeps the reply. Cancellation and withdrawal leave the saved number empty.

## The gift wheel from each seat

The room test follows each companion in both seats of a local exchange. It checks the calls, spoken lines and returns on either side of the wheel stop. It also checks the item in the bag after the viewer closes. Both participants can run the same instructions. The coverage total counts those instructions once. This test uses two participants on one machine.

## What each participant received

The results store the item ID and stop time for each of ten returns. The wheel takes 232 updates for the first seat and 239 for the second. The reader rejects missing or mismatched items, early stops and repeated results. A further pair of receipts checks occupied bags separately.

## Gift receipts on the interactive map

Select a cell in Gift exchanges to see both item IDs, the other companion and the number of wheel updates before the stop. Arrow keys move between seats and companions. The source and test links go to the local exchange check.

## The gift wheel in the README

The two squares for each companion show the first and second seats. Each square requires a stop on the other seat, a matching receipt and a return to the room script. The row disappears when the results are stale.

## The call before a conversation or lesson

The room test supplies 15 combinations of region and activity state for each companion, at home and on the roof, before both a conversation and a lesson. It observes 280 short messages and 20 immediate decisions. The test compares each message with its loaded script, checks the clearing of the balloon and follows the second region sample through the request to turn or approach. The frame inputs are controlled. This test ends at the request for motion.

## The second position check on the interactive map

The tables show how the command changes when a companion crosses the edge of the conversation area during the call. Select a cell to compare each starting state with the position at the second check. Home and Roof have independent keyboard focus.

## The call and movement request in the README

Each row covers 15 combinations. A direct turn needs no balloon, a turn after a call ends inside the area, and a walk ends outside it at the time of the request. The map uses the recorded command in each case. The separate conversation approach tests cover the movement itself.

## The first souvenir lesson for every companion

Start with no matching words and cancel the first editor. In separate trials accept one or both lessons and select either item on a later visit. After cancelling the second editor, Toro, Robo and Inu ask for the remaining word on another visit. Usagi and Kaeru can give a different item using the first word. Check the word actually used, the occupied bag slot and the return to play. These are controlled script decisions.

## Counting lessons separately from deliveries

The run reader matches the order of the editors, question counts, scene, service calls, inventory result and the exact word for each answer. It checks all four deliveries per companion and a declined first editor. Earlier reports retain their original scope. The first editor, a resumed editor and the eventual delivery can be three different visits.

## The souvenir lesson panel

Each companion has five cells. Skip the first lesson or start with one or two words and choose A or B. Select an item to see its dictionary row, whether the second lesson resumed and the relevant companion test. The panel requires a current run with every item, word and lesson count.

## The five first gift paths in the README

Each companion’s row starts with a declined editor. The next two tiles cover choices A and B after teaching one word. Blue tiles required a second visit to finish the lesson. The last two trials completed both editors immediately. Each delivery uses a real dictionary lookup.

## The gift sender record

The in-memory Windows channel tests send the public player name and an optional existing card ID in a separate record. All twelve receipts check the other seat. The reader distinguishes no ID, zero and the largest valid ID. It rejects a repeated sender, the local ID and malformed names before approval. The record carries no phone number, birthday or notebook. The room connection still uses the item alone in this revision.

## The gift receipt dialogue

The package builder follows the receipt in each companion script to find the announcement, both replies, the closing motions, and the sender and visit lookups. It checks all eight procedure entries per script. Regenerate the local media with the updated tools. Among 634 generated files, only the five companion dialogue files changed. The README and source export contain no generated game data.

## The question after closing a received gift

Closing the received item resumes the original exchange frame. Each companion names the giver and the item, asks for a reaction and responds before returning control. A recognized card receives one visit and both time fields. The room now sends the public player name and an existing card ID when present. Exchanging a gift never issues an ID or sends a phone number, a notebook or a private anecdote. Both players need the updated program and local media. Older item-only peers cannot approve this extended exchange. The separate anecdote transfer is still outside this path. The local two-process checks cover a new pair, cancellation, a pair with prior cards and a cold load of both saved slots.

## The giver and the notebook

For each of five companions, two seats, seven histories and two replies, the room test follows the incoming gift through the viewer, speaker motions and reaction. The script recognizes the sender by ID. It uses a local alias only when the stored spelling also matches. A missing ID cannot claim the card numbered zero. The test compares three full cards before the farewell and again after the conversation and word lookup reset fields 11 and 17. All 140 replies use controlled local participants. The earlier twelve inventory receipts remain a separate subset.

## Verifying gift replies

The run reader checks 140 replies in order. It ties each answer to its participant, notebook history, delivered item, reaction and return. The public record keeps the row number, name field, visit count and answer mask for each of the 70 pairs. It stores no player names. An older record can omit the entire series. A partial set or a mismatch between the answers invalidates the series.

## What the companion calls the giver

The interactive Gift exchanges section shows who an incoming gift was attributed to, how the companion addressed them and whether a previous visit count changed. Each seat has a table of five companions and seven notebook states. Choose a plus or minus to inspect one of the two answers. Use the arrow keys to move in the direction shown, even when the answers stack on a narrow screen. Missing or stale evidence hides the tables.

## Both seats in the README

Each companion has two rows of seven pairs in Gift replies. Each pair covers both reactions to a gift, and its color shows how the companion identified the giver. The rows use the same seven notebook histories as the interactive map. The tests use two local participants. The figure leaves the separate two-machine acceptance check open.

## Finish walking before sitting down

The room posture helper used to issue ASC144 while GAME23 was still zero. In all five scripts that arm waits for a new sample. The actor now finishes the walk under its original movement owner before changing posture. The timed room test exercises both targets for all five companions. It checks the destination, the live transition to standing, and each actual start and completion. The previous binary failed on its first moving frame.

## The six GAME23 arms

The packer follows the moving, standing, sitting, two side poses and sleeping entries. It checks where the moving and standing branches diverge and resolves all seven motion calls from each companion’s script. A change to a dispatch key, wait, jump or command can now stop packaging at the relevant posture instead of leaving an unexplained action in the room.

## The first fresh posture sample

For a pose without an explicit case, the room now compares the saved pose immediately and reads GAME23 on the following tick. It used to take an extra update. The test covers eight inputs, four targets and two moods, then repeats the selection with a pending interrupt. It checks all seven command sites and rejects completion before the requested command starts. The two default inputs are controlled samples. They do not establish which actor motions produce those values.

## Checking a posture record

The timed room test emits 64 outcomes, eight interrupt masks and ten walk lengths. The verifier checks the first response separately from the actor reaching a destination. It rejects a missing pose, an altered command, a different interruption policy and a walk that reports a different number of moving updates. The entry and destination are fixed for this test.

## Reading a posture change

Under Calling a companion, choose the current pose and target in either mood table. The details distinguish immediate returns, waits and commands. The walk table shows the measured duration before the actor starts sitting or lying down. Its ten cells cover the five companions on a controlled route through the room.

## Pose changes on the map

The first four panels group the 64 choices by requested posture. Each pair shows moods 0 and 5 for one current pose. The last two panels show each companion finishing a controlled walk before the requested change. These counts describe the tests and leave the feature and Windows acceptance totals unchanged.

## The player's return during an introduction

When the player takes over while the introduction is still open, the script can report two numbers. The previous projection stopped at the first one in Toro's script. The package now follows both calls for each resident and checks the source of each count, the two questions and the change of pose in the second response. Regenerate the local media. Five dialogue files changed among 634 generated files.

## Returning to the player before the invitation closes

The room now keeps the inventory available when the player takes over from a visitor. Each guest updates the contact count on leaving. The final player contact goes through the normal room handoff. The script can report separate guest and lesson totals, issue a milestone gift and return from the inventory. Across all five residents the component checks 115 cases, including two guests in the same invitation, a returning teacher, player name entry, four thresholds and already claimed gifts. The last threshold is 99 other people. The announcement includes the player in the hundred.

## The lesson count on the answer panel

The second answer list in a guest report embeds an index with inline control 1B. Passing those bytes through to the font stopped the room at the lesson count for every resident. The reader now uses the current invitation counter at that position. The packer checks both the local slot in the first list and the counter index in the second. The tests read the labels with one or two new guests and one or two lessons.

## A guest and the player in one invitation

One more independent branch starts from the same first-day slot. A guest enters a name, teaches a word and leaves. The player takes over while the banner is open and answers seven prompts, including both totals. The room starts a new activity and saves two contacts. A second process receives the six slot files, checks the guest and the new word on tab 5, closes the notebook and starts another activity. Route 45 now requires seven script traces per resident. The three reads on the earlier branch keep their own count.

## Guest totals and rewards

The recorder requires all 23 component cases for each resident in order, from the first visitor to paired invitations. It checks which guest the room thanked, the lesson count and any new gift. Only a separate room test can supply the player and guest contacts and the activity commands on either side of the save. The verifier takes the runner list from the route for each resident. Only Toro needs the additional contact test executable. Older reports without these observations stay blank.

## The player's return on the guest map

Select a tile to see the guests, words, guest row and outcome for that case. The four component tables separate single guests, new gifts, previously earned gifts and visits by two guests. The final row links to the five room tests that restore the lesson in a second process. Arrow keys move within each table.

## The player's return in the README

Each companion has 23 tiles for the independent conversation tests and one for the room and notebook route. The last tile needs a successful read in a fresh process. Both maps use the same order. No new feature or Windows acceptance credit is inferred from the number of cases.

## The December clothing conversation

Toro's December selector reaches row 53. Before either lesson the component takes the first of three choices about learning a word. After a lesson about clothing, both answers reach the line about cold weather. A second lesson replaces the stock body part with the new word. Five script returns check the word status, the two spelling operands and the displayed substrings. The test uses a controlled December date and adds only completed replies to the calendar input traces.

## The song before the last day

A controlled calendar on day 13 of 14 selects row 88 after the scheduled visit flag. The component separates a missing song from a negative preference. Both positive preferences allow the song, and a third household supplies two learned actions as well. Six replies name the song and both actions. All eight routes return with the expected progress flag. The event check uses a supplied stay history. It does not replay thirteen days in real time.

## The calendar word checks

Both selected conversations use fresh tests for each answer. The recorder checks all 13 returns, including three requests for a word. The verifier checks 34 integer fields and their runner before showing the results. Older runs without these details keep their original coverage.

## Blood groups on guest cards

The Usagi, Inu and Kaeru tests exchange local cards with five blood group settings. Each follows the actual label and checks which of four reactions appears. The unknown option uses the missing-value marker and takes none of the four reactions. Both choices from Usagi and Kaeru and the single Inu path give 25 completed replies. The tests use control bytes around the substituted label and do not send data to another computer.

## Birthday checks after exchanging cards

With the room date set to November 19, a local card exchange supplies a matching day in another month, yesterday, today and tomorrow. All five companions check their birthday greeting. Robo also distinguishes the earlier date from the later one and changes its follow-up using the relative gender bits on the card. Both choices run from the corresponding post-exchange state, giving 44 completed replies. No host clock changes are involved.

## Inu checks the score before replying

After two local card owners return from the exchange, Inu computes 20 plus the result of a draw with bound 80. The component controls just that request. It checks the number in the actual message, the matching pair of replies and the absence of the other pairs at 20, 29, 30, 59, 60 and 99. Only completed script returns enter the instruction map.

## The guest profile in conversation

The same recipient accepts two guest profiles in independent local exchanges. Two Robo topics test the relative gender bit on both answers, Inu tests the low bit, and Kaeru uses five different messages containing the guest label. The check looks inside the actual label span including the form next to another substitution. All 20 replies must return and release the pending contact.

## What Toro knows about a guest

The guest profile determines the first dictionary filter. A separate three-way draw selects a body part, a wearable or an activity. The test checks the actual calls to 128C, the printed spelling and the response to the second question. Two exchanged profiles, three draws and four answer paths give 24 returns. The test controls the requested draw after the first question, leaving all other draws with the partner fixture.

## The robot's invitation and appraisal

Two conversations following a card exchange use different draws. The three descriptions each lead to a two-way question. The four plans for meeting again include the companion field on the card. The component matches the selected arm to a phrase in the expanded message, checks the guest operands and follows all ten paths through a return.

## Additional partner inputs and outcomes

The run reader checks each actor, rank, variant, answer, script address and result before setting an outcome bit. Twenty masks cover the 129 additional test paths, separate from the existing 301 partner answers. The base rank and the profile replay must agree on the script body. Older records without these fields retain their original scope. These tests use paired local controllers and make no claim about a second computer.

## Words in calendar conversations

The calendar section separates a request for a word from a reply that uses the player's words. Two keyboard-accessible groups link the December and day 13 conversations to the tested script entries and dictionary rows. The panel requires a current catalog run and all 34 related fields. These samples do not increase the count of calendar entries.

## The same topic with different guests

The map now shows additional runs next to the 301 partner answers. The tile detail identifies the guest input, answer path, topic and measured message or dictionary row. The run data determines all 129 cells across the five companions. Missing fields or an outdated run hide the grid. The underlying topic count stays at 182.

## The calendar and guest replies in the README

The source map adds 13 calendar word paths and 129 card variants on separate rows. The generator uses the recorded fields and checks the corresponding completed conversations before drawing the tiles. The two rows reuse existing topics, so neither changes the count of native systems or the overall acceptance target.

## The nine prompted vocabulary menus

All five companions enter their original category selector from a test caller with a new dictionary reservation. Each of the 45 entries checks its switch arm and returns through the caller. The test visits all 190 top-level choices and all three food and drink choices at each of the ten nested menus, including Back. The direct calls are separate from the ordinary lesson traces and do not establish that a normal invitation offers each mask.

## Source checks for the nested word categories

The installation supplies the real switch keys, question sites, menu sizes and label bytes. The verifier compares all 240 displayed menus, 210 returns and 45 switch totals in execution order. Accepting a choice must set its class and detail in the reserved slot. Each of the 55 Back paths must return the cancellation result without setting either field.

## Recording each direct category choice

The recorder follows the full prompt and return sequence in the talk-state test. A bit represents one completed response, including the distinction between going back at the first prompt and going back in the food submenu. The selector results use fields separate from coverage gathered by the room scripts. Older results without these fields retain no credit for the new cases.

## What triggered a category question

The Outing words map separates 45 script branches from 210 direct replies. Each menu links to its actor, switch arm, mask and original selector. A missing branch or call stays gray even when its direct answers pass. The source verifier checks the procedure index against each original script. Select a reply to see the category and detail returned before the next question.

## Vocabulary menu coverage in the README

Each companion has nine script tiles in switch order and 42 direct answer tiles. A gray tile remains where a script call or its switch arm was missing. The direct answer row distinguishes submenu choices and cancellations. These views expand existing code coverage and do not add another system to the headline total.

## The two forms of a directed question

The introduction starts with two distinct local cards. Select a contact through the notebook and complete both an ordinary question and a comparison using the keyboard. Four endings and three comparison prompts give 12 pairings for each of five companions. Each run checks the two pending rows and the unmodified recipient cards after reopening the saved tables. This is a local round trip and does not send anything to a partner.

## The text on a saved question

The four ordinary endings and the three comparison choices have separate owners. Read each script from the installation and check the wording selected on the answer panel, the stored question and the restored form. The test compares the ordered results including their actor, menu positions, two guest picks, three entries of text and 21 responses.

## What the question editors execute

The question editor runs now report their actual command positions and edges, grouped by the script that owns them. Each actor has a distinct trace alongside the nine existing room roles. The union removes overlaps between the two editors, their restored visits and earlier routes. These local editor runs do not count as a second machine or as a received answer.

## Type either ending in a directed question

The keyboard now covers an entered ending in either or both forms in addition to the preset pairs. That adds 40 cases to the 60 existing combinations. A, B and C have distinct roles so the test can detect a subject, alternative or comparison ending being written into the wrong field. Each second visit checks the two stored questions under the same contact.

## The second contact in the notebook

Pick either contact in the sorted notebook, then verify the name in the question, both recipient fields and both complete records after a fresh load. Every pair of endings runs with both recipients. That covers 200 local paths for the five companions, including the case where the first highlighted card is the intended recipient.

## Discard a question before starting over

Both forms can discard an empty draft, leave the endings list and discard the form, or return to an edited preview before discarding it. The comparison selector subtracts one from its reply. Its sixth option reopens the prior panel. The fifth takes a distinct protected path. These six normal exits must release only the temporary row. Each run then commits two questions and checks both after restoration.

## Recover the addressed comparison editor

An addressed question and a guest question resume different dispatcher branches. When the comparison picker leaves its three preset indices, the local recovery checks all six caller continuations, the selected contact and its pending row. Returning to the local introduction menu keeps the first two questions intact. The lobby releases the pending third row on its own timeout. The native test checks Back and timeout on each of two contacts for all five companions, then compares the saved question table after cleanup.

## Check the comparison dispatcher in all five scripts

The independent text check follows the menu and six calls in each installed script. It verifies the enclosing handler, the local and visitor branches, the conversion from answer number to index and the exact comparison bank. Sixteen changed instructions or operands per companion were rejected in a separate check on in-memory copies. The original 200 saved wording pairs still match.

## Measure addressed questions separately for both contacts

The Release log now records 28 outcomes per recipient. Twenty bits identify pairs of ordinary and comparison endings, six cover the two forms at three cancellation points each and two cover comparison recovery. The reader checks order, saved wording, the number of replies and editors, both recipients and the registered executable and script. A separate local check rejected all 1,560 changed or missing event sequences and all 310 invalid masks or types. These local editor tests do not establish remote delivery.

## Inspect addressed questions in the code map

The local guest section separates contact 601 from 602 for each companion. Each grid has five rows of ending pairs, six cancellation tiles and two recovery tiles. Select any tile to inspect the controls, the stored result, its mask position and direct links to the executable test and source. Missing contact records leave the panel hidden. The offscreen check opened all 280 tiles and checked navigation and layout at 20 widths.

## Contact question tiles in the README

Each companion has two rows for the first contact and two for the second. Green squares cover two presets, blue squares include a typed ending, amber marks draft cancellation and violet marks menu recovery. The README uses the same recorded mask as the interactive map. The 280 squares do not increase the number of registered features or Windows requirements.

## Load the responses to a familiar name

The game stores a procedure in field 11 of the current lesson and calls it after recognizing a profile name or a marked word. Following direct calls alone left seven Toro procedures, 23 Usagi procedures and one Inu procedure out of the installation. The exporter now follows the store and verifies the target. Regenerate the local files from your copy of the game. The change affects Toro topics, Usagi dialogue and vocabulary, and Inu dialogue. In a component comparison with identical driver sources, entering the player name had stopped 42 of 51 selected Toro and Usagi conversations at 26 missing targets. All 42 returned with the new files and the nine control records stayed equal.

## Recognize both names at every lesson writer

The five lesson category checks read every assignment to field 11 in the installed scripts. They match 33 Toro, 10 Robo, 23 Usagi and one Inu assignment to both keyboard results passed to the lesson. Kaeru has no such assignments. These are 134 controlled inputs in 64 topics, including the 26 earlier name cases. The new cases check the editor reservation, the actual indirect call, its return and the next free word. Three Toro topics require teaching a word before the queued visit. In another one, entering the player name schedules the topic again. That check follows the queue, cancels the next editor and confirms the word is still free. These directed component tests do not measure random selection or physical input.

## Link each response to the lesson that installed it

The original 13 name prompts keep their separate farewell measurements. The 54 other assignments record the owner, rank, target, responses, answers, reservations and repeat requests. The checks reject omissions, duplicate rows and a correct reply attached to the wrong lesson. A saved transcript test rejected 342 deleted, duplicated or extended lines and 702 changes to individual reported values. Counts cover directed conversations on the installed scripts. They do not measure other word classes or routes that start outside the lesson.

## Inspect the remaining familiar name responses

The familiar names section lists 108 inputs from 51 additional topics. Tiles stay paired by assignment when a single topic can install two different responses. Select a tile to see the next free word, editor count, regular or calendar rank, and the companion's actual test. The totals exclude the 13 prompts directly above it. Five player-name inputs continue in the same visit and one schedules a later visit.

## Additional familiar names on the README map

The README adds 54 adjacent pairs. In each pair the first square follows a nickname response, and the second shows how the lesson handles the player name. The 108 inputs include five direct continuations and one later visit. The older 13 prompts and their farewells stay separate. These checks reuse the lesson category tests and add no separate acceptance requirement.

## Use the species name in a lesson

Every original dictionary has exactly one starting word with bit 8 in field zero. The test compares its bytes at row 1 and the address of every special lesson reply with the local scripts. The lesson now receives that word as a third input. Of the 67 assignments, 59 give a nickname-style response. Seven Robo conversations accept the known word, use it in a subsequent line and release the draft without adding another word. The remaining Robo case asks for a correction. Kaeru has the marked word but no field-11 question. A first test incorrectly expected a second editor for Robo’s appearance question. The script and all seven substitutions were checked before changing the test.

## Verify each species response

The category report checks the original row 1 spelling by digest for all five dictionaries. It validates the 67 prompts in script order, including the seven later Robo lines and the request to correct the input. Matching the first 13 prompts by rank and the other 54 writers by instruction keeps duplicate topic addresses distinct. A zero count for Kaeru requires a dictionary check even though no prompt is present. Older reports without these observations remain readable.

## Species on the lesson map

The Name prompts section now shows one tile per writer for the same 67 lessons with the species as input. Choose a tile to see the response, the editor count, and the next free dictionary row. The line that reuses the known word is shown only when the test recorded one. The panel requires the five dictionary checks, including Kaeru with no writers.

## Species on the README map

The README uses the same topic order and colors as the interactive map for all 67 species inputs. The 59 nickname responses, seven uses of the existing word and one correction share the previous set of questions. These checks add no new Windows acceptance items.

## Stories during returning card visits

The returning card interview accepts the peer’s optional story after its own card view has returned. It uses the two script arguments for the subject and statement. The save call is 2761 for Toro, 2762 for Robo and 2777 for the others. All five scripts check the separate story field, the two immediate calls and the two delayed calls. In each repeat interview the four pairs of answers return to the meeting. A pending phone acknowledgment instead leaves the peer alias and story in the three-slot table, which the component restores and reads. Inu can say the name after the first answer. These tests supply a local story at the card handoff. They do not send a story between machines.

## Stories on the first card visit

The same four pairs of answers now run after the relationship and suffix prompts for a new card. A tenth new friend earns the notebook award first, and the recipient keeps the selected alias and story for later. The local exchange tests cover eight immediate and two deferred visits per resident. The handoff helper now checks the active profile names because the award test uses a different nickname. No remote hosts take part.

## Verify the owner of every story

Each friends menu test reports four answers from a new visitor, four from a returning visitor, one delay for a pending question and one for the tenth friend award. The report checks all ten returns in order, binds them to the receiving companion and requires both stored rows. A previous report without story data leaves this section empty.

## Follow a visiting card story

Cards now groups ten visits for each companion. Two digits show the actual answer order. A and Q point to stories deferred by an award or a pending question. Select a tile to find its receiving test and source. These are local interview checks. They do not measure transport between PCs.

## The same card visits in the README

The compact map and the interactive panel have the same ordering. Each group starts with four answers on a new card and the award delay. It continues with four repeat answers and a pending question. All ten returns come from that companion’s local test. These details leave the feature and Windows acceptance totals unchanged.

## Review a story without changing its owner

The Windows card can carry one reviewed story. The five source slots are sampled using the occupied count and the original index, including holes. Only a matching selected entry can be consumed. A declined story leaves the old seven fields byte identical. The local test starts with a note generated by a real contact and checks cancellation, stale reviews, the 64 character limit and malformed text. A separate control is needed to opt in.

## Sending a story with a visiting card

At the card prompt, Up opens one local draft. Left or Right selects whether to include it and Enter returns to phone consent. Esc skips the story. Only a separate press of Enter sends the card. The default is off. A successful sender releases one note. Declining or cancelling keeps it. The offscreen test also renders every line of a 64 character draft. Two local processes used loopback and a third cancelled while waiting. This is separate from tests between two computers.

## What the local card transfer verifies

The reader checks the original phone permissions and postscript separately from the reviewed visits. It accepts either order of the two seats. A successful sender must release the entry, the partner must keep a declined entry and receive two more questions, and the isolated room must retain its note after cancellation. Only numeric observations are recorded.

## What the other card carried

The last group in Cards shows sending, declining and cancelling a story. All three tiles link directly to the peer test. If its numbers are missing, the 50 interview tiles remain useful on their own.

## The local exchange on the README map

Cards has a sixth group when the run also contains local transfer results. The three squares follow a confirmed sender, a recipient who keeps their own draft private and an isolated sender who cancels. The map still distinguishes each scripted interview from this test of the actual transport on one computer.

## Follow both halves of a stored choice

Usagi reuses one local choice in two conversations. The language question checks all six country names and the corresponding replies. The other question pairs both traits with both responses at each of five earlier draws. All 32 visits check both switches, the text, one player answer and a return. Supplying the upper bound 52 times must leave the request pending. No default was selected.

## Distinguish a stored draw from an unseen choice

The source index now checks the assignment, case links, writes, jump targets, question and second read before excluding either default of a pair. It rejects another way into that sequence, including an entry from a table. Only four of 1,618 switch records changed. Ordinary conversations have 2,449 observed arms and 208 defaults excluded by the draw bounds across 2,657 arms. The excluded arms have no execution credit.

## Inu checks the right history table

Each test round-trips the three contact tables in memory before drawing the ordinary entry. An imported mark in the first flag bank makes Inu decline and select a replacement. A clear flag or the same mark in the other bank keeps the original story. The 24 checks follow the initial return and the eventual outcome. They use constructed input fields. They add no ordinary-play coverage or claim about the original writer.

## Robo reads two separate history marks

Run the actual first-day callbacks before exporting the history. Flag 15 must already be set. Importing flag 71 alongside it makes topic 252 return early and draw a replacement. A clear flag or the same bit in the second bank leaves the question available. Both variants of the earlier profile answers follow all three controls. These six cases isolate consumption of a save field. Its natural producer remains unverified.

## Toro recalls an answer separately from seeing the question

Three saved history inputs and both answers use the original topic. Its own entry sets the seen flag before the earlier question, so that question stays skipped. Only a mark in the answer bank reverses the two terms. Each test checks their order in the next question, both subsequent lines and the actual return. The imported bit is a component input. It has no demonstrated writer on that route.

## Validate imported histories separately

The report accepts all 36 save graph inputs together. The original conversation returned directly 26 times and a replacement returned 10 times. The import counts are independent of script dispatch coverage. Missing companions, an incorrect outcome, a different binary or a different test driver invalidates the group.

## Inspect contact flags in the branch map

Open Branches and select a tile under Imported contact history. Each triplet compares a clear flag, table A and table B for one answer, profile or topic. The detail shows the actual bit, predicate location and outcome. These input cases have their own test links. They do not change the ordinary condition totals.

## Read imported outcomes in the README

Each group of three is in clear, first-table and second-table order. The map shows 24 unchanged topics, two with the terms reversed and ten replacement topics. The 36 results have their own legend. They do not increase the ordinary visit count.

## Two late choices on the first day with Toro

The condition test starts twice with a new first-day selector. Ranks 847 and 846 need a later day. Rank 0 then produces an ordinary return. In the other contact, rank 26 needs a friend and the script falls back to its word question. The test checks the actual dispatcher calls, the selected ranks, the conversation history and the full return. The four traces distinguish an immediate choice, a retry, a third choice and the backup. Neither the order of the draws nor their frequency in ordinary play is inferred here.

## The third draw with Robo

Starting on day one, two separate Robo contacts decline ranks 268 and 267. The next draw either accepts rank 0 or declines rank 266 and returns through the backup question. Command coverage for these two contacts and the previous condition cases is counted once per instruction. The selector checks 640 distinct instructions for Robo, including 277 in the contact that takes its third choice and 345 in the contact that falls back. The two sets overlap.

## The first repeat after 490 visits with Usagi

The same resident and actor finish all 490 first choices without a replacement. Three topics at ranks 234 to 236 set flags 8, 7 and 6. The test checks the live marks and the original entries after they leave the last 100 selections. Three copies of this state try a second choice, a third choice and the backup conversation. Only the three new contacts contribute to the condition traces. The preceding 490 returns are setup, and the separate fresh-profile roster tests still have no replacement for Usagi.

## Two partner lessons with Inu

Two separate new name lessons write 14 and 34 in field 8 of row 163. In each contact, rank 479 is too early and the new name suppresses the partner question at rank 261. Inu accepts rank 0. Both traces include the actor and the return to the ordinary dispatcher. The third choice reaches 270 distinct commands across these two contacts. No imported history supplies a third decline. The backup for Inu is still unobserved by the condition test.

## What selected the final subject

The 2,360 controlled contacts include 705 first choices, 1,645 second choices, six third choices and four backup returns. The script traced 19 of 20 combinations of companion and outcome. Inu has no backup in this group. A separate history test makes three questions per companion use a starting word, a newly taught word and the player. It checks row 1, 163 or 600, the 60-step wait, reply address, word flag, usage and dispatcher return. These fifteen questions include constructed inputs and never increase the 2,360 contacts. The report checks the executable and wrapper of each test, every count and all fifteen addresses.

## Conversation outcomes by resident

In Topic selection, 1, 2 and 3 indicate the choice that returned. B indicates a backup question after the third topic declined. The gray Inu cell stays open even though the word controls can drive that handler. S, L and P are separate controls with a starting word, a lesson and the player. Select any cell for the number of contacts and distinct commands or the exact row and reply address. The test and source links change with the selected group.

## The same seven squares per companion in the README

The Conversation endings row follows the procedure grid for retried contacts. Read the resident panels from left to right. The first four cells count tested outcomes in the selector. The last three use a separate history test. Each color and position is linked to the same observation as the interactive map. A missing or stale report cannot color these rows.

## Inu after two ordinary refusals and one imported flag

A first-day Inu declines the day-five topic and skips a question after either partner lesson. The last draw now tries each of the eight history checks. All 16 marked inputs reach the backup and return. The 32 controls return from the third topic when the flag is clear or in the other bank. The test serializes and reads that flag in memory. It does not show how an ordinary visit could set it. These visits stay outside the ordinary contact counters.

## What happens when every matching word was used

Two Toro filters match 30 and 17 starting words. The Robo filter matches three. Each test exhausts its own group by drawing every word once through the dictionary. All three questions decline and recover with a replacement. Starting a new conversation clears the repeat marks and all three questions now succeed directly. The marks in these six tests are controlled inputs. Normal conversation coverage still counts only the original runs.

## What each ordinary conversation can return

The index follows the original list of 3,118 topics, including each companion's roster order. It finds 5,013 success returns and 81 decline returns. Every return follows a literal and a result instruction. The checker rejects an incoming jump that could skip the literal, a missing return and a changed association with a procedure. Switch data consumes no command positions. The index by itself gives no execution credit.

## Verify the lookup controls independently

The verifier checks both partner lessons, all eight bit positions, each rank after two removals and the bank assigned to each flag. It also checks the before and after results for each of the three starting word pools. Only the topic conditions test supplies these 54 observations. They leave the contact totals and the ordinary command traces unchanged.

## Measure returns from the program trace

The recorder matches the literal, result and return to the same procedure in the combined command masks. A visit to the procedure alone cannot cover any of its exits. The verifier checks the original order, command bounds, executed counts and a separate fingerprint of the visit bits. Restored flags and the tests that exhaust word groups do not set these bits.

## Go from an ordinary topic return to the owning procedure

The new grid follows the original roster order, then command order in each topic. Find unseen goes to the first unobserved exit. Find separate check goes to the controls that use imported history or a dictionary with repeat marks. Show procedure works in either direction. A decline means that particular subject did not run to acceptance. Its replacement can still return normally.

## The same return order in the README

The README draws each return in the same position as the interactive map. Green and blue show acceptances and declines in the combined command traces. Purple and gold identify visits supported only by an imported history or a separate word reuse check. Gray entries have neither observation. The numerator counts the combined traces only. A decline and a successful replacement can belong to the same contact.

## Validate a previous report while rebuilding

The published report tests compare the recorded source stamp to the checkout before reading a previous selection layout. A previous report can still be checked during a rebuild. A source change keeps its results off the current map. Missing rows, altered counts and invalid program layouts still fail validation.

## Repeat lessons for every learned subtype

Each companion learns one word in each of 81 distinct class and subtype pairs through the free lesson editor. Each case starts two repeats from the newly learned row. Agreement leaves a positive trait and disagreement changes the proposed reading without changing the saved reading. Both paths check the script return and which arm of the class switch at `0xC84` actually ran. For actions, the check also follows `0xCD7` into the subtype helper and checks its return against the stored mask. All 810 paths contribute command traces to the lesson tests. These are isolated first lessons.

## The label spoken on a repeat lesson

Including field 9 gives 101 category, subtype and role combinations per companion. The free lesson tests now read the actual message before the first question, with both later reply choices. A separate reader resolves the matching name constants, role insertions and speech ending from the installed KSC file. Each actor has 73 distinct formatted messages across the 202 checks. Two different combinations can legitimately produce the same wording. All 1,010 checks compare message bytes before text layout. They do not compare rendered pixels.

## What the repeat lesson report records

The label reader consumes exactly one response for each combination of companion, word class, subtype, role and answer. Each class stores two bits per role in a fixed order. The report includes the script message address and the distinct text count. A missing comparison, duplicate line, wrong message or result from a different test does not qualify. Only the comparison bits and counts are published. The names come from the player’s installation. The older visit count for a guest lesson stays separate.

## Repeat lessons on the map

The names section arranges repeat lessons into 18 classes. Each row has one pair per companion, with agreement on the left and disagreement on the right. Select a tile to see the word subtype, role, companion, message address and test link. The map shows this section only with the five completed lesson checks.

## Where to read repeat lessons in the README

The README uses the same class order and pair layout as the interactive map. Every row starts with Toro, then Robo, Usagi, Inu and Kaeru. Within each pair, green is agreement and blue is disagreement. Each actor has a separate checked record for both answers. The comparison covers the formatted lines and dictionary effects before returning to the room.

## The room camera after a day-four letter

Each of the 100 day-four visits now exercises R after saving and reopening the room. One press starts following the companion. Opening and cancelling the menu while holding R preserves that view. Releasing R and pressing it again restores the wide camera. The check reads the projection events and compares both save folders before and after the inputs.

## Input checks for each reader

For each reader, match all 20 camera records to their sender, day change and answer between the visit and the cold restart receipt. Require 40 view changes and no file writes. Earlier reports that predate this test retain their original scope.

## The camera result on each letter tile

The existing 100 reply tiles include the camera result after a tested save and restart. The README and interactive map only show that result when all five sets of controls are present. The same visits still count once.

## What the ordinary questions test

The script index binds the rank, procedure, command, original location and two successors of each conditional instruction in all five rosters. It inspects 30 sites in more detail, including how accepted answers reach a range check, how the four seasons are selected and which helper returned the answer text. These are structural checks on the player's copy. They add no execution marks.

## Separate checks on topic decisions

Each topic uses the direction bits of its own procedure in roster order. The letter H identifies a pair completed separately by importing flags. W identifies a pair checked with previously drawn words. A source constraint on a reply, flag, season, age or assigned word never counts as having taken a branch.

## Inspecting the ordinary topic conditions

In Conditional jumps, use Find reviewed topic. The ordinary filter shows separate colors for imported flags and earlier dictionary draws. Find source note and Find separate check cycle through the two groups. Each entry points to its original rank, location, condition number and procedure. Returning to the other views restores their original marks.

## Ordinary jumps in the README

The README separates ordinary topics from the larger command inventory. Both views use the original procedure order. Green requires both directions in the combined trace. The other colors separate imported history, previously drawn words, a single observed direction and tests with no recorded visit. The subset does not change the overall badge.

## The first outing after a letter

For each reader, one cold visit uses the next sender in roster order and the first reply. After restarting, take the first available destination through the room menu. Switch between tracking and wide views, return home with tracking on, then verify both views again. The record binds the two activity numbers and destination to this particular reply. Both copies of the save remain unchanged.

## Outings in the day-four letter grid

A plus sign on the first reply marks a visit that continued outside the room. Open the tile for its scene number and the first activity in each place. The other 95 replies retain their original scope. Older reports without the five results omit the markers.

## The five destinations in the README

The day-four letter caption gives the five scene numbers in reader order. These trips extend five of the 100 visits and leave the reply totals unchanged.

## Music on a trip from the rotation menu

Open the menu as the ten-minute timer selects a new bank. Pick the first destination and go home after the first activity. The null queue test compares the samples of three fades and starts, checks the playback cursor on every update and counts the quiet interval on each scene transfer. The ordinary room controls and the independent invitation still have separate checks.

## The music test follows the same menu into the trip

The outgoing track must match the track chosen at the timer menu. The trip and the return carry their own bank, activity and count of silent music updates. Each validated run includes both transfers and a separate invitation that postponed the music. Older reports retain the narrower timer result.

## The music route in the interactive map

Three tiles follow one visit from the menu to the selected destination and back. The two scene tiles include the count of silent music updates and the next activity. The grid above them still covers all 84 timer draws separately.

## The outing under the music grid

The caption records the three track numbers and travel scene for the tested menu visit. Quiet updates refer to the music queue alone. An effect can continue during those updates. The final system mix remains unverified.

## The wide camera follows both sides of the roof

An outing now keeps its horizontal limits after the first camera sample and when the view pulls back from a conversation. The wide view follows the position with the floor step used by the game. The Toro roof test observes 1,650 live updates before the manual return, compares every moving wide sample beyond the home area and requires the camera to reach both sides. A second visit checks the return deadline.

## Outing records across the five rosters

Each actor can visit 15 of the 19 locations. The test log pairs every manual return with the new home activity. It also checks 61 separate timed returns, including continuity from the previous visit, and records the model, visible pixel count and deadline for each trip. The Toro cases use a private copy of a slot with destination eligibility set for the selected route. These visits test travel and the return to play. Unlocks have separate tests.

## The outing grid

Under Outings, each companion has fifteen scene buttons. Choose one to see the manual return, the separate timer where available and the activity on either side. Toro's rooftop entry includes the extreme horizontal positions. Each button links to the test for that visit.

## The README outing strip

Each strip uses scene-number order for the companion's roster. Green marks menu returns and blue adds the second, timed visit. The interactive grid lets you read each scene number and see the two activities that belong to a visit.

## Conversations at both ends of the roof

Two extra copies of the outing slot let Toro walk to −1800 and +1800 before the player starts a conversation. Both trips require a visible speech panel, a new activity on the roof and the return home. The west conversation opens a word editor that the test cancels. The east conversation takes two answers. During the approach, conversation and retreat the camera must stay within 20 units of the actor and recover the same wide position. These conversations are separate from the fifteen destination visits.

## The shared view during a delivery

A gift brings the visitor into the shot. GAME44(2) uses the same horizontal offset while zooming and while tracking. Previously the camera first moved towards the host and then reversed direction. The held view now rounds the weighted position down on every update. The delivery checks compare twenty zoom samples and six subsequent samples for both answers on each of five outings. They also require the visitor and host commands, six speech panels, the gift and a return home.

## Two independent camera records on the roof

The test log links each camera position to the dialogue directly before it and the new activity afterwards. Zoom includes the approach and retreat. Wide counts updates before the next activity. The two results are independent of which test worker finishes first. Missing, duplicate and reversed camera records fail verification.

## The camera position behind each gift choice

Each of the ten gift receipts includes the first camera position, the shared centre and the number of samples. Both choices must retain the same trajectory endpoints for the same companion. On these five controlled outings the host stands at 400, except for Kaeru at −200. Subtracting the shared offset gives 0 and −600 respectively. The signed coordinates are stored as distances from the left boundary in the test report.

## Camera tiles on the outing map

The two roof tiles show the answer count, the editor, the length of the zoom and the activities that followed. The other ten tiles show both replies for each companion, the gift identifier and the measured camera positions. Each tile links to its own test result and the source of the check.

## Camera movement on the README map

Two squares cover conversations on opposite ends of the roof. Each companion has a pair of squares for the two gift replies. The camera requirement now includes the five delivery tests and the independent roof conversations. These tests run without a window or an audio device. They do not measure display latency or physical audio output.

## Music tables without a PCM export

The Windows header needs the frame counts and loop bounds of 25 songs, plus the opening sound and its savedata alias. The packer now reads the RIFF and SGXD fields in disc directory order and checks both copies of the icon sound. The resulting 27 entries match the previous 3,240-byte catalog on Windows. The 25 ATRAC3 streams also match the installed package. This avoids writing 208,702,580 bytes of intermediate PCM. It does not test speaker playback.

## Generate the two Windows build headers directly from a local ISO

The --from-iso path in [generate-user-headers.py](../tools/generate-user-headers.py) reads the original BOOT and music records in memory. It verifies the local v1.01 disc and writes both headers to a new directory. Running the command with no extracted assets produced 10,340 bytes across two headers. Both files matched the prepared-input path and the headers from the existing build byte for byte. The game still needs its own media and runtime decoder. See [Build](../README.md#build).

## Disc header checks without assets

[Ten synthetic tests](../tools/test_build_headers.py) exercise the two audio formats, loop bounds, delay and sample counts. They also check command arguments, a wrong image, refused destinations, a failed input recheck, an occupied output and a complete successful pair. They run without the ISO, a decoder or a game process.

## Use the selected build headers even after an older export

With the previous include order, both MSVC probes picked the old headers in the source directory. Both now select DOKODEMO_USER_TABLES_DIR. Release built against the compact pair and passed startup, relocation, music and audio tests. Separately, reading the disc in memory produced the same 634 assets (510,024,517 bytes) as the current local media package. The decoder ships separately from these assets.

## What changes with the companion's mood

The five scene tests ran each row at every mood allowed by the original mask. That made 14,579 trials and 42,329 approaches with the background variants. The selector used the live actor state in 14,539 trials, including the seated and walking setups. The other 40 trials cover 20 rows that require previous activity 62. The idle selector rejected those rows, so the tests exercise selection and playback separately. Each trial waits for the actor, checks a repeat request and follows the approaches after a fixed pause. The comparison holds the other inputs fixed. Two builds returned the same timings for all 7,318 rows.

## Activity and conversation timing for each mood

The report keeps the time until a motion releases the actor and the time to approach a conversation, both in game updates. Changing the mood changed the first time on 1,761 rows and the second on 2,154. The sets overlap. Every approach kept the route type recorded for that setup. All three background variants of each destination agreed on elapsed time. The reader rejects missing trials, a different command, an unmarked separate probe or a changed timing. Earlier reports remain readable without mood data.

## Timing cards in Scene activities

Select any activity to see the measured times for each eligible mood. The map underlines values that differ from the first eligible mood. The two timing filters keep the companion and scene filters intact. The activity description now distinguishes the 79 walking setups from the 20 rows that still need separate tests.

## Compare eligible moods in the activity maps

Timing by mood keeps the same row order in the README and in the interactive map. Of 4,753 rows with more than one eligible mood, 962 change only the ready time, 1,355 only the approach time and 799 both. The remaining 1,637 keep both times. Another 2,565 rows admit only one mood, so no comparison is possible there.

## Conversation zoom near the depth keys

The conversation camera now rounds down to tenths when it chooses a depth interval. It interpolates the original coordinate between the two matching angles. Rounding to the nearest tenth could choose the next interval early or jump to the default 30 degrees just below the deepest key. The game and the actor tests share the same camera code. Each companion checks 70 depth and framing combinations, including the floats immediately before and after each key. These boundary inputs are controlled examples.

## Camera tracking during each activity

The test feeds each real movement sample into separate copies of the gameplay camera. One tracks the whole scene and one follows the companion. Each copy starts from a fresh camera toggle. Across 14,579 controlled activity plays, 4,693,436 updates checked the scene limits, both tracking positions, viewing angles and depth curves. The inputs come from the activity tests, including their 20 separately prepared rows. These are component checks. They do not measure screen pixels or imply every activity occurs in a normal playthrough.

## Sample counts from the motion records

The source row and mood log supplies an independent count of camera samples. Each trial contributes its own ready time plus the fixed 30-update pause. The comparison rejects missing, repeated and out-of-order scenes as well as a lost mood or pause.

## Camera limits by scene

Each of the 100 scene summaries records the number of trials, movement updates, outer actor coordinates and updates past each camera limit. The wide view reached a horizontal limit on 484,371 updates and the closer follow view on 198,382. These counts describe the target before camera easing. They do not measure visibility or clipping. The verifier checks the per-scene play and update counts against the independent timing record and rejects changed bounds. Older records stay readable without these measurements.

## Compare camera limits by scene

The Scene activities section now shows a numbered square for each companion and scene. Switch between Wide and Follow to see which horizontal limits the actor passed. Choose a scene to see the measured positions and update counts in both views, then open the activities for that companion and scene. The panel needs complete camera measurements from all five scene tests.

## Two camera grids on the README

Each grid has 20 scenes per companion. A square shows whether the test ever crossed the west limit, east limit, both or neither. At least one target reached a limit in 95 of the 100 wide camera checks and 70 of the 100 follow camera checks. The update counters use the same positions and camera modes as the interactive map.

## Follow view at the end of a walk

In the festival scene the camera could stop before the companion reached the last stall. With follow enabled only a small part of Toro remained visible. The Windows view now reserves 480 world units on each side of the actor origin. This is a framing approximation. The original follow position, movement path and angle are unchanged. Conversations start at the visible position. Headless checks covered both directions, both dialogue modes and the return to wide view. In ten endpoint renders across scenes 13 and 17 the rightmost actor pixel was at most 474 of 479. At this step all ten matching wide renders stayed byte identical. The rabbit still reached the right edge in two of those wide renders.

## Wide view and dialogue return

An off-axis rendering of the two wide views showed 63 pixels beyond the last column at the festival and 28 at the stores, all on the rabbit. Reusing the close margin still lost one pixel. Wide framing now allows 544 world units and the view adjusts gradually as a conversation ends. This Windows adjustment leaves the original track, timing and scene boundaries in place. The ten wide endpoint renders now end at column 473 or earlier. All ten follow renders still match the prior fix byte for byte. The first combined test request stopped before execution because it lacked two helper targets. Building both helpers allowed the five scene checks, five delivery checks and the out-and-back test to pass.

## Checking past the right edge

Each companion walks to the stalls in scene 13 and the shops in scene 17. At the endpoint the test shifts the projection by 144 pixels, preserving depth. Comparing the same view with and without the actor detects pixels that would fall outside the normal viewport. The 20 samples cover two views, two poses per companion and five companions. Their last occupied columns were 412 to 474 with a 480 pixel viewport. This checks those specific poses with daytime lighting. It does not certify every animation frame.

## Where the Windows camera moves

Of 4,693,436 movement samples the Windows camera adjusted 18,558 wide views and 32,415 follow views. In 13,984 of the follow samples the actor origin alone would have fallen beyond the viewport. The adjustment keeps space for the pose, so it can also act before the origin reaches an edge. Counts refer to actor updates, not unique player sessions. The 100 original travel summaries are unchanged.

## Matching camera summaries to rendered poses

The journal binds each set of 20 movement summaries to the two endpoints in both views. The counters and pixel bounds survive independent checks for trial order, movement count, command, lens and rectangle size. A changed or incomplete set cannot populate a current map. Older records can still be read without those measurements. The first unit expectation counted 100 fields. The corrected test uses 20 triples and four sets of five bounds, or 80 fields per companion. A separate set rejected 1,215 incomplete, changed or outdated reports.

## Inspecting the corrected view

In the activity map, select Windows framing and switch between Wide and Follow. Each square counts camera adjustments in one scene. A gold square indicates that the actor origin would have left the unadjusted follow view. The endpoint controls open the measured rectangles in scenes 13 and 17. These rectangles describe the actor pixels that changed against a fixed background. They do not predict the bounds of every pose. The view and keyboard controls were checked at 25 widths.

## Windows camera squares in the README

The Windows framing strip uses scene order 0 to 19. Each square shows which camera applied an adjustment at least once. In the controlled activities 89 companion and scene pairs needed no changes. One used follow adjustments alone and ten used both views. The strip also reports the closest measured right edge from twenty rendered samples. These measurements do not add new completion credits.

## The camera button at the last store

The out-and-back test now adds two independent scene 17 visits to the original 15 destinations and two roof conversations. The second input records a previous Robo through the profile API. Both trials use the same Toro slot, outing selection and activity turns. Activity 956 reaches the last store. In the first stay R leaves the wide view unchanged. With a previous resident it enables follow and a second press restores wide. The two wide frames match in all 130,560 pixels at each matching update. The middle frames differ at 129,411 pixels. Both visits return to activity 408 with the slot unchanged. The controller path is exercised through button bits. Hardware and the full process of earning an earlier stay are separate checks.

## Recording both store views

The new store record must match the model loaded for Toro in scene 17. It records the activity serial, the first observed frame, the three camera positions, the number of differing pixels in the middle frames and the return to a home activity. A missing, extra or malformed report cannot stand in for the two visits. Older reports remain readable without this independent check.

## The store visit on the scene grid

Under Windows framing, select Toro at the store to inspect scene 17. The actor bounds come from the controlled endpoint render. The separate store visit shows camera X before and after each press of R, the difference between the two matching frames and the next activity at home. Its link opens the out-and-back test. Reports without that check omit the shortcut and the card. The Windows guide now covers follow mode on outings.

## Greetings beside the speaker

Calling a companion at the right edge of an outing could cover their face or move the greeting off screen. Windows now projects a point to the left of the speaker at ground depth and uses the existing yellow panel with a right-facing tail. This only changes placement for the five-column attention message while the camera is framing a lone walker on the right. It leaves the script, palette, timing and other speakers alone. The extra clearance is a Windows adaptation. It carries no claim of matching the handheld layout.

## The greeting at the last stop

Each companion now renders the attention panel in scenes 13 and 17 in both camera modes. With the earlier placement, two of the twenty panels disappeared. Sixteen more covered a total of 7,062 actor pixels. With the adjusted placement all twenty panels appear with the speaker fully visible. The nearest panel ends 13 pixels before the actor. These are endpoint tests of the panel and tail. The text and conversation have a separate check.

## What the greeting tiles measure

The scene report keeps the two panel draws next to the bound for the same actor. It records visible pixels for each placement, the original overlap and the rectangle of the adjusted panel. A missing, clipped or overlapping adjusted panel invalidates the run. The per-companion record also checks the camera order. Older runs can still show their available scene data without greeting counts.

## Calling a companion outside the store

Two more visits call Toro at the end of activity 956. Both render the same 156 text pixels, accept the first answer, close the word editor and finish all five messages. After the last message the follow toggle clears before the camera has returned to wide. Both visits resume activity 953 on the same update and return home to activity 444. The earlier two camera visits still press the button twice and reach activity 408.

## The greeting and the return to wide

The out-and-back record now includes the frame of the call, visible text pixels, the right edge of each gold border and the order of the camera reset, activity and home return. The reader matches the call to the earlier store walk and refuses missing observations. Earlier records still contribute their own camera measurements without receiving a greeting result.

## The greeting beside the actor

The scene grid adds the greeting envelope in gold beside the actor in green. Each diagram reports the horizontal gap, measured from the rightmost panel or tail pixel, and whether the earlier placement was missing or covered the actor. The rectangles describe layer bounds at the end of one walk. They do not measure text legibility for every message.

## Twenty greeting tiles

The framing grid includes four greeting tiles per companion. A tile shows the measured horizontal gap in pixels. Its colour indicates a restored panel, a corrected overlap or an already clear placement. Clicking a tile selects the corresponding camera and scene. Arrow keys move between gaps, with Home and End for the first and last samples.

## The greeting strip in the README

The README plots the four attention views for each companion in scene order, with wide before follow. Gold marks earlier overlap, blue a missing panel that is now visible and green an earlier view that was already clear. All twenty checked views are clear on Windows. The interactive page links the same samples to the actor and panel bounds.

## The two calls on the scene page

Select Toro in scene 17 under Windows framing. The camera comparison and the contact from that same point show different return activities. The second entry reports the text pixels, the outer edge of the gold border and the timeline from the end of the dialogue through the first new activity. The link opens the original out-and-back test record.

## Stable controls on the scene page

The greeting grid stays beside the diagrams when space permits. On narrower screens it stays above them. Toggling the visit details leaves the same buttons under the pointer. The page also highlights the selected gap on keyboard focus.

## Keeping a walking pose in frame

The Windows camera could cut off a walker's feet at the front of the office and the top of a jump elsewhere. For each visible mesh it now uses the same weighted vertices, joint layer and pose blend as the renderer. It pans vertically within the interval that keeps those vertices on screen. If the interval closes it also opens the lens. Short previews of the current animation ease the change without advancing the actor, triggering sounds or choosing the next motion. Conversations take over from the visible pose. This is a Windows presentation adjustment.

Six paired frames from scene 4 and scene 10 covered wide view, follow and the return to wide. The original framing lost the bottom of the feet. They are visible after the change, with the same activity, frame numbers and home returns in each pair. A fixed depth adjustment had left 62 clips in 14,450 samples. An early measurement that reused uncleared depth was discarded. Measuring the current pose fixed the clips but produced some abrupt jumps. Sampling the motion ahead cut changes above four projected pixels from 1,340 to 461 on the same 2,023,868 follow updates. That estimate adds the projected vertical pan and lens change at the actor's depth. It does not measure optical flow or guarantee perfectly smooth motion.

## The nearest pose in each scene

For each of the five companions and twenty scenes, the activity test keeps the first pose at minimum depth across all the sampled walks. It renders that same pose in wide view and follow view, with and without the vertical correction. Translating the projection in two halves checks 136 extra rows above and below the screen. The previous projection dropped 4,468 pixels across 18 wide samples and 11,890 across 30 follow samples. No pixels of those 200 actor layers fall outside vertically after framing. Scenery, shadows and intentional occlusion are excluded from this measurement.

## Following a continuous walk

The activity suite also follows the first occurrence of every command per scene and companion. It keeps both cameras running from the start of that action through its ready pause. The sequence check covers 5,927 runs and 2,023,868 updates in each view. It renders both actor layers at entry and every 47th scene update within the selected runs. All 97,578 sampled layers kept their pixels inside the top and bottom edges. This count includes both views. The horizontal position and the original lens state are checked at every step. Timing and other eligible moods still have their separate coverage.

## Validating the vertical measurements

Each view records the command, update, ground depth, occupied rows and pixels. The two samples must use the same pose. The motion counters must agree with the number of distinct commands in the scene. The importer keeps a separate ordered digest for each actor. Changing any one of the 3,100 new numbers in the five local reports invalidated the corresponding trace. Earlier reports remain readable without these measurements.

## Two visits to the front of a scene

Two additional controlled visits in game-out-and-back reach Toro near the viewer. In scene 4 the actor stops at X 700 during command 547. In scene 10 the actor is still moving left during command 732. Each visit uses the in-game R control twice with the previous companion recorded in the test profile. The test checks the actual view heights and follows the return to a home activity with the input save unchanged. The two visits leave the original fifteen trips and the store and roof tests independent.

## What the two returns verify

Scene 4 uses background 43. The camera reports heights 535 and 858 on the way into and out of follow mode. Scene 10 uses background 61, with heights 563 and 942. These are the integer readings on the two switch updates. Each visit needs its own model, command, activity serial, switch frame and later activity at home. No extra visit is added to the main destination count.

## The full pose view

Under Camera limits by scene, choose Full pose. The grid compares two Windows projections of the same pose. Gold marks the views where the previous camera cut off visible pixels at the top or bottom. Pick a square to see both views of that actor, the activity number and the measured pixel rows. The sample is the closest measured pose for each pair. A green square applies to that sample only.

## What the camera did between samples

Each Full pose tile links to counts from the continuous walks in that scene. Height and lens counts show how many updates adjusted each quantity. They can overlap. The Follow estimate projects the change at the actor and counts shifts over four pixels, skipping boundaries between commands. The peak rounds up to tenths of a pixel. The sampled poses and all the update counts have separate totals.

## Full poses on the repository map

The two Full pose sections show twenty scenes per character. Gold means the previous projection lost pixels at the top or bottom. In the Wide sample that affected 18 of 100 views. In Follow it affected 30 of 100. The two totals count camera views, so a scene can occur in both. Each sample uses the same pose for the earlier projection and the adjusted one.

## Toro in the office and the second close view

Choose Full pose and one of Toro's two camera tests. Each link opens an activity in the same scene as the sample. The separate visit panel identifies the command actually in progress when R was pressed. It also shows the two height readings and the later activity back at home. The nearest pose and the visit can come from different commands.

## The side of a moving pose

The camera followed the root, but Robo's head and Usagi's ears or feet could still pass the edge of the frame. The Windows view now checks the horizontal extent of the mesh used for vertical framing. Each vertex contributes a range for camera X at its own depth. The side adjustment blends back as the character moves inward. Tracking limits, addressable actions and the active motion clock are unchanged.

Two runs checked the same nine moving poses across five destinations with the scene and actor layers together. Moving the projection sideways for measurement exposed 381 actor pixels beyond the earlier viewport in total. The adjusted frames fit those poses. One of them is an especially wide movement during command 1019 in scene 19, when Robo stands at X 2800. The initial test based on root distance missed that example. The comparison also separates this effect from abrupt movement. With Robo and Usagi, looking ahead in the current clip reduced the largest projected change in the side correction from 9.96 to 3.46 pixels. This measures the additional offset, not the total camera speed.

## Side edges during a walk

The scene jobs use two translated projections at the original pixel scale. Together the two strips show columns from −240 through 719. The check covers the same cadence as the height samples, every update with less than 660 units to either side in the earlier projection, and every new lateral adjustment. That last group includes the movement in scene 19, even when the actor's root stays near the centre.

Of 49,320 Wide samples, 10 lost pixels in the earlier projection. Follow lost pixels in 855 of 63,626 samples. All 112,946 adjusted actor layers fit, including the samples where the side correction was zero. Background occlusion is checked separately on the nine matched views.

## Side clearance by destination

The run record keeps Wide and Follow separate for all five companions and twenty scenes. It checks the number of sampled layers against the continuous run, the count of earlier cuts against the adjusted frames, the measured first and last columns, and the largest projected change of the correction. A per-character digest binds all forty records in scene and camera order. Replay checks rejected 1,400 individual counter changes and five missing groups. Older reports without these samples still open without showing side results.

## Side edges on the camera map

Under Camera limits by scene, select Side edges. Each square combines one companion, scene and camera. Gold identifies earlier cuts. Blue indicates a side adjustment without a measured cut. Select any square to compare Wide and Follow. The bar spans the outermost occupied columns across the selected samples. Counts of adjusted updates include the gradual return to the tracking camera.

## Side edge strips in the README

The two Side edges panels use the same samples as the interactive map. The numeric headings count actor layers. Each strip has a hundred tiles, one for each companion and destination. The three Wide and six Follow tiles in gold are the scene and camera combinations with an earlier cut. The three blue Follow tiles show a movement adjustment with no cut in the samples.

## Side cuts with the actual background

When a scene and camera have an earlier cut, the scene jobs keep the pose with the most missing actor pixels. That pose is rendered with and without the actor, in each projection. The comparison uses the side indicated by the correction. During the movement in scene 19, Robo's logical location was on the right while its foot was on the left. All nine records match the independent before and after frames, with four poses for Robo and five for Usagi. No test frame is packaged with the game.

## What the nine scene replays record

Each camera with an earlier cut needs a scene comparison, in roster order. The record includes the activity, the scene update, the original visible columns including any overrun, the adjusted columns and the visible pixel counts. Checks rejected changes to each of the 90 measurements, to the five replay counts and to missing groups. An older camera summary keeps its results without gaining a scene comparison.

## The scene comparison in Side edges

Select a gold side tile to see the background comparison for that scene and camera. Each pair uses a common scale. The vertical marks are the screen edges, and each bar spans the first and last columns that change when the actor is drawn. The original columns extend beyond either 0 or 479. The fitted bar stays inside the same marks.

## The command behind a cut

Each scene comparison links to the action playing in that particular frame. The link opens both the matching ASC number and the correct companion. The camera selection remains available on returning to the scene grid.

## All nine scene comparisons from the keyboard

Use Previous example or Next example to visit all nine actor and scene comparisons. The controls change the camera and tile together, wrap at either end and retain keyboard focus.

## A greeting that leaves the speaker visible

The yellow attention panel covered Toro at the stall and waterfall even when tracking stopped short of the camera limit. The Windows layout checks the projected triangles at the height of the text and tail. It holds the chosen side during the gesture and can lift the panel above a raised ear. Only the solo five-column greeting uses this rule. The script, camera, speaker animation and text stay unchanged.

In 11,854 paired end poses the previous layout covered part of the speaker 222 times. The revised layout cleared all of them. In 14 additional comparisons with the background and lighting drawn, 12 panels moved and two stayed unchanged. The 7,924 previously hidden speaker pixels were clear. Four full outings from separate inputs kept the same 156 glyph pixels in the greeting. These are native render checks against the earlier Windows layout.

## What changes as a speaker moves

Each of the 5,927 walks now checks both camera modes at readiness and for the next 30 updates. Across 367,474 panel draws, the previous placement covered the speaker in 6,761 frames. With the new layout the panel stayed visible and clear in every measured frame. The test also tries placing each frame independently. It would have switched sides 170 times. Carrying the chosen side through the gesture prevented all of those switches, lifting the panel in 67 poses. The comparison uses an empty panel on the actor layer to measure occlusion. It does not count these projections as conversations.

## Motion traces by speaker and camera

Each scene records seven counters for each camera. The reader matches walk counts to the motion run and checks each actor’s ordered trace. It rejected 1,400 individual counter changes and five missing groups. Earlier camera results remain readable without acquiring these measurements.

## Two more places to call Toro

The tests follow Toro to the shrine and the waterfall, then call him on the right edge in the wide and follow views. Both full frames of each greeting contain the same 156 glyph pixels. The two shrine visits each accept two answers. Each waterfall visit accepts one answer and closes the word editor. In all four, Toro starts another activity at the destination before the player takes him home. Each trial starts from an independent slot copy. The follow view uses a previous companion recorded through the profile API.

## What the four visits establish

Each place needs a wide view and a follow view of the same approach. The record identifies the activity, the stop, the first visible text, the answers, the next activity and the trip home. The two waterfall conversations can differ in length. The reader refused all 64 single omissions from a complete test run.

## Greeting visibility on the activity map

Choose Greeting visibility in the camera panel to see the 31 frames sampled per activity in each view. Gold counts frames that previously hid part of the speaker. Blue counts other frames where the panel moved for clearance or stability. Green counts frames left alone. Selecting a tile shows both lenses, including the number of actor pixels that the old layout covered and the number of side changes avoided.

## Greeting visibility in the README

Read these squares by activity group. Of 100 companion and scene pairs, 27 had a covered pose in the wide view and 47 in follow. The headings count affected frames. The rows use gold for a former overlap, blue for other layout corrections and green for groups with no change. Both rows are omitted when one lens is missing.

## The full conversation behind a greeting

Select Toro at the shrine or waterfall and switch the camera mode to inspect an independent visit. Each record shows when he stopped, when the panel fully opened, the right edge, the answer count and the activities after the conversation and back home. The greeting samples above it cover all tested walks for that character and scene. The visit below follows one route from a separate save copy.

## Go straight to the tested conversations

Two links jump to Toro at the shrine and waterfall. Enter and Space select the correct scene and move focus to the test link in its details. Changing the lens keeps the selected place. The same navigation also works for the earlier camera tests. Both pairs were checked from 320 to 1,920 pixels.

## Find a destination by name

The scene selector, activity squares, camera records and outing summaries share the same 20 English labels. The number in parentheses is the scene ID. The 478 nonempty destination entries across the five scripts cover 19 places outside the home. Scene 6 represents both the public bath and the pool. Scene 7 is the street stall. Scene 13 is the shrine where the festival stalls appear.

## Leave room for a speaker beside a full dialogue panel

On Windows the full dialogue panel could hide an ear, a hand or part of the speaker's face. In the solo nine-column view the panel stays on the right. The camera checks the current pose and the same motion clip as it approaches. It reserves more room when the pose needs it and releases the offset with the zoom. Paired shots, small greetings and script targets keep their own rules.

Seven headless journeys from the same test inputs produced matching message addresses, dimensions, styles and shot modes for 16,364 fully open frames. The original Windows overlay covered actor pixels in 7,765 of those frames. The revised view had no measured intersections or actor pixels on the screen edge. Seven aligned panel interiors matched, including four with visible glyphs. A trial that shifted every shot left failed the cabinet check before Toro's farewell. The conditional placement passed the unchanged check. These figures describe the sampled Windows paths.

## Check a full panel at each ready pose

The five scene jobs hold one ready pose per distinct action. Each case takes 32 steps into dialogue and 28 steps back to wide, keeping the script-owned camera coordinates, field of view, interpolation and mode intact. The test checks the added camera movement on the actor plane, switches to a paired shot in a separate copy and checks for residual offsets after the return.

Across 5,927 poses the earlier Windows projection had 1,093 overlaps covering 210,256 actor pixels. Four poses put a total of 72 actor pixels on the edge. The current projection cleared both checks. The test draws the actor and an empty four-line panel with its tail as separate layers. Eight additional full room comparisons included background objects and lighting. These held poses are separate from the live introductions.

## Validate each dialogue view

Each of the 100 views records the number of activities, earlier overlaps and edge contacts, their pixel counts and the number of horizontal and vertical camera adjustments. The reader checks the scene order and requires the walk count to match the same actor's movement test. It checks all fields against a digest for that actor. Missing data stays unmeasured on an older report. Five omitted sets and 700 individual counter changes were rejected on the measured inputs.

## Inspect dialogue clearance by companion and scene

Choose Dialogue close-up under Camera limits by scene. The 100 tiles each cover one character in one location. The detail bars distinguish a panel covering actor pixels from the actor reaching the screen edge. One pose can have both issues. In the office, for example, 43 of Usagi's 59 poses had an overlap and four touched the edge. All 59 now clear both checks.

## Dialogue checks on the README map

The README shows one dialogue tile per companion and location. Gold marks the 68 cases with an earlier overlap or edge contact. Blue marks the 16 other cases with a camera adjustment. Green marks the 16 cases that needed no camera adjustment. These are native rendering measurements within existing checks. They do not increase the feature count or establish PSP matching.

## The opening line in the room

The Robo, Usagi, Inu and Kaeru introduction tests check the first full panel in the actual 480 by 272 framebuffer. Each must show the panel interior across columns 306 to 461 with visible text. The Robo case also samples the cabinet edge against the wall, so a misplaced speaker cannot pass on the panel position alone. On the first full panel, the measured red-channel difference was −12.7 in the earlier Windows frame and 135.8 with the camera correction. Toro keeps the existing cabinet and return checks.

## The title warning for an empty save volume

The media builder now reads the three low-space strings used at 31470 from the player's BOOT. The first two wrap after 21 and 22 characters. Their first lines occupy 316 and 318 pixels of the 320-pixel text box. The confirmation hint shares its source with the clock notice. Building both from the same disc preserved all 634 existing assets and added one 146-byte file. This check covers the media only.

## The second space check at Select Menu

A slot can still be absent when the menu reads the volume again at 34130. A result below 800 KiB now keeps the New Pokepi command enabled. Choosing it opens a single confirmation at 31470. Holding Circle through the opening, pressing Cross or combining a direction with Circle leaves it open. A fresh confirmation starts character selection through 3173C. With the boot query reporting 800 KiB, five menu readings exercise zero, one byte below the threshold, the threshold itself, one byte above and 4 GiB. Both notices match the positions of all 2,369 fully opaque font pixels. These tests substitute the reported byte count on an empty installation. They create no save.

## Before the first opening frame

The startup probe at 191E4 now follows 19224 and waits for confirmation before entering the title. The boot and menu strings come from two separate sets of matching BOOT records. The test holds Circle through 330 updates of the first warning, checks its text, dismisses it with a new press and compares all 319 RGB frames against the existing opening reference. One volume recovers by the menu, another stays below 800 KiB and warns again. Together with the five menu cases all seven reach the character carousel without creating a save. Windows uses the reported available bytes even above 4 GiB. This checks controlled readings on a real empty installation, without filling a disk.

## Returning from the character carousel

Back resets the profile at 30E70. It does not change the mounted volume. All seven cases now enter the carousel twice, with the same menu decision on each visit. The tests count two storage queries, eight visible warnings across boot and both menu visits, fourteen carousel entries and seven arrivals at the nickname keyboard. No profile is adopted.

## The title capacity matrix

The release verifier requires all seven ordered pairs from game-title-transition, each with its boot notice, first and repeated menu decisions, query count and final panel. It also checks the opening length, complete text mask size and carousel total. A missing decision, another runner or a changed reading prevents a current pass. Older runs without these measurements have no storage rows.

## The slot changes while the title is open

The title test runs on a private copy of a completed stay. When the slot arrives during the opening, Continue loads the empty room. When the slot disappears, New Pokepi uses the menu free space reading and opens the carousel after confirmation. The last case adds a slot during a boot warning, confirms that warning and removes the slot after the second read. Continue uses the profile it already read. Each case checks both menu settings and the bytes of all six files in the isolated mount. The original slot stays unchanged.

## Evidence for each title clock and slot decision

The Windows record keeps three slot changes and five clock comparisons. Each comparison records both clock values relative to the save, notice count and the last observed screen. One route ends as the transition starts. A separate later-time route reaches the empty room. Current records require all 45 measurements from the pinned test and wrapper. Older records with no slot or clock rows leave the grid empty.

## Inspect startup decisions on the interactive map

Startup groups the seven empty-volume cases and eight cases involving a saved slot. Select any of the 45 stages to read the observed outcome and the corresponding test and source links. For an empty slot, Back uses the menu reading again. The saved routes separate clock notices, character selection, the start of a transition and arrival in the room. These tiles describe checks within the existing title requirements.

## Startup decisions on the README map

The static map shows the same 45 steps as Startup. Green shows direct input, gold a notice to confirm and blue a profile read or continuation. The two sets of rows separate the empty-volume measurements from the completed-stay and clock tests. Each square carries the case, input stage and outcome. Stale runs leave this section out.

## Select Menu direction priority

A repeat of Down at New Pokepi used to give way to Up in the same update. The recovered 312E4 branch now checks Down first. A repeat at the lower edge consumes the direction sample without wrapping. Circle on that update still opens the replacement question because the selection did not change. The input test drives all three starting rows, nine direction pairs and both Circle states. The earlier implementation produced four mismatches. The revised 54 checks cover 24 moves and 15 actions.

## Confirm and Back at the character carousel

The carousel checks Right, Left, Circle and Cross in order. With both face buttons newly pressed, 31AC0 enters character selection before 31AC8 reads Cross. Previously all five companions took Back. The input test now covers 16 button masks at each of five characters, including wraparound. It records 60 moves, 10 confirmations and five cancellations. In the full cold title path one simultaneous confirm and cancel reaches the nickname keyboard. Before and after renders started from the same 480 by 272 screen. After 180 more updates the old build showed Select Menu and the corrected build showed the nickname editor.

## Input outcomes from both title panels

The verifier reads six rows of nine Select Menu decisions and five rows of sixteen carousel actions. It checks row order, selection changes, action totals and conflicts, then stores 134 small numeric outcomes alongside the 54 storage measurements. An older title record with no input rows can still show its original storage tests. A current run requires the complete set from the title test program.

## Select Menu and carousel control map

Under Startup, the Select Menu grid alternates plain input and a new Circle press. Each direction is released, newly pressed or repeating. The second grid pairs four face-button states with four horizontal inputs at each character. Use the cursor keys or select a tile to see the action taken. Green covers confirmations, blue movement, gold Back and gray an unchanged selection.

## Title controls on the README map

The README adds the same 54 Select Menu and 80 carousel inputs. These are 84 movements, 25 confirmations, five cancellations and 20 unchanged selections in the native title state. The controls grid uses the same keys as the interactive map. It describes selected states within the title checks, without extending the count of game features.

## The player on a replacement adoption

The title reads the **player** as well as the slot choices. After a successful menu read and again on returning from the carousel, BOOT 342D8 copies the saved actor, both names, gender, birthday, blood type and phone. 3440C converts the birthday digits and derives the sign. Confirming a replacement keeps those fields. With all seven rows present, 32184 goes straight to confirmation. No opens review. An empty installation still starts a guided profile.

On a private copy of a completed stay the Windows form used to display the new companion and six blank rows. After the change it displays all seven, including the saved 29 February 1980. The replacement test backs out of the first prompt and the carousel, then changes from Toro to Robo. It declines form confirmation, edits the player, reconfirms gender and the leap day, skips the derived sign and reopens blood type and phone. The prior slot remains intact through review. It checks the resulting profile, learned word, friend record, diary and a separate cold room entry after a System save.

## Nickname after cancelling an edit

The nickname belongs to the selected companion before the keyboard opens. 31B28 keeps a nonempty nickname on the same actor. 31B48 installs the other actor's default before 31CA0, even when the editor subsequently returns Cancel at 31CD0. Returning to Select Menu reloads the stored nickname through 30E98.

A controlled four-character nickname on a completed Toro slot distinguishes the two returns. The test visits Toro, Robo and Toro again, cancelling the keyboard every time. The draft lengths are 4, 3 and 2. Leaving for Select Menu and reopening the carousel restores length 4. None of these edits writes the slot. Two matched Windows runs differed on the third visit in 461 pixels, all within the nickname. After reopening at Select Menu the entire 148 by 28 text strip matches the first visit.

## Returning companion choices

The title controls test starts each of the five saved companions at the center of the carousel. For each one it chooses all five companions through the ordinary directional controls, makes the nickname editor return an accepted value and waits for the full form to request confirmation. All 25 routes check character, row, field mask, gender, blood type and the date with its derived sign. Inputs include the date change from 1999 to 2000 and two leap days.

The inputs here are controlled profiles and editor returns. The separate completed-stay test exercises the actual keyboard, menu, slot and reload for Toro to Robo.

## Evidence for each replacement step

The Windows record links controlled companion choices to game-title-transition and a completed-stay profile to game-readoption. Each of the five target masks belongs to one starting companion. The second test records four visits to the keyboard, the seven present fields and the new companion after the real save. The reader requires the matching executables and scripts, checks 47 integer observations and keeps old runs without these measurements separate.

## Parallel tests account for child processes

A test launcher may run several native processes at once. CTest now reserves two slots for paired launches and the two starting-outing workers, three for the wider exchange and outing groups, and five for the repeat-card checks that include five separate refusals. The four additional-outing groups already reserve two. This scheduling change keeps all 340 registered tests and their existing inputs. The job limit applies to this CTest run and does not include unrelated programs.

## Replacement detail in Startup

Startup now separates 25 controlled title choices from the four nickname visits and seven displayed form rows of the completed-stay test. Select a square to see the saved date, current actor or field and a link to the corresponding test and source. Keyboard navigation follows the visible grid. Missing or stale replacement records hide the section.

## Replacement checks on the README map

The map labels 25 controlled companion pairs, four draft lengths and the seven displayed fields from the replacement test. The square colors distinguish these measurements. None adds extra feature or acceptance credit. Old and stale reports leave out the group.

## Returning from a solo close-up to a pair

An outing gift exposed an interaction between the new Windows panel margin and the tracking camera. On Usagi's first shared frame the tracking origin was 732, while the drawn frame started at 1105.36. Passing the second value to the tracking filter left the camera two units off center at sample 26. The original failure and the same result on an isolated replay are retained locally.

The shared approach now carries the visual offset separately, reducing it with the existing curve. Tracking continues from its own position. The gift test checks both trajectories on all twenty approach samples, their equality on all six subsequent samples and exact centering by the last one. Both Usagi responses reached zero on sample 26. The first matched 480 by 272 frames were identical. The Windows visual adjustment is independent of the question, inventory, timing and gift logic.

## Shared views at the end of each activity

The five scene suites exercise each of the 5,927 distinct activity endpoints in the 100 character and location combinations. Each starts from the same settled solo view, with and without the dialogue margin. The first shared frame retains the last visible pose. All 154,102 samples compare position, zoom, interpolation and camera mode against the control, as well as the visible horizontal and vertical displacement. The last six samples must coincide exactly. These controlled poses supplement the ordinary outing gift tests.

## The second doorway in the home room

The old camera waited for the actor to pass 3700 before moving away from the table. The original 82A8 selects the hall when home X exceeds 2500. The near limit of its 3700–4500 rail serves another purpose. In the wide view 7D68 holds the camera at 3700 once the previous position reaches that end. Leaving the hall releases the hold. The following view has its own padded limits, and destinations keep their own track.

Four timed home visits from saved games exercised ASC 162 on the ignored invitation path with Robo, Usagi, Inu and Kaeru. Of 11,074 matched samples through the next activity, 5,841 belonged to the long action. All actor positions, mode flags, commands and frame numbers matched across builds. The hall held for 799, 916, 872 and 934 updates respectively. Peak horizontal travel per update dropped from 150–157 units to 138. In 414 matched 480 by 272 snapshots, 212 frames changed. These local Windows comparisons preserve the disappearance of a companion behind a closed door. They do not measure pixel parity with PSP output.

## The long household action on all five characters

The actor test requests ASC 162 once per character after the entrance. The actor advances the sequence through 167, opening and closing both doors before the next ready signal. A separate per-update calculation checks the room rail, its change at the threshold, the stop and its release. Additional inputs check an actor on either side of 2500, a pair returning from a conversation, a follow camera and an outdoor location. These are command-level tests. The four saved-room journeys used the next timed action chosen by the game instead.

## Door and camera measurements in the test result

The actor test records seven values per character, covering the elapsed updates, commands 162 through 167, actions on both doors, first hall update, hold duration, release and request count. A successful current actor run must supply all five ordered records. Missing measurements on older reports leave this section empty. Failure of the actor test cannot supply a camera result.

## The entrance hall on the camera map

The activity map shows the hall entry and return updates, the time the camera held at the doorway, both door cycles and six actor commands per character. Selecting a square links the same character to ASC 162. Keyboard users can move across measurements or down to the next character. Old or stale reports supply no squares.

## The five walks on the README map

A compact row for each of the five measurements now appears in the README camera section. Each column covers one character. Entry and return are update numbers. Hold is a duration. The two bottom rows count the background actions and actor commands. These controlled walks total 6,959 updates. They do not increase the number of registered features or acceptance requirements.

## Keep the selected lesson category on screen

The teaching menu has 19 choices and space for 11 lines. On Windows the panel scrolls ahead by a line and limits the visible origin to keep the highlighted text inside the paper. The cursor and timing still come from the conversation. The old highlight was visible at 29 of 48 checks. The regression checks the actual marker after both wraps and while holding Down.

## Kana and alphabet labels follow their own key groups

Choosing katakana used to turn the Latin keys lowercase while the picker still started with uppercase A. Each board now uses its own active group. The mixed keyboard test enters and erases real characters, reopens each page and compares its pixels with the matching board. The prior frames disagreed at 2,281 pixels on the Latin page and 1,201 on the kana page.

## Show the selected gift before accepting it

An immediate Up on a five-item offer used to leave the last item below the 186-pixel viewport. The offer now brings the selected item into view if the normal easing falls behind. Tests wrap both ways, keep the short scroll animated and confirm the item from storage slot 9. Confirmation leaves that item in storage for the owner of the transfer.

## Keep notebook selection clear of the footer

The paper has room for seven rows but the controls share the bottom row. Windows keeps the selected word within the six-row target on long repeats and wraps. After 439 lessons on each character the test follows all 437 words on the date tab, wraps from the newest to the oldest and back and opens the actions on the selected word.

## Read the archive slot before copying

A wrap from slot 1 to 10 used to move the highlight hundreds of pixels below the list. The archive keeps the active row within the three-row view during easing. The regression copies into slot 10 and returns to slot 1 without the previous 70 idle updates between a wrap and the next action.

## Discard field focus with a replacement draft

Leaving replacement via Select Menu discarded the text draft but remembered the phone row. The next complete form now starts on the nickname again. The expired-slot route checks both reviews and the first Down press, which should reach the player name. The draft stays intact when returning to the same review.

## Carry held directions into the Options prompt

Options samples the horizontal keys while the prompt opens. Apply now starts from that same key age. Two adjacent starting ages exercise the different first repeat frames. Both use No to retain the preview and Cross to restore the previous settings.

## Selection checks across eleven test runs

The recorder reads thirteen observations from eleven test cases. The archive test includes a second draft check. Records bind to the program and launcher of each test. A missing row, a changed counter or a value of the wrong type fails verification. Older reports without these observations leave the selection panel empty.

## Input checks in the interactive map

Under Room menu commands, six controls and five character notebooks link to the test and Windows code that own each result. A selected tile explains the input and what stayed visible. Use the arrow keys to step between them, Home for Lesson and End for the last notebook. The panel requires current observations.

## Input tiles on the README map

The menu grid now has a row of six controls and five character notebooks. Green tiles describe the verified control, blue tiles show the number of focus checks. These are measurements from existing tests, so adding the row leaves the overall progress denominator unchanged.

## Stand before a blocked approach

The corner check used to request the walk directly. It now follows the contact controller from both a standing start and seated activity 539. In the seated case the actor must stand with command 151 before starting 186. The test checks the saved center through both commands and waits for arrival before allowing the next topic.

## Reserve the first scheduled scene poll

An accepted scheduled action owns the first open poll, including when the player presses Circle, Right or both. Previously the room could consume the action as a contact or open its menu. The input test verifies the handoff and a fresh menu request after release. This is a controlled timing check on Windows.

## Restore both parts of a custom greeting

The introduction test now saves a custom question, reloads the dictionary and questions together, and checks the composed label and both strings. A second load starts with a previous question still in memory. It checks the later timestamp and verifies that withdrawing the question clears both tags and strings. These are local table round trips. They do not require an external peer.

## The completed profile after a farewell

The normal and extended endings keep the completed slot until a new System save. The replacement driver used to wait for a single filled row and failed after the title began restoring all seven. It now requires confirmation on the complete form, checks the diary against the player from the completed stay and compares the player, gender, birthday, blood group and phone after saving. The linked route covers a new Toro and a different companion, Robo. The first adoption still uses guided entry.

## Particles after a learned spelling

A two-kana query can now reuse a spelling learned from one kana even outside the groups with precomputed links. The start of a phrase, the join and the terminal all have to agree with the grammar table. A prediction that cannot open the phrase leaves the whole-word order unchanged. Registration can change its grammatical class. The tests cover learned and registered choices, two graded endings, a blocked join and a reload. Longer expressions and full candidate ranking remain separate.

## Conditional paths through the loaded scripts

The script index now verifies guard inputs, alternate incoming links and the read-only history helper in the mounted Inu procedures. Eight marks can reject topics when carried in a saved table. The restored tests check all six words and both helper returns in 24 contacts. The table check covers the mounted Windows scripts. It does not award either direction just because a branch exists.

## Two declines at the history wrap

The selector test reaches draw 599 through the existing first-day history driver. It checks all 412 remaining positions after the two available refusals, in both orders. These 824 independent trials must choose and accept a third topic. Choosing the old position again does not restore the excluded topic. This evidence is limited to this state with clear marks and the specified replies.

## Ten replies to the title question

Eight replies reach the comparison and write their note. The other two take an early return. The test checks the actual word and label in the note, cancellation in the editor and declining the offer. Editor output is provided directly. The early returns do not count as taking the other direction of the later comparison.

## A topic with no remaining positive words

Each of the 30 protected matches can receive a different opinion in an ordinary lesson. With one positive match left Toro uses it. After the last change a new conversation reaches the empty lookup and retries. The test uses the teaching handler and the original dictionary entries. It does not delete a starting word or write the rating field directly.

## Fallback words after the last preferred match

The preference tests change 12 opinions for Toro and three for Robo. Each checks the last preferred word, then draws every eligible fallback after the last change. The two primary groups still contain 17 and three words respectively. This is separate from the empty primary lookup for Toro topic 914.

## Checks for word ratings and title replies

The recorder accepts the rating and reply transcripts only from the corresponding resident and test program. It checks the count, order and contents of their lines and validates the stored fields again when reading a current run. Direction counts continue to come from execution traces. Earlier runs without the new observations get no extra results.

## Graded kana after a dictionary reload

The word connection test reports one accepted ending and one rejected ending for the same registered spelling. It exercises these two endings in the live dictionary and again after restoring history. The recorder requires both checks from this specific test. A transcript from before the reload check cannot establish coverage.

## Evidence for both returns in Toro topic 914

The starting word test records the decision and the return reached by each lesson visit. The reader checks both destinations in the original profile 32 mask before combining traces. It then verifies both outcomes again in the published procedure. The two other rating topics still have eligible words after the lesson series.

## How a lesson changes a conversation

Find lesson result in the ordinary topic conditions cycles through three measured word checks. The detail explains why changing a rating opens a second return for Toro. Two other lookups still have matching entries and retain their separate checks. Only the original execution masks determine the tile colors.

## Room menu controls after an incomplete run

The page can open without a recorded script run. If a menu check fails, the controls still link to that test and the other available menu results. Sections without measurements remain hidden.

## Inu backup calls

The map identifies unvisited calls in two Inu procedures when their layouts, visit records and history checks agree. The backup needs three refusals. The fresh local history reaches two. The notes do not grant coverage for an unseen call.

## Reopening a kana group

When a player reopens a group, resetting its cursor no longer overrides the sound for selecting it. The headless test checks the requested effect after committing a kana, cancelling the next selection, reopening the group and erasing the first kana.

## Discarding a word editor draft

Backing out of the list keeps the reading for editing. Cancelling the whole editor or reaching the timeout clears the draft and candidate list when the closing animation finishes. The test reopens the hundred-entry list and checks that the learned selection is still first.

## Held directions at a confirmation

The replacement and profile confirmation prompts inherit the direction ages from the title. Holding Right from the request and starting on the preparation frame cause different repeat times. The checks include Circle on the repeat and the adjacent update.

## Tied kana endings

The conversion check groups terminal rows by reading and preceding class. It distinguishes 247 ties across 20 keys from two groups with different scores. Four tied groups are checked with a learned spelling and three with a registered spelling, including a history reload.

## The first visible Continue choice

A fresh press on the first visible Continue choice now waits for the clock reply. It can start one transition or open the clock notice. A press held from boot still requires release. Direction changes take priority when they coincide with confirmation.

## Exact fit for repeated gifts

The placement test fills one spot with four copies of the same gift. It checks the handles, centers, original stored item and random draws, then verifies which item moves to storage when a fifth is selected. This covers the current Windows placement rules.

## Default dispatch checks in the code map

The inspector distinguishes the measured fallback slots from source branches without current results. The linked test verifies the next byte, frame and child dispatch for each of the three slots. Other tests can share the setup without adding visits to the count.

## Reading the source of a decision

The focused cell now names the rank, instruction and kind of evidence. A measured pair belongs to combined traces. The separate check and source note buttons skip it, while the lesson button visits all three word checks. The selection remains visible when navigating a narrow page.

## The skipped question in Toro topic 973

A script check traces the first visit flag, the helper that writes it and the greeting choices. The two recorded visits must skip the earlier question and reach the later return once each. The earlier success return remains unobserved.

## Reading a word after changing companions

A fresh Robo keeps three matching words after the lesson series. With the dictionary passed on by Toro, only one matches. A repeat lesson makes it eligible for a reading question. That question marks the word, but the next contact can use it again. The results are recorded separately from the fresh dictionary count.

## Gift wheel audio

The effects check runs 50 spins across five companions, two seats and five settings. It compares the submitted samples with the dry notes. There are 4,250 clicks and 50 results, including 860 muted voice starts. The test uses no output device.

## The final cue before a room becomes empty

The last live update may submit a sound. Once the resident leaves, the previous motion stops advancing. The room no longer submits its cached cue on every empty update. The test follows the live cue, 31 empty updates with music and the first sound of the restricted menu.

## Listening to settings through the silent player

The controller changes the sound effects and music sliders after returning home. The test inspects the submitted samples through the null output, including both mute levels, cancellation and the restart of the same home track.

## Evidence for options and room expiry

The reader checks the setting changes against the home track from the same outing. It also checks the separate expiry sequence for repeated actor cues, continuing music and the menu sound. All comparisons use the silent player.

## Single button results in each room menu

The same sixteen menu contexts expose 212 cursor positions, including submenu parents. The controller handles six separate single button presses per position. The reader checks 424 moves, 172 stationary results, 80 submenu entries, 264 returns to a parent, 160 cancellations and 172 dispatched commands against the eligible choices. Selecting a command does not prove its downstream action.

## The open menu behind the notebook

On a fresh draw, the popup clip did not supply the nested sprite references for the parent menu. The renderer now binds the open panel before applying each of the popup and closing clips. The menu matrix checks the visible panel and the close transition. Its button outcomes remain unchanged.

## Directional input at a removal prompt

The notebook hands the horizontal repeat samples from the closing action list to the new Yes or No prompt. The input check covers three timing and button combinations per resident, leaving the contact intact on No. It then verifies the existing deletion route.

## Visible selection at either end of the contact list

The six visible rows follow the selected index during long jumps. The paper timer keeps running underneath. The test exercises 99 names with distinct meeting times, including visitors in kana, and inspects the highlight through wrapping, deletion and changes of sort order.

## Birthday and blood type on a visitor card

The Windows notebook distinguishes a missing answer from a tagged numeric zero. A visitor who gives a month and day keeps those values without an invented year. A complete card keeps its year. The scripted guest and visitor checks cover the formatted answers, including a February 29 reply and the blood group choices.

## World direction on the title screen

The title model now takes the viewing direction from the third row of the view matrix. The reflection check compares Suzuki against the corresponding world direction at fixed dance poses. The matte control keeps the existing colors.

## Foreground foliage during travel

The scene replaces the lighting rig before drawing. The room now binds its shared queue after that replacement, keeping the final foliage layer above character shadows. The outing checks the four late submissions in scene 11 after the earlier layer is drawn.

## Home lighting across changes of decoration

The home test switches daylight, a moving child and the evening decoration at fixed camera positions. Twenty comparisons check the visible image and pending fragments, including a return to the initial daylight on each page.

## Shadow frames and destination signs

For each of three scene 11 variants the test keeps the actor and shadow owner for two frames. It compares queued fragments through sign drawing and relighting, checks the opposite page and verifies that late fragments remain for the final pass.

## Grass over a moving shadow

On the daytime Toro trip to scene 11 the check rebuilds the scene at the observed handoff. It compares the final grass with references on lit and shaded ground. It tests exposed ground and the covered pixels without assuming a fixed hash for the screen.

## Lamp range and destination spotlights

The point and spot setters at 8EBBC and 8ED30 use the reciprocal of the range or of its square. Windows applies the corresponding term to the light and uses the cone for spots. The tests compare the three scene 7 variants and the construction site with the beam muted, require unchanged depth and check a pair of distance terms at the counter. Pixel equivalence to the original hardware remains open.

## Direction and width of authored beams

The test obtains the axis from the scene transforms independently of the shader and uses the stored full angle to test half power. It covers the two television beams and four destination beams.

## Floor and prop lighting at the food stall

Five authored vertices in each scene 7 variant include both sides of the half intensity angle and a back facing control. The check compares illumination before material and texture application.

## From carousel dance to confirmation

The title model keeps the outgoing dance time when the player confirms a selection. Windows uses the joint interpolation from the room and keeps the existing face and voice timing. The input check tracks all five selections. At a fixed dance tick the screen test checks the pose on confirmation, eight successive changes and the first motion step after the blend.

## Two people with the same reading

Two keyboard lessons teach different people with the same reading, one in hiragana and one in katakana. The test follows repeat questions and checks the distinct name fields in a story involving both people.

## Reading and spelling during the invitation

A keyboard choice of katakana keeps its hiragana reading. The invitation must display the selected spelling. The test also follows the reply and the restoration of temporary word marks.

## An item removed before the next conversation

After twelve changed opinions, the test teaches one preferred item and checks its subtype in the reply. Removing that item leaves seventeen eligible starting words. The next reply uses the other subtype. The empty lookup remains unobserved.

## An inherited word during a partner conversation

After a reading correction, a partner topic can reserve the only matching word or select a different row. Both partner visits return before the next ordinary contact. The reader checks both draws and two successful uses in the following contacts. Neither visit demonstrates an ordinary lookup failure.

## An explanation on the Robo topic cell

The interactive cell for Robo rank 186 explains why temporary use of the last word during a visit cannot certify the missing direction in the next conversation. The note requires both partner observations in the run.

## Waking during a dream and after it ends

The controller applies the mood written by a scheduled activity before updating the room script. The script can still change it later on the same update. In two sessions from the same starting state each companion begins motion 315 on the same frame. A lesson during the dream uses mood 5 and action 150. A contact after release uses mood 4 and action 146. The test also checks the next morning.

## Cancellation in Word memo

The confirmation prompt now receives both horizontal repeat ages from the closing action list. Holding a direction and confirming on its repeat tick keeps the intended item selected. The regression checks the highlighted choice and the word itself after declining.

## Cancellation in the item list

The test holds Right through the transition and confirms on the first repeat. The choice moves to No and a fresh press declines. The original slot and its exchange flag must survive.

## Conversion at the last available position

The keyboard test appends a converted candidate to six and seven committed kana. It checks the accepted spelling, retained reading and learned candidate after the length warning. A separate refusal at full capacity and cancellation leave the prior text intact.

## Unavailable commands in a selectable submenu

Eight travel choices have no visible row. Four memory choices and eight save choices are unavailable while the parent row still works. The details now name the skipped column or hidden row. The same 212 selectable positions account for all recorded button checks.

## Keyboard navigation on the script map

Each grid has one tab stop. Shift and the horizontal arrows change the active companion. Moving focus to the procedure button no longer replaces a selected condition with one from the last companion in the grid. A keyboard check follows the source and separate test links at three widths and compares both the companion and the procedure number.

## A visible word after removing its neighbor

Moving six readings to another tab and deleting the last word used to leave the remaining choice above the top edge. The notebook now bounds the current and target scroll positions when it rebuilds a list. For all five companions the regression checks both highlighted text fields, cancellation and wraparound. It works on a copy of the full 437 lesson dictionary. The first ten paired images match. Both text fields are visible on the corrected eleventh frame and the entire image survives an edit cancellation.

## The outing deadline while a menu is open

On an automatic return the room keeps the pending timer until the player closes the active menu or text editor and the scene has faded back in. Toro retains control of the next input poll for the scripted return. The tests cover the roof and Robo's outing through Word memo. There must be a single home arrival.

## The return command in the outing menu

The trip tests follow the posted command through the menu closing, the return script and the first activity in the home room. They check which update posted the selection and which update consumed it. A retry or a stale outdoor location fails the test.

## The first input of an invitation

The music rotation scenario holds Right through an invitation that starts on the same update. The invitation keeps the input turn and the next room menu still needs a fresh edge. The earlier guard caught a loss of control at that point.

## The minute of a roof gift decision

A conversation can cross a minute boundary before the partner declines the previous topic. The gift test now samples the current minute once to check both waiting periods and restart the timer. Adjacent runs compare a steady clock and a minute change on the same itinerary.

## A missed deadline during delivery

A gift can be pending when the player is due home. The delivery path must finish and start a home activity. When the player cancels, an explicit return or the end of the System menu must not allow a second trip home.

## A guest leaving after a visit

The second actor can remain visible while the resident is speaking. The room holds the model across those switches and releases it on the scheduled return. The test observes the guest during a gift and checks both the visibility flag and the model lifetime after the visit. The midnight contact scenario follows the same ownership during the scheduled encounter.

## Two visits in one stay

The live letter regression keeps Toro in the same room between the fourth and thirteenth days. The scheduled handoff reads the same per-resident camera value that the trip helper uses. The test checks the two sequences of guest commands and speaker switches, four questions during the second visit and the resumed activity. The count of twenty letter routes still describes the initial letters only.

## Room input after closing Options

The input test carries opposing directions and both confirmation buttons through Options. It keeps a shoulder held during the return transition. A new press must be distinguished from buttons already held when room navigation resumes.

## Title clock confirmation

The host answers its clock request synchronously. A separate state test also delays a reply and checks duplicate callbacks, refusal and cues. A held key must not confirm a new choice when the notice closes.

## Options with silent music

The test cancels and then confirms mute. It reopens Options and repeats the pair when restoring playback. Music with a zero gain continues advancing. The checks read the next queued samples, player generation and loop position with a silent clock. No output device is opened.

## Words in four Inu calendar stories

Three lessons and later preference answers make the words available through normal vocabulary state. The test checks four calendar topics, eight paths through their replies and each later return. Each message must use the chosen spelling from the correct row. Earlier checks of the empty selection remain.

## Meeting another Robo

The resident receives a Robo card and a Usagi card in separate local trials. The conversation test checks the partner comparison at rank 23, the next instruction, the reply and the completed return. These checks cover local card processing. They do not measure transport between computers.

## A long second answer

At rank 832 the second answer starts with an eight-character object and continues for eleven more characters. The test compares the wrapped text and highlight using the loaded font and moves down before confirming. The response is a single choice.

## The notebook opening at dusk

An actor can start while the notebook obscures the room. Its start signal lasts for one update. The controller now records starts and completions while the transition is playing, without running the room script early. The test keeps Word memo open as the calendar crosses dusk, then checks the lamp, recentering and next activity. A separate test covers 35 updates during the switch itself.

## The wake question outlasting a dream

The room can stop waiting on a sleeping resident while the wake question stays open. It now records the change to regular sleep when the running animation finishes. The test holds confirmation across the transition, declines the request and verifies that regular sleep resumes without a wake posture. Ten cases cover the five companions and both night and wake commands.

## The return map after clearing search

The returns panel uses its own grid. The search refresh used to treat it as an empty tile group and permanently hide it. Tile counts now affect only sections that contain tiles. Search, open requirements and the procedure links preserve the selected return when the filter clears.

## Source checks for every outing position

The script index now checks all 133 outing slots for each companion, including empty slots, against the native tables. The five lists contain 478 populated positions and 187 empty ones. Two promptless offers per list lead to destinations 4 and 9 at rows 19 and 50. Exchanging these rows in a private copy of the loaded Robo list failed at row 19. The test also checks the initial place, order before shuffling, time masks, invitation flags and references used for names. These are checks on loaded data. Visits and playable branches have their own results.

## A held arrow at the archive overwrite question

Holding Right while opening an occupied slot used to reset the repeat counter. A fresh confirmation on the repeat could replace the archived diary. The prompt now receives the sampled direction counts from the list. At slot ten the repeat selects No before the simultaneous confirmation.

## The reply to a gift offer

The gift report keeps track of Left and Right during the ten opening updates. The choice cannot move until opening ends. The exchange test follows the same held direction through both prompts and checks the selected answer and actual gift state.

## Teaching when the stay expires

Usagi can leave between a menu request and its teaching callback. The empty room now releases this pending input on departure. The last-day regression opens the menu before the deadline, requests a lesson and checks that controls return without an actor.

## Declining the preview in Options

Robo now cancels an actual speed change, reopens Options and declines the first Apply. The test checks the selected row and preview before applying the same settings, reentering Options and returning to the room.

## A deferred invitation at midnight

An invitation can become due while Word Memo owns the room. When the menu closes on another day, the game now runs calendar registration before admitting that pending action. The test keeps the same room across the boundary and checks the new date before the invitation starts.

## Music during an outing invitation

The trip regression starts with the same one-tick pause on both sides of the invitation deadline. It opens the menu before the deadline, follows the trip and lets the invitation expire by advancing the test calendar by two minutes. This removes a dependence on the local launch time.

## Clock corrections during music changes

The wall clock now decides when to pick a song. Once picked, the prepared bank and the end of the outgoing audio control the handoff. A one-minute backward change in the test calendar used to leave a silence after the fade. The test corrects the clock once during loading and in a separate case during the fade while the sample clock continues normally.

## Manual trips and invitation prompts

The recorder once assigned rows 19 and 50 to the preceding places. These two manual entries lead to scenes 4 and 9 and have no invitation. The return and location checks now accept a valid manual choice for the right companion and reject two visits to one scene reported as different scenes. Invitations use their own pool. Rechecking 40 earlier travel results kept their measurements unchanged.

## Dawn through the home window

The lamp now adds indoor lights while the seasonal track still controls the window. In matched June room frames with Toro walking past the television, 03:20 and 04:50 used to be identical. The change between those times now covers 2,091 pixels in the window. The separate 05:20 control was byte-identical across builds. These Windows frames use an in-memory calendar and the ordinary actor and camera.

## The final character in a long reading

The reading editor now keeps the last cell in view while the field scrolls. A prefilled sixteen-character reading used to open with its final kana completely hidden. Fast typing could also clip a new kana. The checks compare the visible strokes, exercise the limit, erase one character and cancel from the editor and from a conversation.

## Changing the last rows of the gift list

The inventory regression marks seven stored gifts, including tied dates. Clearing an entry in the exchange tab must reveal its immediate successor at the same row with the corresponding icon and date. The test removes the remaining marks at both ends and checks the empty tab and the original date view.

## Cancel from the suffix keyboard

The local Kaeru card interview now exercises a mixed kana and Latin draft, the conversion list and cancellation. Cross with Left dismisses the candidates. A fresh confirmation then cancels the draft without entering the suffix or advancing twice.

## A reading that ends in the closing kana

A newly taught reading ending in ん leaves this three-word group one short. Removing that last character exposes a small ゃ before the long vowel mark. Adding ん back preserves the earlier eligibility bit on this script path. The test distinguishes the count used to enter the menu from eligibility to play a particular word.

## Usagi introduces a guest

The local introduction sets the existing visitor flag that skips a later draw. The regression keeps that flag and covers both gender answers at rank 71 and both sides of the 24 to 25 decision at rank 99. These are local contacts using the loaded vocabulary.

## A visitor repeats a short or long reply

The visitor checks render a short reply and an eight-kana reply for Robo, Usagi, Inu and Kaeru. They compare the glyphs and line breaks in the resident's report and at the next visit.

## The refrigerator before the next outing

Four companions could replace a running refrigerator action with the first outing gesture, skipping the close. A locked action now finishes before the prompt. An interruptible action sends one request and waits for the cleanup tail. Each test visits 14 places, starts both refrigerator actions in the returned room and checks the door command before the gesture and cancellation.

## Usagi across three calendar months

Giving Usagi a wearable before the monthly callback reaches the later question in three existing topics. Seven controlled visits cover 62, 89 and 52 commands respectively, including both recorded August choices. This adds 119 commands over the previous missing-word paths within these topics. Each month uses a separate calendar setting.

## A clothing question on the day before departure

On day 13 Toro can offer a clothing conversation separately from the song. With no suitable word, the shorter question remains available. A clothing lesson provides the word for the other two answers. The test visits all 108 commands in this procedure, including 84 beyond the earlier return.

## Robo at seven in the morning

The morning topics use the earlier work or school answers and a learned action. Fourteen weekday and 24 seasonal replies cover all 272 commands in the two procedures and both outcomes at ten conditionals. The previous report saw 150 of these commands. The test uses separate dates and checks the actual return after each answer.

## Two different occupations for Inu

A controlled previous-visit flag and two occupation lessons open the longer version of this story. Inu refers to the first word twice, then uses the second. Both answers reach the return. The new path covers 101 of the 104 commands and adds 76 commands beyond the earlier short path. Three belong only to that earlier return.

## A held direction at the birthday editor

The profile form now passes the existing repeat count into the birthday selection. A held Down plus a fresh confirmation could change 1980 to 1981. The test covers both vertical directions for 1 to 26 samples, then checks the accepted year in the month editor. A separate input trace checks simultaneous keyboard input, disconnect and reconnect using mapped buttons. It uses no physical controller.

## The selection shadow in Word Memo

Two offset sprites were red copies of the selection bar. Binding their frame-one color keys restores the darker edge. The test samples the stationary paper under both columns before and after the selection moves. All 72 channel checks now match the expected blend.

## Closing the action menu in Word Memo

Selecting Cancel used to remove the entire panel on the first frame. The opening clip owns the reference to the menu artwork, while the closing clip moves the panel. Keeping both tracks restores all ten positions. On the date tab the overlay starts with 12,496 visible pixels and moves off the right edge. The final page matches the selection before opening the menu.

## An evening question for Kaeru

A controlled lesson and four visits cover both answers to the question about a residence and both evening replies. The script selects the single matching word and uses its spelling. The probe reaches 168 of 171 commands in procedure 1320. Three commands in the early return remain covered separately.

## Preparing a question with Robo

Robo now has a check for each of the three preset questions. Fifteen returns include keeping the prepared question, replacing it, or backing out while choosing the recipient. The checks use the same local conversation owner and verify the resulting question record.

## Withdrawing a visiting card

After meeting two contacts with the same name, the player previews and withdraws a card twice. Both privacy choices leave the notebook, inventory, pending story and question records intact after the farewell. The test visits all five companions locally.

## A visit while the travel menu closes

The last frame of the travel menu can coincide with a visit becoming due on day 13. The game used to dispatch the travel request after the visit had taken over. The input gate now drops the delayed menu result. Circle answers the visit once, and the menu becomes available again on return.

## The last cell of a converted word

Selecting AB after six kana fills all eight cells. After seven kana the editor accepts A and keeps its length warning. The first accepted frame used to retain the preview scroll and clip the initial kana. The test checks the unchanged prefix and the final character in each case.

## Attributing late visits to the right companion

The verification tool now checks the answer counts for each companion on days 13, 14, 23 and 24. It also checks the position of the final menu restriction relative to the reunion and save. Substituting another companion’s answers or moving the restriction can invalidate an otherwise complete report.

## Following a visiting card in the map

After choosing a story, Tab goes directly to its test and source. Shift with Left or Right switches groups. Returning to a section hidden by a search clears the search and restores focus there. The selected story remains marked.

## What a controller check establishes

The report records the mapping and recovery checks. It does not record how many controllers were attached. The map now distinguishes these software results from a hands-on test with a physical controller.

## Starting a new profile text field

A repeated key from the previous screen could change a phone number as soon as the editor opened. The Windows input adapter now clears text repeat eligibility at the field boundary while preserving held buttons and pending taps. A new press can repeat normally in the same field. The controller part of this test uses simulated samples.

## The other farewell answer for Inu

An independent room opens on the same day 23 state as the full last-day test. It answers the second question differently and follows the motion and response to the common line. The two paths reach all 403 commands in procedure 1426. The alternate probe stops at that line, so the count of full scenes stays at six.

## A different reply to Kaeru before departure

A second room on day 23 chooses the other reply to the last question. The test checks the motion, the reply and the player name through the common line. Together the recorded paths reach 196 of 223 commands in procedure 1428. The alternate probe is separate from the complete ending.

## Starting another word chain in the same room

The test follows three local word chain sessions in a single restored room. Each exit must return control and start a new activity. No abandoned channel may be polled again. These checks cover local control and presentation, with no second Windows host.

## Cancel on the first frame of companion selection

Pressing Back just as the carousel became interactive used to leave the guide looping. The title now submits a pending guide before acting on the fade from that same update. A muted audio test checks both an immediate cancellation and one update later. Each fade contains 39,730 stereo frames and the title intro restarts on update 73.

## Toro’s lunch question after a lesson

After a food lesson, the test enters the noon selector and chooses the second opening reply. Submitting the learned spelling reuses row 163 on all three lines. The temporary row is released and the lesson count stays unchanged. Both replies return to the caller. The combined traces reach all 209 commands in procedure 1954.

## Inu’s question about blood type

Sixteen controlled conversations cover the four choices in the profile editor and both answers at each prompt. The test checks both words on the longer path and follows the return. The combined traces reach 196 of 201 commands in procedure 1182. The switch default is outside the profile editor’s four choices.

## A joke for Kaeru in the evening

Sixteen controlled visits combine two menu answers, four responses and two endings. The test checks the spelling chosen by the game and the return to the caller. These visits cover 134 commands in procedure 1324. Together with the early return in the existing runs they cover all 137.

## Robo’s reply about a letter

The opening question now has a check for each reply. In the alternate case the greeting shows the live names and the single response for that answer. Both keeping and declining the gift lead to the end of the sequence. Four additional commands bring the combined count for procedure 1258 to 222.

## A word chain after editing a reading

Two copies of the same lesson state follow an invitation. The first runs out of replies again. In the second, changing the reading of なか to あか makes it a match for the next turn. Toro uses the original spelling, and both conversations release their temporary state.

## Light after midnight

When an outing menu spans a change of date, the first update now advances the sky from the current local time. Kaeru crosses from December into January within the same lighting interval and keeps the existing lamp animation. Three Robo returns also check the morning and evening period boundaries. The test uses an in-memory calendar.

## Wrapping a full list of gifts

Moving from the last gift to the first used to leave the highlighted row off screen. Both directions now jump to the selected end in the same update. Checks cover a full receipt, the date tab and returning to the same selection. Ordinary scrolling and the immediate focus of exchange offers retain their existing timing.

## Answering a call during a walk

Robo could stop between two obstacles and never get close enough to talk. The active walk now continues until the stop permits an approach. A direct route inside the same obstacle can start immediately. Scene tests exercise both situations as well as a moving Usagi and reuse the collision geometry of the current destination.

## Calling Robo on an outing

On the walk from activity 993 into 1014, call Robo before the path clears. The room controller must handle the initial response, request the stop, complete the approach, play the conversation and start another activity in scene 19. The test drives normal room updates with a controlled random sequence.

## An accessible place to answer

In scene 8 a conversation area can be partly free while the point Robo needs to reach lies inside a closed rectangle. The Windows route selector now ignores that point when approaching from outside. It still accepts a direct route within the rectangle. An extra check follows the walk from activity 657 into 683, the attention line and arrival at the second target.

## Places and activities Usagi dislikes

On day 13, Usagi looks for a disliked place and a disliked solo activity. The checks decline each missing word in turn, then verify both answers when the words are available. Teaching an occupation replaces the starting occupation in the reply. All 99 commands in procedure 1194 now run across the controlled cases, up from 24.

## Today's diary after Memories

After switching from Toro to Robo, the occupied room can open both Memories and the current diary. The test reads Toro’s archived photo, closes that notebook, then opens Robo’s new page. The new page exists but has no photo or text on the first afternoon. The room still opens the inherited word memo afterwards. The recorder checks both commands and the two different views.

## Entering a phone number

The last character of a full phone number could sit outside the field on the first editable frame. The Windows editor now keeps the tail visible even during rapid input, and resets excess scrolling on deletion. The test compares the 128 by 16 pixel field with the actual font after entering 13 characters, deleting six, and reopening the full number. It also checks the length limit and the confirmed text.

## An outing at midnight

Close the travel menu on the last update of a day. Whether the player selects the trip or cancels it, the visit on day 13 takes priority. The input manager enters its action state in three updates. A single Circle on its first eligible poll must produce one confirmation on the next update. Four questions, the guest’s departure and the first Right in the room complete each check.

## Keyboard shortcuts on the map

Alt with an arrow key used to move the active square and cancel the shortcut. Detail controls now leave Alt and Meta combinations to the browser. The ordinary arrow keys still change the selection, and Shift with Left or Right still switches groups.

## Returning to a hidden test

Going back to a check hidden by Find or Open checks only now reveals the check and brings it into view. Closing the narrow inspector returns focus to the same tile. Checks at widths of 320, 390 and 1,360 pixels cover a text search and the open checks filter.

## Condition totals for the visible topics

The heading for With gaps used to count every condition in the game’s ordinary conversations. It now sums the visible actors. The live summary shows the same fraction on narrow screens. Topics without a branch show No conditions. The all-topics summary still distinguishes fully paired topics from conversations with no decisions.

## Toro’s alternate goodbye

The alternate case chooses the second response to questions three, four, six and eight. It follows the player name, the gesture and the two labels repeated in the goodbye. Together with the original ending checks it executes all 356 commands of procedure 1845. The extra case stops at the last repeated answer, before any departure write.

## Toro’s seasonal questions

Twelve controlled months exercise the morning and evening questions with both answers. June has a special morning line and uses the ordinary summer label at night. The two procedures now cover 111 and 86 commands respectively, with both outcomes at every local condition. These scenarios select the questions directly.

## A repeated word at school

A previous link decision changes how many words Inu can name. The school can come up after the first spoken word. For one choice there is then nothing left. The other choice must draw and speak a second word. The home offer checks reach nine additional commands in procedure 641, bringing its combined count to 104.

## A mixed reading in the editor

Selecting a spelling, registering the finished word and handing its reading to the lesson use different forms of the text. A keyboard test checks each step and looks up the word again from both prefixes after a history round trip. It retains the original character ranges and does not change the converter.

## How long ago a guest was mentioned

A guest’s saved lookup time was read as an ordinary number. The report could only use the recent greeting. The five companion scripts now read that value with its stored type and compute elapsed minutes at their respective time subtraction sites. Usagi now names the same guest with the correct phrase at 119 and 120 minutes. Each case returns to the notebook conversation.

## Robo’s story about a person and a title

The test teaches the same title before and after changing a negative trait answer to a positive one. The earlier room lacks a matching person. The later room can use the learned name and title. The case starts with a prior visit recorded, checks both missing-word returns, and verifies both final replies. The cases together execute all 145 commands of procedure 1407.

## Farewell service in each ending

Each of the five scripts contains one GAME75 site. Each companion now reports its service calls separately for the day before departure, departure, extension, resume, the later eve and the last day. The check matches the original addresses and expects zero, one, one, zero, zero and one call respectively before it combines alternate replies. An extra call, a missing scene or a call from another companion fails the check.

## Small screen layout for controls and saved data

The first actor spans a row only in the two dialogue grids that group the five companions. Controller, hold, storage, startup, adoption and menu tiles now use their own columns. The stray span used to reserve an empty column and push the right edge eight pixels into the margin on a narrow phone. The layout check covered 34 widths from 320 to 1,800 pixels.

## The first room frame after Options

While Options owns the display, the room no longer draws frames. When the home clock advances on that screen, its solar animation now follows the new time, including the closing transition. With Usagi and a pending invitation, a return at 18:09 and one at 18:10 used to reveal the same earlier sunlight. The regression checks the first visible frame on update four, distinct pixels at dusk and one invitation in each case. The daylight control matched both the first and the open frames.

## Long names in the card interview

With a four-character name and a long custom suffix, the text engine grouped eleven characters into one 175-pixel run. Inu’s confirmation has 144 pixels per line. A group that cannot fit on a line now breaks before the next glyph would clip. The four lines measure 143, 137, 143 and 138 pixels. An independent draw with and without the right clip lost 96 pixels before the fix and none afterwards. The disclosed card still exercises the shorter name.

## Which gift is highlighted

The full bag case marks two of 170 slots, declines a discard on the date tab and checks the rendered list. A held arrow followed by a tab change selects slot 168. Unmarking it exposes slot 169. Discarding that item must leave the declined gift and a duplicate in slot zero alone.

## A new name in the same row

Deleting contact 657 at index 96 leaves the cursor on the same row. The name and phone number must now belong to contact 602. The five companion checks compare the visible strokes and open the player and contact cards again in both directions.

## A second System request

The home menu now has a consecutive input check alongside the independent cell checks. Hold the button through Save and its success message, release it and reopen the same menu to request Save and Return to Title. This checks both requests through the input gate. It stops before the second write.

## Leaving a word chain

The two local players alternate confirmation and cancellation after the result. Each receives one score update. The winner alone receives the award. A held confirmation must not reopen an editor, a venue, a contact or another menu. Both rooms then resume activity and accept an explicit menu request.

## Returning from a replacement draft

The player edits a name, cancels and declines the full form. The settled form must match its earlier image. Holding Back through the nickname and carousel restores the original four characters and the existing profile. Moving to Continue while holding confirmation must wait for a fresh press.

## Music when continuing a stay

The loaded title starts its fade from the current sample. The test checks the final sample in memory at update 27, checks silence at 28, then checks one preload at 36 and playback at 71. It compares the new stereo queue at gain 105 and follows its loop. The separate cold start checks only the requests.

## Volume with no track playing

Stop the track while the music slider is selected, then raise its level from one to two. The cursor effect plays through the test sink. Music stays stopped while applying the setting, preloading the home track and opening the room. Update 36 starts a single queue at gain 70.

## Kaeru’s summer clothes

Kaeru’s July question initially reached 28 of 106 commands. The regression teaches two items, changes the answer to trait eight and checks which item the character mentions. Both replies and the missing-word path together cover all 106 commands in procedure 1276. The test selects the calendar row directly and does not measure its frequency.

## Sunlight after other full-screen panels

Word Memo and the other full-screen lists pause the scene draw. The same clock update used for Options now keeps their solar track current at home and on outings. The main menu still draws the scene underneath. The test checks the change at dusk, an afternoon pause lasting three hours, and a one-second change on a trip without a new minute or deadline.

## Declining to give a phone number

A cancelled number still has a string type. A packed visiting card previously left the empty reply in its storage form. The receiver now reconstructs the same live value as a saved question. The test packs the real answer, decodes it and checks the receiving inbox without filling in a phone number.

## Retaining the oldest pending question

A fallback glyph let malformed text evict an older question when the inbox was full. Card questions now use the same character check as the name editor, with separate validation for a highlighted name and its suffix. The test tries five invalid byte sequences, checks the entire inbox after each and accepts the next valid note.

## Inu’s penultimate-day visit

An occupation lesson supplies a liked word with a known positive trait. The normal selector picks row 76. Four replies check both word sources, the final lines and the success flag. These paths cover 151 of the 154 commands in procedure 1201, and the previous early exit supplies the other three. This test begins at the scheduled selection.

## Usagi’s two existing words

Usagi’s lesson at rank 169 takes two different words from the starting dictionary, reuses the temporary slot and adds each new preference to the corresponding existing rating. The test follows arms 7 and 10 and checks both records on return.

## Robo’s repeated trait question

With nineteen prior answers on the word, the three-way prompt expires after 5,400 updates. The same choices return without consuming another draw or marking the unanswered trait. The test then answers the prompt and follows the three reactions. The two trait selectors use native handlers, so this check grants no script-frame coverage to procedures 391 and 392.

## Dawn after resuming the game

The host normally draws around 30 times per second while scene lighting uses 60 ticks per second. New calendar seconds now position the light track even during play. Frames between samples keep advancing. In June, resuming from 03:20 at 04:50 matches the dawn control on both frame buffers. The comparison supplies calendar times to the renderer and does not change the system clock.

## Robo’s fireworks question

Robo uses the hour for the two pairs of fireworks conditions. At 20:59 the first check skips the second one. At 21:00 the later comparison sees the same hour. The script-index test checks both operands and the branch destinations. The map keeps the two unobserved directions open.

## Ordinary and restored Inu refusals

The conversation map now links to the separate test that starts with a restored flag. Sixteen controlled cases reach Inu’s backup. They do not increase the count of ordinary outcomes. The card still lists the missing source calls and explains which flags the selector can set.

## Six lighting comparisons on the title screen

The report requires a complete set of six title and room comparisons in addition to the environment map samples. Each comparison checks full-frame depth and requires matching RGB on more than 500 visible pixels. The poses use the fixed title lights and cover Toro and Suzuki. Older summaries stay readable as archived evidence.

## Finding unnamed motions by keyboard

The sound map separates motions that have no ASC name from named motions absent from the package. Only actions with matches are shown. Moving focus to the controls preserves the previous result so the next search can advance.

## Robo’s September conversation

The test follows the greeting with two people, including an eight-kana name that wraps across lines. It checks the replies at ages 41 and 59, plus the neighboring ages 40 and 60. The cases add 32 commands in procedure 1295, covering all 88. The measurements use the game’s text layout and dictionary.

## Eight choices in a scrolling question

Toro’s eight choices at 0x4A89 require more than eleven physical lines when wrapped. The test crosses the first and last choices, compares the focused text region and confirms each displayed answer. The comparison includes the final characters that distinguish similar choices.

## The third archived date

The guide covered 41 of the 221 solid date pixels in the final row. Moving its two backing layers down by five pixels leaves the legends in place. The regression compares identical dates for every companion, checks the archived picture and verifies that replacing the current resident leaves the stored entries intact.

## Usagi’s letter to Toro

The same diary caption occupies 224 and 250 pixels with the two tested names. Both fit the 266-pixel space. The regression checks the displayed sender, all expected strokes and the surrounding picture when changing the nickname.

## Gift catalogue captions

The widest opening title measures 183 pixels. The catalogue scan reaches 255 pixels with the test word inserted. The selected long description and two neighboring entries keep their title and description pixels inside the expected regions. Removing the last glyph changes the rendered description.

## Visibility on the way back inside

During the sampled return, the door frame briefly obscures most of each resident. At the middle position 176 pixels of Toro and 636 of Suzuki remain visible. At the last sample, 2,069 and 3,620 are visible. The test compares the room, character and combined frame while checking the live tracking camera and obstacle bounds.

## Grass in front of a moving resident

The farm regression advances Suzuki and the outing camera to update 156 of ASC 895. It separates covered grass from visible blades outside the shadow mask. The grass uses its original draw order. These comparisons describe the native output without claiming pixel equivalence to PSP.

## Reversing directions in Options

A quick tap followed by holding its opposite produced both directions at once. The later held direction now wins after a completed tap. Genuine simultaneous arrows still use the game’s tie rules. The regression uses mapped samples without a physical controller.

## The first press after switching back

After losing and regaining focus between two updates, Enter could look like a continuation of the previous gamepad confirmation. Windows now supplies the missing release and keeps the new press for the following update. Another focus loss clears it. The tests exercise the combined input and real menu handlers with controlled samples. A physical focus cycle remains separate.

## Inu’s day 23 conversation

Two additional lessons enable the longer path in procedure 1218. The comparison checks the three substitutions and all eleven messages. It covers 107 commands. Together with the no-match path, all 110 are reached. The regression supplies the completed visit at the selector.

## Kaeru’s food preference

Kaeru’s selector reaches row 1 in day group 1. The test compares two ratings of the same food. It checks the clarification and refusal with no qualifying food and the three substitutions after a positive rating. The cases reach all 92 commands of procedure 1206.

## Usagi’s first-day food question

Food and animal lessons open the longer path at row 7. The test verifies the three responses, both randomized endings and the words used. Together with the early return this reaches all 98 commands of procedure 1184.

## Suzuki’s second souvenir

The first trip opens the kana keyboard and conversion list. A second lookup reuses the saved word in the same game state. Both directions at 0x8510 now appear in the trip record. These paths add 22 commands to procedure 304, bringing the observed total to 111 of 161.

## Suzuki’s paired replies

Five rank-38 visits check the two named words, the counter shown for each subtype, the three choices and the two possible last lines. The third reply returns immediately. The measured command total is unchanged.

## Readings rejected in the word game

Toro receives a mixed reading. In one path the player defers the correction. In another the player corrects it to sixteen kana. The invitation test checks the warning, dictionary state and return in each path. The two paths add 38 commands and cover all 253 commands in procedure 2004.

## Inventory button guides

A third row covered the upper halves of the confirm and back hints. The backing stays behind the rows and the legends now draw just below the last status. The settled frame checks all 242 central pixels of the two icons, with the first and last row selected. The comparison also checks the third status against the unobstructed row.

## Typing on a visiting character’s phone keypad

The visitor keypad now accepts digits, hyphens and Backspace like the title keypad. Only the visible editor handles each command. A repeat visit corrects a typed draft, finishes with on-screen input and checks the reply after saving and reopening. The input test drives the room methods directly without opening a desktop window.

## Toro’s day 14 stay decision

The test follows the navigation prompt and seven answers before reading the stay limit. It varies completed lessons, elapsed days, contacts and diaries. The 26 controlled cases cover 137 of 140 commands in procedure 92. A departure requests the diary. A longer stay records the new limit, up to day 28. The test stops at that decision.

## Lunch without a new lesson

The second choice at each prompt skips the editor. Toro uses an existing word at first and a newly taught word in the next case. The regression checks the displayed word at the lunch message, its usage increment and the mood. The later goodbye has its own dictionary lookup.

## The longest playable reading

The memo editor accepts sixteen kana. The local word game accepts fifteen. The test follows the reading changes through the editor, compares the displayed lines to independent glyph masks and checks that the last speech clears. This uses a fixed panel location.

## Timeout during gift selection

The test lets the 5,400-update prompt expire with a place highlighted and follows the cancellation text, contact timer and retained gift. Expiry and explicit cancellation use the same return. The check ends locally before any contact with another player.

## Circle above the Friends menu

The introduction shows a Circle prompt while waiting for an identity request. The regression checks its artwork on alternating display pages, including the last half of the timeout, and verifies that the prompt disappears over the menu.

## Usagi’s last answer before midnight

The scheduled test moves to the second answer in questions five and twelve. Midnight passes while the last menu is open. The next date, nickname, cleanup motion and return into day 14 are checked. The combined route covers 364 of 367 commands in procedure 1488.

## Sound settings after adoption

A replacement inherits the three saved Options values. The test reads the settings at adoption and checks the returning song, the title and guide, the selection effect and the first Robo song with the silent PCM output. It does not claim that a real Windows mixer was exercised.

## Feedback for typing on a PC

Text committed from Windows now requests the same cues as a successful entry or a rejected character. Backspace uses the delete shortcut. One update combines distinct effects, including simultaneous controller actions, and then clears them. Checks cover an empty deletion, a four-character name, a rejected fifth character and repeated phone edits.

## Walking sounds at home

The regression follows the selector, actor commands and queued voices for twenty home walks. Each reaches the same destination. It checks 45 gesture requests and the following footfalls, including the absence of a gesture on the ordinary walk.

## The outing music fade

Two menu submissions overlap the outgoing music. The silent player checks their independent dry notes at gain 70 while the music fades from 105. The test samples each voice just before its expected end and again on that boundary, before the next request can use the slot.

## Page turns at the end of a stay

The room opens the final entry and turns back to the first day. The test compares six requests to reference samples while the song continues. The page sound follows the arrow by 35 updates. Two presses at a limit produce no voice. The run recorder now checks these observations.

## Inventory sound sequence

The recorder follows all 29 cues in the bag session. The regression covers moving and accepting together, marking and unmarking, declining disposal and reopening the action prompt. It checks simultaneous voice order and the menu gain without discarding the gift.

## Repeated arrows in Options

Keyboard and controller directions share a repeat timer. The test follows a second input joining an existing hold, the last volume changes down to zero and the quiet repeats at the limit. The confirmation prompt keeps its own repeat behavior. Stereo comparisons use the silent player.

## The last word and the Back button

Back used to erase an outcome already received by the room. When the last pass or acknowledgement has been sent, one poll can now settle that update. If the result is still pending, Back closes the match. The local pair checks both scores, a single promotion, the 90-update board and return to normal activity. The test also covers cancellation during the final send and disconnects. It does not simulate two physical machines.

## Two presents and a wallpaper

The test places gifts 98 and 47 with wallpaper 117. It compares visible RGB after the scene is rebuilt and after an in-memory restore. Removing each gift leaves the other objects intact, including the replacement wallpaper. Storing the wallpaper restores the initial room.

## Kuro at the door

On day 13, Kuro appeared behind the television for three updates. The actor now waits to draw until command 280 writes its entrance position. His script, sounds and camera still advance. The left corner stayed clear with both menu exits. The two hall images at the first response and 21 updates later matched the earlier render in all 130,560 pixels each.

## Back after a deferred arrow

A quick Right tap after focus returned could consume a later Escape. The input latch now retains each sample in order, including a neutral sample between taps. Two neutral updates clear the delay. The controller test checks separate and simultaneous inputs in Options and the diary, and two Right presses from different sources. The test uses mapped inputs without a focus change on the desktop.

## Evidence for effects and motion triggers

The open mixing check distinguishes stereo reference samples from aggregate playback and individual motion triggers. There is a keyboard path from the motion sound grid to the check and back to the same position. Neither a triggered motion nor a matched reference proves output on a physical device.

## Going back to a filtered tile

Back clears the filters when they would hide the previous selection. Filters that still match stay active. On a narrow display the restored tile also owns focus after the sheet closes. The check covers a search, a code tile and a test excluded by the open-check filter.

## Cancelling a trip during a walk

Robo could stop walking but keep reporting the moving posture after an outing request. No home activity accepted that posture. A direct replacement now clears it when stopping a walk. Controlled refusals and cancellations start during a real walk and reach a new activity for Robo, Usagi, Inu and Kaeru. Queued controls retain their own handoff.

## Every key on the name keyboard

The player and Toro share the same 11 groups. Button presses check all 165 selectable entries, all 12 empty positions and the disabled group key in each field. The recorder requires the shape and counts for each group separately. This covers one keyboard in two contexts.

## Inu’s day 13 word question

A lesson supplies the required activity trait. The test selects the date with the day visit already accounted for, checks both insertions, answers both ways and verifies the late return. Together with the prior empty case this covers 112 of 112 commands in procedure 1199.

## A different word in the same row

Kaeru keeps a procedure in the queue. The test deletes the first restaurant, teaches clothing in its old row and follows the question to a fresh restaurant in row 164. The rating and reply refer to that restaurant. Deletion uses the memo controller directly.

## Four answer buttons for Usagi

The four-answer menu at 0x27C7F inserts a place into the last two choices. The regression obtains choices through the conversation and checks rendered glyphs for the first and last selections with one and eight kana. Its reference uses a fixed panel location.

## The spoken word on a lost turn

The word continues after each of the two shorter effects ends. At each of five volume levels, compare the spoken word and both effects with the source references on independent null queues. The recorder requires all three origins and the expected 76,249 and 22,372 frame lengths.

## Four sounds during one turn

A replay uses the ticks of nine requests captured from a local Friends round. At the usual Windows update rate the preceding cue has reached sample 2,692 when the losing turn adds three more voices. The test checks the actual buffers and the order in which the voices end. Timing is controlled and device output is disabled.

## Toro’s noon question

The first interview provides the work and school answers. A controlled noon selection checks both follow-ups, response labels and returns. Its 90 distinct commands combine with the other paths to cover all 99 in this procedure. The turn skips earlier scheduling checks.

## Two responses to a learned name

Two lessons make a positive lookup possible in procedure 1211. The test selects the catalogue using key 200, checks both uses of the same word and plays each response through return. The day 13 visit itself is a separate test.

## A shortened job title

Inu learns an occupation before the day selector chooses row 62. The test checks its two-character abbreviation in the dialogue, both reactions and the return to the farewell. It reaches all 74 commands in procedure 1188.

## A place Kaeru dislikes

Three controlled evening conversations cover cancellation and both replies. The test verifies the displayed place and dictionary row after reloading the vocabulary. The copy stays in memory.

## Usagi’s favourite show

The test confirms the word before selecting a rating. Two positive ratings show the learned title and a separate starting activity. A negative rating leads to a declined lesson. The three paths use 56 distinct commands, with the first two day selections advanced without dialogue.

## Kaeru’s July activity

An existing July fixture supplies row 56. Both replies use an initial entry on the first pass and the new spelling from row 163 on the second. Four conversations return through the end of procedure 1274.

## Five morning greetings for Inu

The eleven daytime fixtures select the morning catalogue explicitly. November uses the existing 07:07 room. The assertions cover all five greetings and both replies, including all 145 commands of procedure 1362. They check the scripted text before rendering.

## Robo’s alternative to the bulletin

Two controlled invitations take the alternative to the news bulletin. The test checks the displayed word, motions and caller return after cleanup. The invitation suite covers all 158 commands in procedure 1415.

## Usagi’s August destination

The August selector runs against an existing room fixture. Both opening replies lead to refusal, a cancelled reservation or a new place. Four uses of the new word and the early and complete script returns are checked.

## Declining after the opening word

Toro can hear a direct refusal or explain the prompt before the player declines. Each route checks the closing text, return and absence of an editor or new dictionary row. This is the single-player invitation.

## Three places for one question

From a fresh roster the three filters in rank 527 require distinct kinds of place. Each successful lesson queues the next contact. The last request branches into refusal, cancellation or acceptance. Both final replies use the intended rows. The test controls choices and advances the queue directly.

## A fresh direction on the gamepad

A keyboard tap can finish between two controller samples. When the following sample brings a new opposite direction, Windows now keeps the fresh direction. Real simultaneous holds, face buttons and bumpers remain available. Synthetic samples check all four directions and menu cancellation. XInput does not report the physical order between polls.

## Space at the lesson limit

At eight pending kana the space key used to commit the whole reading without inserting a space. The Windows editor now reports the same limit as a ninth kana and keeps all conversion choices. After removing one kana the space key works again. Original hardware timing was not compared.

## A final reply arriving with Back

The peer can finish before the local next update. If local readiness has already drained, Back allows one final receive. If local output is pending, cancellation sends nothing. Tests cover a delivered reply, no reply, disconnection and pending output in both record formats, including a valid row zero. A reply still in transit can miss that receive.
