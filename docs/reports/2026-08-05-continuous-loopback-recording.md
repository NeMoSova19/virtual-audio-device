# Непрерывная loopback-запись и проверка паузы

## Метаданные

| Поле | Значение |
|---|---|
| Дата | 2026-08-05, Europe/Moscow |
| Автор | Проект Virtual Audio Device |
| Commit | данный коммит (`audio: add controllable loopback recording`) |
| Milestone | M3/M4/M5/M6 |
| Результат | PASS |

## Реализовано

- `LoopbackRecordingSession` с отдельным WASAPI capture worker.
- Явные операции `start`, `pause`, `resume` и `stop`.
- На паузе capture queue продолжает вычитываться, а кадры отбрасываются и учитываются в `paused_frames`.
- Qt-кнопки `Начать запись`, динамическая `Пауза`/`Продолжить` и `Стоп`.
- Сохранена независимая кнопка тестовой записи на 10 секунд.
- GUI явно сообщает, если WAV создан, но выбранный endpoint не отдал аудиоданные.
- Для будущего passthrough добавлен preallocated ring buffer с политикой сохранения самых новых кадров при overflow.

## Диагностика прежней тишины

При повторе пользовательского сценария оба системных измерителя endpoint показывали отсутствие сигнала:

```text
Динамики (2- Realtek(R) Audio): peak = 2.32831e-10
Наушники (Xiaomi Buds 5):      peak = 0
```

Spotify был запущен как процесс, но аудиомикшер Windows не получал от него слышимый сигнал. Поэтому ранее созданный WAV был структурно корректным, но состоял из нулей. Для воспроизводимой проверки использован локальный `C:\Windows\Media\Alarm01.wav`, циклически проигранный стандартным Windows audio output.

Позднее пользователь явно переключил Spotify Connect на воспроизведение через этот ПК. После переключения endpoint Xiaomi немедленно показал `peak = 0.0155339`, и музыкальная проверка стала содержательной.

## Проверка реального сигнала

Источник: `Наушники (Xiaomi Buds 5)`, нативный mix format stereo Float32 44,1 kHz.

```text
samples_total = 263718
samples_nonzero = 262324
peak = 0.356324
rms = 0.073425
```

Захват содержит реальный ненулевой сигнал. Это подтверждает работу цепочки `Windows Audio Engine → WASAPI loopback → WavFileWriter`.

## Проверка start/pause/resume/stop

Автоматизированный сценарий:

1. начать сессию;
2. записывать 2 секунды;
3. поставить на паузу на 1,5 секунды;
4. продолжить ещё на 2 секунды;
5. остановить и финализировать файл.

Результат:

```text
format_sample_rate = 44100
format_channels = 2
format_bits = 32 Float
captured_frames = 243432
paused_frames = 67032
written_frames = 176400
wav_duration = 4.000 s
data_bytes = 1411200
RIFF size valid = true
samples_nonzero = 332884 / 352800
peak = 0.356324
rms = 0.054451
runtime_discontinuities = 0
timestamp_errors = 0
```

Длительность WAV точно исключает паузу: `176400 / 44100 = 4,000` секунды. Контейнер корректно финализирован, звук присутствует.

## Финальная проверка с музыкой Spotify

После выбора локального ПК в Spotify повторён полный сценарий `start → pause 1 s → resume → stop`:

```text
source = Наушники (Xiaomi Buds 5)
endpoint_peak = 0.0155339
captured_packets = 502
captured_frames = 221382
paused_frames = 44541
written_frames = 176841
wav_duration = 4.010 s
samples_nonzero = 353682 / 353682
peak = 0.015998
rms = 0.005524
runtime_discontinuities = 0
timestamp_errors = 0
RIFF size valid = true
```

Результат подтверждает запись реального музыкального потока с физического endpoint, а не только синтетического или системного тестового сигнала.

Финальная реализация также держит silent render stream на выбранном endpoint. Проверка неактивного Realtek сформировала ровно `96000` кадров за `2,000` секунды при 48 kHz. Таким образом, интервалы без пользовательского звука сохраняются во временной шкале, а пауза записи по-прежнему исключается из WAV явно.

## Дополнительные проверки

- Release unit-тесты AudioEngine: PASS.
- Ring buffer FIFO, wrap, overflow и explicit silence: PASS.
- Qt Debug/Release build с MSVC `/std:c++latest`: PASS.
- MSVC C/C++ Code Analysis для AudioEngine и GUI: PASS.
- GUI smoke screenshot: PASS; все четыре действия записи помещаются в окно.

## Безопасность

Тесты не меняли default endpoint, громкость, BitLocker, Secure Boot, BCD, драйверы и хранилища сертификатов. Использовались только текущие физические render endpoint и файлы внутри рабочего каталога.
