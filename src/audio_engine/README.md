# AudioEngine

User-mode библиотека WASAPI: loopback capture, очереди пакетов, форматирование, запись, passthrough, ресемплинг и метрики реального времени.

Горячий аудиопуть должен использовать заранее выделенную память и не выполнять блокирующие операции.

Текущий M3/M4-инкремент предоставляет `run_default_loopback_baseline`, `enumerate_active_render_endpoints` и `record_loopback_to_wav`:

- COM/WASAPI типы скрыты внутри библиотеки; наружу возвращаются endpoint, format, engine period и packet metrics;
- активные render endpoint и default `eConsole` определяются через `IMMDeviceEnumerator`;
- `IAudioClient3` запрашивает допустимые и текущую периодичности, а render stream использует уже текущий period;
- loopback capture работает event-driven и учитывает silence, startup/runtime discontinuity и timestamp errors;
- диагностический render client отправляет только silence, чтобы прогон не требовал воспроизводить слышимый тестовый сигнал.
- source выбирается по MMDevice ID либо берётся текущий default `eConsole`;
- WAV writer сохраняет нативный PCM/Float mix format, включая `WAVEFORMATEXTENSIBLE`, записывает silent frames нулями и корректно обновляет RIFF/data sizes;
- `CREATE_NEW` исключает случайную перезапись существующей записи.

Это пока конечный вызов длительностью до 60 секунд, а не постоянная realtime-сессия: bounded queue, остановка через cancellation token и passthrough остаются следующими шагами.
