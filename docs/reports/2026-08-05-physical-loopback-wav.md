# Первый физический loopback WAV

## Метаданные

| Поле | Значение |
|---|---|
| Дата | 2026-08-05, Europe/Moscow |
| Автор | Проект Virtual Audio Device |
| Commit | данный коммит (`audio: record physical loopback to wav`) |
| Milestone | M3/M4/M6 — физический loopback и несжатая запись |
| Результат | PASS |

## Изменение направления

WaveRT-драйвер, служба и Software Device lifecycle заморожены до решения Microsoft signing, но не удалены. Активный GUI и AudioEngine переключены на существующие физические render endpoint. Это позволяет продолжать запись и passthrough без отключения Secure Boot и без изменений BitLocker/BCD.

## Реализовано

- `enumerate_active_render_endpoints` возвращает имена, MMDevice ID и default status.
- `record_loopback_to_wav` принимает конкретный source ID либо default `eConsole`.
- Event-driven loopback использует `IAudioClient3`; параллельный render stream отправляет только silence для стабильного такта.
- WAV writer сохраняет нативный PCM/Float format, включая полный `WAVEFORMATEXTENSIBLE`.
- Silent packets записываются как нулевые samples, заголовок RIFF/data финализируется после остановки.
- Файл создаётся через `CREATE_NEW`; существующая запись не перезаписывается.
- Добавлены `LoopbackRecorder --list` и конечная CLI-запись до 60 секунд.
- Qt GUI выбирает физический source и записывает новый десятисекундный WAV в worker thread.

## Фактические endpoint

```text
active_render_endpoints=2
endpoint[0].name=Динамики (2- Realtek(R) Audio)
endpoint[0].default=false
endpoint[1].name=Наушники (Xiaomi Buds 5)
endpoint[1].default=true
```

## Smoke-запись

Источник: `Наушники (Xiaomi Buds 5)`, текущий default endpoint.

```text
duration_requested_ms=3000
format_channels=2
format_sample_rate=44100
format_bits_per_sample=32
format_float=true
packets=299
frames=131859
silent_frames_flagged=0
runtime_discontinuities=0
timestamp_errors=0
data_bytes=1054872
file_bytes=1054940
```

Проверка контейнера:

```text
RIFF size = file size - 8 = 1054932
fmt chunk size = 40
data size = file payload = 1054872
SHA256 = 89F205BAED1D36FFD3CCD029FC9F980F38D01044A0ADAEA9DF631277480020B8
```

Во время автоматического smoke-теста пользовательский звук не воспроизводился. Capture packets не имели флага `SILENT`, но проверка всех Float32 samples подтвердила нулевую амплитуду. Это ожидаемый тест структуры и cadence; содержательный тест требует включить музыку или видео во время записи.

## Ограничения текущего среза

- максимальная длительность одной API-операции — 60 секунд;
- WAV ограничен RIFF 4 GiB, RF64 ещё не реализован;
- запись выполняется в capture worker без отдельной bounded writer queue;
- явное преобразование PCM16/PCM24 и ресемплинг в 96 кГц ещё не реализованы;
- passthrough будет следующим активным вертикальным срезом.

## Безопасность

Default endpoint, громкость и mix format не менялись. Драйверы и сертификаты не устанавливались. BitLocker, Secure Boot и BCD не изменялись.
