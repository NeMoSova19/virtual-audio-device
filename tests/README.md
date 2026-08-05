# Tests

- `unit/` — state machine устройства, валидация IPC v1, живой локальный named-pipe round-trip и чистые контракты AudioEngine без регистрации службы или создания PnP-устройства; позднее здесь появятся форматы сэмплов, ring buffer и WAV/RF64.
- `integration/` — взаимодействие приложения, службы и WASAPI. `ServiceIpcProbe` по умолчанию выполняет только безопасный `status`; PnP-команды требуют явного `--allow-pnp-change`. `WasapiLoopbackProbe` проверяет активные render endpoint, stereo 96 кГц Float32 и короткий shared-mode loopback с бесшумным render-потоком.
- `driver/` — smoke-тесты endpoint, PnP и длительные аудиопрогоны.
- `toolchain/` — минимальные проекты для проверки совместимости MSVC, SDK/WDK и Qt.

Тестовые аудиофайлы и дампы не хранятся в Git.
