# Virtual Audio Device

Virtual Audio Device is a Windows 11 x64 desktop application for recording audio
from an existing playback device through WASAPI loopback. The Qt interface shows
a live spectrum and writes an uncompressed WAV when you explicitly start recording.

## What works today

- Record the Windows default playback device or select a specific output.
- Start, pause, resume, and stop recording. Paused audio is omitted from the WAV.
- Save the endpoint's native PCM or floating-point mix format in a new WAV file.
- View a 96-band FFT spectrum with automatic display scaling.
- Send Windows previous-track, play/pause, and next-track commands.

The GUI and AudioEngine run in user mode. The **experimental** Windows service
implements local IPC and virtual device lifecycle management. The **frozen**
WaveRT prototype remains in the source tree while Microsoft driver signing and
validation are pending. Its virtual headphones are unavailable in the active GUI.
Routing audio to a second output is **planned**.

## Build on Windows

Install [Visual Studio 2026 or Build Tools](https://visualstudio.microsoft.com/downloads/)
with **Desktop development with C++** (x64 MSVC v145), and the
[Windows SDK](https://developer.microsoft.com/windows/downloads/windows-sdk/).
Install the [Qt Base desktop kit](https://www.qt.io/development/download-open-source)
for MSVC x64, including its debug libraries for Debug builds. Qt 6.10.3
`msvc2022_64` is the reference kit. For availability of maintained Qt branches
and known issues, see [Qt release support](https://doc.qt.io/qt-6/qt-releases.html)
and [Qt security advisories](https://wiki.qt.io/List_of_known_vulnerabilities_in_Qt_products).
Qt 6.10 has passed the end of standard support. Prefer a supported,
security-patched Qt kit when distributing builds.

From the clone root in PowerShell, set the path to your Qt kit and run:

```powershell
$env:VADQtRoot = 'C:\Qt\6.10.3\msvc2022_64'
.\scripts\build-user-mode.ps1 -Target UserMode -Configuration Release -RunTests
.\scripts\run-app.ps1 -Configuration Release
```

The script discovers MSBuild via `vswhere`. It defaults to SDK `10.0.28000.0`.
Use `-WindowsSdkVersion 10.0.26100.0` for the SDK used by CI. The script also
supports `-Configuration Debug` and individual targets `App`, `Engine`,
`Service`, and `Tests`. The latter three can be built with MSVC and the SDK
alone. Outputs go to `out/<configuration>/x64/`. The user-mode targets require
no WDK, installed service, or administrator access.

The full solution and `scripts/build-driver.ps1` are for WDK development.
See the [driver notes](driver/README.md) for kit and signing requirements.

## Run and test

Play something through the selected output, then click **Начать запись** and
choose a new WAV filename. The interface is currently in Russian. Recording is
limited to the size supported by RIFF/WAV, just under 4 GiB. If the Windows default
changes during recording, the current WAV session remains on its original device.

`-RunTests` runs the AudioEngine and lifecycle tests, a local named-pipe test,
and the IPC probe's mutation guard. The `UserMode` target also runs offscreen
Qt smoke tests. For real-device loopback, service integration, and signed-driver
validation, see the [test guide](tests/README.md). GitHub Actions uses hosted
Windows runners for user-mode builds and tests.

## Project resources

- [Architecture](docs/ARCHITECTURE.md) and [roadmap](docs/ROADMAP.md)
- [Changelog](CHANGELOG.md) and [historical reports](docs/reports/)
- [Contributing](CONTRIBUTING.md) and [security reporting](SECURITY.md)
- [Archived Russian documentation](README.ru.md)

The original code is under [Apache License 2.0](LICENSE). The vendored Microsoft
driver and package sources retain [MS-PL](third_party/windows-driver-samples/LICENSE).
See [third-party notices](THIRD_PARTY_NOTICES.md) for component boundaries and Qt terms.
