# VirtualAudioApp

Qt 6 Widgets приложение и Windows system tray. Здесь находятся UI и presentation logic; WASAPI/WAV код принадлежит `audio_engine`, а замороженные привилегированные операции виртуального устройства — `service`.

Текущий физический loopback-интерфейс:

- автоматически и асинхронно перечисляет активные render endpoint, сохраняя ручной выбор;
- записывает выбранный endpoint через WASAPI loopback до явной остановки;
- ставит запись на паузу и продолжает её без накопления capture backlog;
- управляет предыдущим треком, воспроизведением/паузой и следующим треком через media keys Windows;
- показывает 96-полосный живой FFT-спектр выбранного endpoint с адаптивным визуальным диапазоном;
- показывает фактический sample rate, channel count, sample format, frames и data bytes;
- блокирует повторные действия во время записи и показывает native HRESULT;
- запускает запись из tray menu, восстанавливает окно по клику и имеет явный `Выход`;
- скрывает закрытое окно только при доступном system tray, иначе завершает приложение штатно;
- запускается с `--smoke-test` для offscreen-проверки без IPC и системных изменений.

Старые состояния `off/creating/active/stopping/faulted` и IPC-команды сохранены в исходниках, но ветка `physical_loopback_mode` их не вызывает.

Дополнительные локальные проверки: `--tray-smoke-test` создаёт tray icon и меню с Windows QPA, а `--close-smoke-test` проверяет fallback закрытия без доступного tray.
