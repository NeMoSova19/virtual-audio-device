# Tests

- `unit/` — state machine устройства, валидация IPC v1, живой локальный named-pipe round-trip и чистые контракты AudioEngine без регистрации службы или создания PnP-устройства; позднее здесь появятся форматы сэмплов, ring buffer и WAV/RF64.
- `integration/` — взаимодействие приложения, службы и WASAPI. `ServiceIpcProbe` по умолчанию выполняет только безопасный `status`; PnP-команды требуют явного `--allow-pnp-change`. `WasapiLoopbackProbe` проверяет активные render endpoint, stereo 96 кГц Float32 и короткий shared-mode loopback с бесшумным render-потоком.
- `driver/` — smoke-тесты endpoint, PnP и длительные аудиопрогоны.
- `toolchain/` — минимальные проекты для проверки совместимости MSVC, SDK/WDK и Qt.

Тестовые аудиофайлы и дампы не хранятся в Git.

## Running tests

Run `./scripts/build-user-mode.ps1 -Target Tests -RunTests` for FFT, ring-buffer
and WAV writer checks, device lifecycle, IPC protocol and local named-pipe
round-trip checks, plus validation of the IPC probe's mutation guard. Build
with `-Target UserMode -RunTests` for the additional offscreen Qt smokes.
Use both `-Configuration Debug` and `-Configuration Release`. Close the running
GUI through its tray menu before running the GUI smoke on the same Windows session.

Hosted CI runs these user-mode checks. Real playback capture requires a Windows
render endpoint and an interactive audio session. The SCM round-trip requires
an installed service. WaveRT/PnP testing requires a trusted signed package and
a dedicated Windows test machine. Use locally generated audio or silence and
keep recordings outside the repository.
