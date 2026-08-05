# AudioEngine и IAudioClient3

## Метаданные

| Поле | Значение |
|---|---|
| Дата | 2026-08-05, Europe/Moscow |
| Целевая система | Windows 11 25H2, build 26200, x64 |
| Commit | данный коммит (`audio: add reusable IAudioClient3 engine`) |
| Milestone | M3 — WASAPI loopback и диагностика |
| Результат | PASS для библиотеки, unit-тестов и реального IAudioClient3 loopback |

## Реализация

- Добавлен статический MSVC-проект `VirtualAudioEngine`.
- Публичный `vad::audio` API не раскрывает COM-интерфейсы и возвращает структуры endpoint, format, format support, engine period и loopback metrics.
- Библиотека перечисляет активные render endpoint и получает default `eConsole` через `IMMDeviceEnumerator`.
- Render и loopback клиенты активируются как `IAudioClient3`.
- Через `GetSharedModeEnginePeriod` запрашиваются допустимые периоды, а через `GetCurrentSharedModeEnginePeriod` — текущий. Для диагностического render stream выбирается текущий допустимый period, чтобы не перенастраивать Windows Audio Engine.
- Render stream создаётся через `InitializeSharedAudioStream`; loopback использует унаследованный shared-mode `IAudioClient::Initialize`, поскольку официальный контракт `InitializeSharedAudioStream` перечисляет только `AUDCLNT_STREAMFLAGS_EVENTCALLBACK` как поддерживаемый stream flag.
- Probe сокращён до CLI-парсинга и печати публичного отчёта библиотеки.

`IAudioClient3` предназначен для запроса периодичностей и инициализации shared stream с конкретным period. Microsoft требует выбирать period в диапазоне min/max и кратным fundamental period: [IAudioClient3](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nn-audioclient-iaudioclient3), [GetSharedModeEnginePeriod](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudioclient3-getsharedmodeengineperiod), [InitializeSharedAudioStream](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudioclient3-initializesharedaudiostream).

## Контрактные тесты

`AudioEngineTests` выполняется без открытия аудиоустройства и проверяет:

- отклонение duration `0`;
- отклонение duration больше `60000 ms`;
- пустые метрики не считаются стабильными;
- чистый поток считается стабильным;
- runtime discontinuity или timestamp error переводят результат в нестабильный.

Debug и Release: PASS. MSVC Code Analysis для библиотеки и интеграционного probe: PASS без диагностик.

## Реальный прогон

Во время финальной проверки default endpoint изменился с физических Realtek speakers на подключённые `Наушники (Xiaomi Buds 5)`. Это подтвердило повторное перечисление endpoint без использования сохранённого старого default ID. Диагностический baseline намеренно следует текущему default; будущие recording/passthrough-сессии будут открываться только по явно выбранному ID.

```text
audio_client_interface=IAudioClient3
active_render_endpoints=2
selected_name=Наушники (Xiaomi Buds 5)
mix_channels=2
mix_sample_rate=44100
mix_bits_per_sample=32
mix_float=true
target_96k_float_hresult=0x00000001
target_96k_float_exact=false
closest_sample_rate=44100
engine_period_default_frames=441
engine_period_fundamental_frames=441
engine_period_minimum_frames=441
engine_period_maximum_frames=441
engine_period_current_frames=441
engine_period_selected_frames=441
loopback_duration_ms=10000
loopback_buffer_frames=970
loopback_packets=1000
loopback_frames=441000
loopback_startup_discontinuities=1
loopback_runtime_discontinuities=0
loopback_timestamp_errors=0
probe_exit=0
```

Период `441` frame при 44,1 кГц равен ровно `10 ms`. За 10 секунд получено ровно `441000` frames; после стартового перехода stream state runtime discontinuity и timestamp errors отсутствуют.

## Ограничения следующего этапа

- Текущий публичный вызов блокируется на заданную длительность и предназначен для baseline, а не GUI.
- Постоянная capture-сессия, cancellation, preallocated packet pool и bounded queues ещё не реализованы.
- Содержимое аудиопакетов не копируется и не сохраняется.
- WAV/RF64 writer и passthrough не подключены.
- Проверка выполнялась на физическом endpoint; `Virtual Headphones` ожидает отдельного решения подписи драйвера.

## Системное состояние

Default endpoint и его формат не изменялись. Драйвер, сертификаты, PnP, BitLocker, Secure Boot и BCD не затрагивались.
