# AudioEngine

User-mode библиотека WASAPI: loopback capture, очереди пакетов, форматирование, запись, passthrough, ресемплинг и метрики реального времени.

Горячий аудиопуть должен использовать заранее выделенную память и не выполнять блокирующие операции.

Текущий M3-инкремент предоставляет `vad::audio::run_default_loopback_baseline`:

- COM/WASAPI типы скрыты внутри библиотеки; наружу возвращаются endpoint, format, engine period и packet metrics;
- активные render endpoint и default `eConsole` определяются через `IMMDeviceEnumerator`;
- `IAudioClient3` запрашивает допустимые и текущую периодичности, а render stream использует уже текущий period;
- loopback capture работает event-driven и учитывает silence, startup/runtime discontinuity и timestamp errors;
- диагностический render client отправляет только silence, чтобы прогон не требовал воспроизводить слышимый тестовый сигнал.

Это пока конечный диагностический вызов, а не realtime-сессия приложения: callback/очереди, выбор endpoint ID, остановка через cancellation token, запись и passthrough остаются следующими шагами.
