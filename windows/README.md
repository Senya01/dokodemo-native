# Windows game

This source tree builds the standalone native Windows game, `dokodemo-game.exe`. The [progress report](docs/PROGRESS.md) covers all five Poképi, save and resume, outings, conversations, and Windows peer meetings. The root CMake project builds the earlier recovery application.

The room KSC component tests use the local-table projection generated from your own media. Regenerate older prepared packages to add the new projection.

## Controls

Use the arrow keys to move. In the room, press **Enter** to talk or **Right**
to open the menu. Use **Esc** to go back when the current screen allows it.

| Windows keyboard | Xbox controller | Game button |
| --- | --- | --- |
| Arrows | D-pad | Direction buttons |
| Enter or keypad Enter | B | Circle |
| Esc | A | Cross |
| T | Y | Triangle |
| Tab | X | Square |
| L / R | Left / right bumper | L / R |
| F2 | Back / View | Select |
| Space | Start / Menu | Start |

A button's effect depends on the active screen. When entering a nickname,
you can also type supported characters or use Backspace. On the profile and
visitor phone keypads, you can type digits and hyphens and use Backspace.
If you switch away from the game, release held keys and press them again
after returning.

## Room camera

After a previous resident has left a letter, press **R** or the right shoulder
button during free play at home or on an outing to follow your companion.
Press it again for the wide view. A conversation returns to the wide view.
The button has no effect in the first stay or while a menu is active.

## Build

Install Visual Studio 2022 with Desktop development with C++, a Windows SDK, CMake 3.21 or newer, and Python 3.10 or newer. Run these commands from this directory.

Copy `source-iso.example.json` to `source-iso.json` and set `relative_path` to your own Japanese v1.01 ISO inside this directory. Generate the two build headers directly from that image. No audio decoding or disc extraction is needed for this step.

```powershell
python -B tools/generate-user-headers.py --from-iso --output-dir private/generated-tables
```

The output directory must be new. If you have the two headers already, point CMake at their containing directory instead. To reuse an existing BOOT and audio manifest, replace `--from-iso` with `--boot private/BOOT.BIN --audio-manifest private/audio-manifest.json`.

```powershell
$tables = (Resolve-Path private/generated-tables).Path
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DDOKODEMO_USER_TABLES_DIR=$tables"
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The default CTest suite covers synthetic components, controller mapping and the null audio queue. CTest sets `DOKODEMO_TEST_AUDIO=null` for each test. You can also run `python -B tools/test_build_headers.py` to check the header generator without a disc or decoder.

## Local game data

Run the following commands after the Release build. The media packer verifies the size and SHA-256 of the same ISO before preparing the local game directory. The decoder is a separate runtime dependency.

```powershell
python -B tools/package_game_media.py --output build/game
python -B tools/package_native_decoder.py --output build/game
./build/game/dokodemo-game.exe
```

The decoder installer also accepts `--wheel <path-to-pinned-wheel>` for offline preparation. Game data, generated headers, decoder binaries and save files belong in local directories ignored by Git.

## Optional local-media tests

Prepare a clean copy of the game media with no player saves. Point CMake at the prepared package and run the tests without opening a game window. The [full verification procedure](docs/PROGRESS.md#record-a-fresh-release) also needs the four local slot inputs and the isolated motion fixture.

```powershell
$env:DOKODEMO_TEST_AUDIO = 'null'
$media = (Resolve-Path build/game).Path
cmake -S . -B build "-DDOKODEMO_GAME_TEST_MEDIA_DIR=$media"
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The conversation roster test covers all 3,118 entries under controlled inputs. The room tests draw to memory. Keep save files and any local test fixtures in ignored directories.

To check the published map against the repository and recorded run without launching any game binaries, use `python -B tools/render_native_coverage.py --published --check`. The [interactive map](docs/native-coverage.html) links feature tiles to checks, commands and implementation files.

To check the Windows peer transport on loopback, run the following command with a fresh output directory and `DOKODEMO_TEST_AUDIO=null` already set.

```powershell
python -B tools/test_room_meetings.py channel build/Release/room-meeting-channel-tests.exe build/peer-test
```
