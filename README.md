# Nitro Sound Studio

A cross-platform desktop app and command-line tool for exploring, playing and exporting Nintendo DS sound archives (`.sdat`, the Nitro Composer / NITRO-System format used by most DS and DSi games).

WAV exports use a loop count (1, 2, 3, 4 or 8 passes; default 2), keeping the intro once. Detected loops are embedded as standard WAV `smpl` loop points. Finite sequences play to their ending. The CLI accepts `--loops <count>` (1–100); `--max-seconds` remains available as a duration cap. A one-hour safety cap applies by default.

- Browse an SDAT's sequences (SSEQ), sound effects (SSAR), banks (SBNK), wave archives (SWAR) and streams (STRM)
- Play sequences and streams in real time, with loops, through a built-in software synthesizer
- Watch a live piano roll and waveform while a song plays
- Render to WAV, and export to MIDI (with loop markers) and SoundFont 2
- Show real song titles from optional [song-names files](docs/SONG_NAMES.md)

Nitro Sound Studio ships no game data. You supply `.sdat` files you have extracted from games you own.

## Verifying a download

Packages built by GitHub Actions carry a signed [build attestation](https://docs.github.com/en/actions/concepts/security/artifact-attestations). With the [GitHub CLI](https://cli.github.com), check that a downloaded zip was built by this repository's packaging workflow and has not changed since:

```sh
gh attestation verify <downloaded.zip> --repo Bloomy52/Nitro-Sound-Studio \
  --signer-workflow Bloomy52/Nitro-Sound-Studio/.github/workflows/package.yml
```

> [!WARNING]
> macOS builds are not notarized by Apple, so macOS will block the app the first time. Try to open it, then go to System Settings > Privacy & Security, scroll down and click "Open Anyway".

## Command-line tool

```text
ntrsnd-studio inspect       <file.sdat> --json
ntrsnd-studio play          <file.sdat> <INFO index> [--stream] [--effect <SSAR entry>] [--seconds <s>] [--repeat]
ntrsnd-studio render        <file.sdat> <INFO index> <new.wav> [--effect <SSAR entry>] [--rate <Hz>] [--loops <count>] [--max-seconds <s>]
ntrsnd-studio render-stream <file.sdat> <STRM INFO index> <new.wav>
ntrsnd-studio export-midi   <file.sdat> <INFO index> <new.mid> [--effect <SSAR entry>] [--max-ticks <ticks>] [--no-loop-markers]
ntrsnd-studio export-sf2    <file.sdat> <SBNK INFO index> <new.sf2>
ntrsnd-studio roll          <file.sdat> <INFO index> [--effect <SSAR entry>]
```

MIDI exports mark the loop with CC 116 (loop start) and CC 117 (loop end) by default, a convention many MIDI players and tools understand.

## Building

Requirements:

| Tool | Needed for | Notes |
| --- | --- | --- |
| C++17 compiler | everything | Apple Clang (Xcode command line tools), GCC or Clang on Linux, MSVC 2022+ on Windows |
| CMake 3.20+ | everything | |
| Python 3.8+ | tests | The test suites drive the CLI and the window fixture |
| Qt 6.5+ (Core, Gui, Widgets, Qml, Quick, Test) | the window | Optional: without it only the `ntrsnd-studio` CLI is built |
| ccache | faster rebuilds | Optional, picked up automatically |
| Ninja | faster builds | Optional, used by `scripts/build.sh` when installed |

On macOS: `brew install cmake qt ccache ninja`.

### macOS and Linux

```sh
scripts/build.sh            # Debug build into build/dev
scripts/build.sh test       # build, then run all tests
scripts/build.sh run        # build, then open Nitro Sound Studio.app (macOS)
scripts/build.sh release    # optimized build into build/release
scripts/build.sh package    # release build, then fill out/ with the app and CLI (macOS)
scripts/build.sh clean      # delete the build folder (add `release` for the release one)
```

The script configures on first use, builds on every CPU core, and prints the ccache hit rate when it finishes.

Without the script:

```sh
cmake -S . -B build/dev -DCMAKE_BUILD_TYPE=Debug     # add -G Ninja if installed
cmake --build build/dev -j
ctest --test-dir build/dev --output-on-failure
```

To package on macOS:

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --target package-gui
```

This fills `out/` with an ad-hoc-signed `Nitro Sound Studio.app` (Qt bundled inside) and `cli/ntrsnd-studio`. Packaging exists only for macOS and Windows; on Linux, build and run from the build folder.

If CMake cannot find Qt, point it at the install: `-DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/macos`. Pass `-DDS_STUDIO_GUI=OFF` to build only the CLI.

### Windows (MSVC)

The `windows` preset in `CMakePresets.json` uses the Visual Studio 18 2026 generator (x64) and expects Qt at `C:/Qt/6.12.0/msvc2022_64`. If your Visual Studio or Qt differs, edit `generator` / `CMAKE_PREFIX_PATH` in the preset, or pass `-DCMAKE_PREFIX_PATH=<your Qt>` on the configure line.

```powershell
cmake --preset windows                      # configure into build/windows
cmake --build --preset windows              # compile (Release)
ctest --preset windows                      # optional: run the tests
cmake --build --preset windows-package      # package into out/
```

CTest sets Qt's DLL path automatically for the GUI tests; no manual `PATH` change or packaging step is needed.

Day to day, `cmake --build --preset windows-package` on its own is enough: it builds everything it packages. Run the configure step only on a fresh checkout or after changing a `CMakeLists.txt` or the preset, and the plain build step only when you also want the test executables (for `ctest`).

The package step runs `cmake --install` (clearing only what it owns in `out/` first), so the result is a self-contained folder that runs without Qt or the Visual C++ Redistributable installed:

```
out/Nitro Sound Studio.exe   small launcher: the one program to open
out/runtime/                 the window, its Qt DLLs, plugins and QML modules
out/cli/                     ntrsnd-studio.exe, the command-line tools
```

Run `out/Nitro Sound Studio.exe`, not anything inside `runtime/`. The install fails if a packaged binary is missing a Qt DLL it needs (this check uses `dumpbin`, available from a Developer PowerShell).

For a plain developer build without packaging, use `cmake --build --preset windows` and run `build/windows/src/gui/Release/Nitro Sound Studio.exe`; it needs Qt's `bin` folder on `PATH`.

### Outputs

| Output | Location |
| --- | --- |
| CLI | `build/<dir>/ntrsnd-studio` |
| Window | `build/<dir>/src/gui/Nitro Sound Studio.app` (macOS) |
| Packaged app and CLI | `out/` (`package-gui` target) |

### Build options and tips

- **ccache** is used automatically when it is on your `PATH`; opt out with `-DDS_STUDIO_CCACHE=OFF`.
- **Ninja** schedules incremental builds faster than Makefiles. An existing build folder keeps its generator, so run `scripts/build.sh clean` once after installing it.
- **Build only what you need:** `cmake --build build/dev --target ds-studio` builds just the CLI; `-DDS_STUDIO_GUI=OFF` skips Qt entirely.
- **Sanitizers:** `-DDS_STUDIO_SANITIZERS=ON` (Clang or GCC) enables ASan and UBSan; use a separate folder such as `build/asan`.

## Testing

CTest runs native tests and Python suites against synthetic archives generated by the tests, so no game audio is needed or committed. To also check a real archive, see [tests/fixtures/README.md](tests/fixtures/README.md).

## Using the window

- Open an `.sdat` and pick a sequence, effect or stream from the library to play it.
- **Drums:** percussion is drawn on the piano keys by default. The "Drums" chip above the piano roll (shown for songs with percussion) moves it to a separate drums box at the right edge; the choice is remembered between launches.
- **Song names:** Nitro Sound Studio matches the opened archive against the bundled [song-names files](song-names/) and shows real titles when it finds one. See [docs/SONG_NAMES.md](docs/SONG_NAMES.md) to add a game.

## Contributing

Issues and pull requests are welcome. Please keep game data (ROMs, `.sdat` files, rendered audio) out of issues and pull requests; describe the game and the entry index instead.

## License

Nitro Sound Studio is licensed under the GNU General Public License v3.0; see [LICENSE](LICENSE). Bundled and adapted third-party code keeps its own license; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Acknowledgements

Nitro Sound Studio builds on the work of the DS audio community, in particular [sdatxtract](https://github.com/oreo639/sdatxtract), [miniaudio](https://miniaud.io), and the format research behind [VGMTrans](https://github.com/vgmtrans/vgmtrans), [SSEQPlayer](https://github.com/kode54/SSEQPlayer), [NCSF](https://github.com/CyberBotX/NCSF), [loveemu's sseq2mid](https://github.com/loveemu/loveemu-lab/tree/master/nds/sseq2mid), [Nitro Studio 2](https://github.com/Gota7/NitroStudio2) and [ndspy](https://github.com/RoadrunnerWMC/ndspy).

Nitro Sound Studio is an independent project. It is not affiliated with, endorsed by, or sponsored by Nintendo. "Nintendo DS" is a trademark of Nintendo.
