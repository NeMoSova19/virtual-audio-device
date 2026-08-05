# WASAPI loopback baseline

## Метаданные

| Поле | Значение |
|---|---|
| Дата | 2026-08-05, Europe/Moscow |
| Целевая система | Windows 11 25H2, build 26200, x64 |
| Commit | данный коммит (`audio: add real WASAPI loopback baseline`) |
| Milestone | M3 — WASAPI loopback и диагностика |
| Результат | PASS для реального shared-mode render + loopback |

## Цель

Проверить Windows Audio Engine на целевом ПК до установки виртуального драйвера: перечислить настоящие render endpoint, определить mix format, проверить запрос stereo 96 кГц Float32 и получить реальные loopback-пакеты без слышимого сигнала и без записи аудиоданных в файл.

Microsoft описывает loopback как копирование потока, воспроизводимого render endpoint, в capture buffer; режим доступен только для shared-mode stream. `IsFormatSupported` возвращает `S_FALSE` и ближайший формат, когда точный shared-mode формат недоступен: [Loopback Recording](https://learn.microsoft.com/en-us/windows/win32/coreaudio/loopback-recording), [IAudioClient::IsFormatSupported](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudioclient-isformatsupported).

## Реализация probe

- Перечисляет активные `eRender` endpoint через `IMMDeviceEnumerator`.
- Выбирает default `eConsole` endpoint, не изменяя системный default.
- Получает mix format и проверяет `WAVEFORMATEXTENSIBLE`: 2 канала, 96 кГц, Float32.
- Создаёт event-driven shared-mode render client, который отправляет только `AUDCLNT_BUFFERFLAGS_SILENT`.
- Параллельно создаёт event-driven loopback capture client, полностью вычитывает каждый пакет и считает frames/flags.
- Не сохраняет и не анализирует содержимое аудиобуфера.

## Фактический endpoint и формат

```text
active_render_endpoints=1
selected_name=Динамики (2- Realtek(R) Audio)
mix_channels=2
mix_sample_rate=48000
mix_bits_per_sample=32
mix_float=true
target_96k_float_hresult=0x00000001
target_96k_float_exact=false
closest_sample_rate=48000
```

`0x00000001` — это `S_FALSE`: текущий Realtek endpoint предлагает ближайший stereo 48 кГц Float32. Это baseline физических динамиков, а не изменение требования к `Virtual Headphones`, для которого целевым остаётся stereo 96 кГц Float32.

## Десятисекундный прогон

```text
loopback_duration_ms=10000
loopback_buffer_frames=1056
loopback_packets=1001
loopback_frames=480480
loopback_startup_discontinuities=1
loopback_runtime_discontinuities=0
loopback_timestamp_errors=0
probe_exit=0
```

Буфер `1056` frames при 48 кГц соответствует `22 ms`; это размер endpoint buffer, а не полная измеренная сквозная задержка. Единственный discontinuity был на первом пакете после перехода stream state; последующие 1000 пакетов непрерывны. Microsoft определяет этот flag как отсутствие корреляции с предыдущей позицией, возможное при смене состояния потока или timing glitch: [AUDCLNT_BUFFERFLAGS](https://learn.microsoft.com/en-us/windows/win32/api/audioclient/ne-audioclient-_audclnt_bufferflags).

До отключения питания отдельный 10-секундный прогон также прошёл: `999` пакетов, `479520` frames, `0` runtime discontinuities и `0` timestamp errors. После включения питания результат воспроизведён повторно.

## Безопасность и системное состояние

- Права администратора не использовались.
- Default endpoint, уровень громкости и настройки формата не изменялись.
- Аудиофайл не создавался.
- Драйвер, сертификаты, PnP, BitLocker, Secure Boot, BCD и Fast Startup не изменялись.

## Вывод

На целевом ПК подтверждён рабочий event-driven WASAPI shared-mode loopback с реальными пакетами. Следующий M3-шаг — перенести этот проверенный жизненный цикл в `audio_engine`, перейти на `IAudioClient3` для явного управления engine period и добавить безопасный сбор packet cadence/latency без сохранения содержимого.
