# VirtualAudioApp

Qt 6 Widgets приложение и Windows system tray. Здесь находятся только UI, presentation logic и клиент IPC. Realtime-аудиокод принадлежит `audio_engine`, а привилегированные операции — `service`.

Текущий интерфейс:

- показывает состояния `off/creating/active/stopping/faulted`;
- асинхронно отправляет `status`, `enable` и `disable`, не блокируя event loop Qt;
- отключает повторные действия на время команды и показывает transport/native HRESULT;
- корректно объясняет отсутствие ещё не установленной службы;
- повторяет состояние и команды в tray menu, восстанавливает окно по клику и имеет явный `Выход`;
- скрывает закрытое окно только при доступном system tray, иначе завершает приложение штатно;
- запускается с `--smoke-test` для offscreen-проверки без IPC и системных изменений.

Дополнительные локальные проверки: `--tray-smoke-test` создаёт tray icon и меню с Windows QPA, а `--close-smoke-test` проверяет fallback закрытия без доступного tray.
