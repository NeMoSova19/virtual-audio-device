# VirtualAudioApp

Qt 6 Widgets приложение и будущий system tray. Здесь находятся только UI, presentation logic и клиент IPC. Realtime-аудиокод принадлежит `audio_engine`, а привилегированные операции — `service`.

Текущий интерфейс:

- показывает состояния `off/creating/active/stopping/faulted`;
- асинхронно отправляет `status`, `enable` и `disable`, не блокируя event loop Qt;
- отключает повторные действия на время команды и показывает transport/native HRESULT;
- корректно объясняет отсутствие ещё не установленной службы;
- запускается с `--smoke-test` для offscreen-проверки без IPC и системных изменений.
