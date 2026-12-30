# dokodemo-native

<!-- native-progress:start -->
[![Native map progress](https://raw.githubusercontent.com/Senya01/dokodemo-native/main/windows/docs/native-map-progress.svg?v=d56fb3b8bed3)](windows/docs/native-coverage.html)

**253/253 code links** across KSC opcodes, built-ins and GAME calls. **77/77 tracked features** have a native implementation. Byte-exact within the recorded scope **1/77**. **57/63 Windows requirements passed (90.5%).**

[Source 34109725ff](https://github.com/Senya01/dokodemo-native/commit/34109725ff4a411734c4663450f63333aa448f88) · [Release test log](windows/docs/native-run.json) · 340/340 tests passed with local inputs, no audio output and no windows.

The five companion scripts reached **457,316/528,619 instructions (86.5%)**. Tests exercised **21,663/31,146 outcomes (69.6%)** across two-way jumps and switch cases, including defaults. These totals combine separate runs. Some branches may be unreachable.

[Five companion scripts](windows/docs/PROGRESS.md#full-actor-script-index) contain **743 GAME calls** to **66 IDs**. The room dispatcher compares **32** IDs directly. Tests cover the Windows behavior of **66** of those IDs, including **34** outside those comparisons. Each ID counts once. A code link alone cannot prove every path works.

[![Native port tile map](https://raw.githubusercontent.com/Senya01/dokodemo-native/main/windows/docs/native-code-map.svg?v=d168ec034c23)](windows/docs/native-coverage.html)
<!-- native-progress:end -->

[Download the interactive map](https://raw.githubusercontent.com/Senya01/dokodemo-native/main/windows/docs/native-coverage.html) and open it locally to explore source files, test conditions and results. [How to verify the report](windows/docs/PROGRESS.md#acceptance-and-code-map).

An **in-progress native Windows source port of Doko Demo Issyo Portable** (Japanese v1.01, UCJS10002). Reconstructed C++ and a KSC interpreter run on Windows without a PSP CPU emulator. **The full game is not complete.** Windows is the application target. Ubuntu x86_64 headless component testing is described below; a Linux game application/window backend is not implemented. A matching PSP rebuild remains unverified.

## Standalone Windows game

The current Windows source lives in [windows/](windows/README.md). It includes the five Poképi, room conversations, language lessons, outings, notebooks, calendar changes, protected save and resume, end-of-stay events, and Windows peer meetings. The [coverage report](windows/docs/PROGRESS.md) distinguishes component and integration results from continuous playthrough coverage.

For a first build, start in [windows](windows/README.md#build) with your own Japanese v1.01 disc image. Set `relative_path` in `windows/source-iso.json` using the [example](windows/source-iso.example.json). From the repository root, generate the two C++ headers in a new directory. You can skip the full extraction and offline audio conversion.

```powershell
Set-Location windows
python -B tools/generate-user-headers.py --from-iso --output-dir private/generated-tables
```

Continue with the [Windows build](windows/README.md#build) and [local game data](windows/README.md#local-game-data) instructions to install the media and decoder.

The root CMake project builds an earlier recovery application. [SOURCE_SNAPSHOT.json](SOURCE_SNAPSHOT.json) records the two checkpoints separately.

## Earlier recovery application

The remaining build and data instructions apply to the earlier application in the repository root.

This checkpoint uses an earlier Windows approximation of the handheld lighting and color modulation.

<!-- source-status:start -->
Live owner/import preconfirmation for source-empty post-outing MEMO; existing one-use Windows menu-only policy, no populated MEMO or fullgame claim.
<!-- source-status:end -->

Finite selected GAME73 sound output exists. Broader SGX/SAS work currently reaches control-state effects and stops at an unknown Port field. Control-state writes are not DSP/audio completion. See [audio references and limits](docs/AUDIO_REFERENCE.md).

## Your game data

No ISO/CSO, PSP executable, PRX, artwork, fonts, models, original scripts, sound, saves or raw research dumps are distributed. Use your own copy. Keep local game data under ignored `assets/` or `private/`, or outside this checkout.

Two game-derived headers are intentionally external: `audio_catalog.h` and `recovered/ksc_dispatch_addresses.h`. Generate them locally:

```powershell
python tools/generate-user-headers.py --boot private/BOOT.BIN --audio-manifest private/audio-manifest.json --output-dir private/generated-tables
```

The output directory must be absent, relative to this checkout, and outside reparse/traversal paths. The tool stages both `audio_catalog.h` and `recovered/ksc_dispatch_addresses.h` before publishing the fresh directory; an existing directory, even empty, is refused. Without `--output-dir`, the legacy direct `src/` output remains available. Synthetic CLI/component tests cover serialization and bundle failures; they do not establish a new original-input decode.

The audio manifest comes from your own preparation with `tools/audio_prepare.py`. Full first-time asset/offline-PRX preparation still requires work; this source snapshot does not promise an end-to-end clean import of an arbitrary ISO. Prepared game inputs remain local.

## Build

Windows x64, Visual Studio 2022 C++ tools and its CMake/Ninja integration are required. Python3 supports local data tools. The optional codec backend uses a separately supplied FFmpeg7.1.1 Windows shared development package; vendor binaries are not bundled.

```powershell
scripts/build-functional.ps1 -OutputDirectory build/functional -PreparedCodecRoot <ffmpeg-root> -UserTablesDirectory private/generated-tables -Test
```

The user-table root contains `audio_catalog.h` and `recovered/ksc_dispatch_addresses.h`; alternatively generate them at the ignored default locations. Public `game-*` tests exercise authored synthetic data. Seventeen original-byte fixture groups/dependent headers are excluded from publication and explicitly omitted by the default actor runner. Their absence is not reported as original-script equivalence. A developer's own local fixture package may be enabled with `-PrivateSourceFixturesDirectory`; it is optional and is never distributed. See [development and publication](docs/DEVELOPMENT.md).

### Synthetic component tests without game data

From an x64 Visual Studio 2022 developer PowerShell with CMake and Ninja on PATH:

```powershell
cmake -S . -B build/synthetic -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DDOKODEMO_BUILD_WINDOWS_APP=OFF `
  -DDOKODEMO_CORE_TESTS=OFF `
  -DDOKODEMO_GAME_BOOT_TESTS=ON `
  -DDOKODEMO_FFMPEG_ROOT= `
  -DDOKODEMO_USER_TABLES_DIR= `
  -DDOKODEMO_PRIVATE_SOURCE_FIXTURES_DIR= `
  -DDOKODEMO_MODULE_CONTROLS_SOURCE= `
  -DDOKODEMO_BACKEND_CONTROLS_SOURCE=
cmake --build build/synthetic --parallel 2
ctest --test-dir build/synthetic -R '^game-.*-tests$' --output-on-failure
```

This Windows configuration builds the core and ten synthetic game tests without assets, generated headers, FFmpeg or private fixtures. `StartupProbe` is a separate library used by the application and explicit legacy consumers. `DOKODEMO_CORE_TESTS=ON` enables legacy startup tests requiring local original inputs; those tests are not data-free. The application build above still needs genuine user-generated tables. This Windows component result does not establish Linux application support, first-time ISO import or gameplay completion.


### Linux headless core (components only)

An unmodified public source snapshot has passed all seven available synthetic suites on Ubuntu x86_64 with GCC13.3.0, CMake3.31.10 and Ninja1.13.1. These are `game-boot-tests`, `game-graphics-tests`, `game-content-tests`, `game-scene-ui-tests`, `game-model-tests`, `game-text-tests` and `game-actor-tests`. The three Windows-specific suites are outside this Linux set.

With Linux CMake, Ninja and a C++17 compiler available in the command environment:

```sh
cmake -S . -B build/headless -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DDOKODEMO_BUILD_WINDOWS_APP=OFF \
  -DDOKODEMO_CORE_TESTS=OFF \
  -DDOKODEMO_GAME_BOOT_TESTS=ON \
  -DDOKODEMO_FFMPEG_ROOT= \
  -DDOKODEMO_USER_TABLES_DIR= \
  -DDOKODEMO_PRIVATE_SOURCE_FIXTURES_DIR= \
  -DDOKODEMO_MODULE_CONTROLS_SOURCE= \
  -DDOKODEMO_BACKEND_CONTROLS_SOURCE=
cmake --build build/headless --parallel 2
ctest --test-dir build/headless -R '^game-.*-tests$' --output-on-failure
```

No game assets, generated tables, FFmpeg or private fixtures are needed for this configuration. This verifies shared headless components, including software-renderer tests; it is not a Linux game application, Linux window/backend implementation, first-time ISO import or gameplay pass.


## Run the native game window

Use your own prepared native assets and extracted media directory (not an ISO filename). Example paths below are placeholders:

```powershell
.\build\functional\dokodemo-native.exe --game-window `
  --assets "C:\DokoData\native" `
  --startup-media-root "C:\DokoData\iso" `
  --prepared-main-data "C:\DokoData\prepared\BOOT.BIN" `
  --native-save-root ".\private\user-save" `
  --evidence ".\private\captures"
```

The runtime also needs your already-prepared original main DATA file (`BOOT.BIN`, ELF32 little-endian MIPS PRX for the supported game version). `--prepared-main-data` supplies it explicitly; the application otherwise checks `scripts/original/BOOT.BIN` under `--assets`. The native provider checks its identity, retains only owned input views and consumes selected data/relocations; it executes no MIPS instructions. Missing or mismatched input is reported as a load failure. This does not implement extraction or first-time ISO import. Build-time generated headers remain separate inputs.

This is normal startup: no `--visual-capture` or automatic fixture confirmations. Follow the title/profile prompts with arrows, X (Circle), Z (Cross), text and Enter. Text must round-trip through CP932; comprehensive IME/prediction support remains incomplete. F12 saves the actual window and native framebuffer plus local diagnostics. Esc cancels an active text entry; outside text entry it closes the window. The close button also uses normal joined shutdown. The presentation preserves 480:272 aspect, prefers integer scaling and letterboxes on resize. Omit `--game-window` for the diagnostic shell.

The developer's local capture launcher is different: `--visual-capture room --keep-scene-open` performs the existing bounded onboarding inputs for a screenshot observation. It is not normal play or a full-game pass, and the launcher/game data is not bundled. The normal window already stays open without that flag. Live calendar/time-dependent waiting is not accelerated by `--game-window`.

Verification is bounded: normal title confirmation and character selection have been observed; a complete ordinary profile-to-room session remains under verification. Capture fixtures and focused synthetic tests are separate evidence, not a full-game pass.

## History and license

[HISTORY.md](HISTORY.md) explains the source-only development history, preserved metadata and excluded inputs. New original project code is [MIT](LICENSE); existing notices in `LICENSES/` and external dependency licenses remain in force. Original game data/trademarks are not relicensed. Publication does not claim complete game, SDK, audio or third-party equivalence.
