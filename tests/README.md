# Tests

- `unit/` — state machine устройства, валидация IPC v1 и живой локальный named-pipe round-trip без регистрации службы или создания PnP-устройства; позднее здесь появятся форматы сэмплов, ring buffer и WAV/RF64.
- `integration/` — взаимодействие приложения, службы и WASAPI.
- `driver/` — smoke-тесты endpoint, PnP и длительные аудиопрогоны.
- `toolchain/` — минимальные проекты для проверки совместимости MSVC, SDK/WDK и Qt.

Тестовые аудиофайлы и дампы не хранятся в Git.
