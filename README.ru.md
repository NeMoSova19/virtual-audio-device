<div align="center">

# Virtual Audio Device

### Архивная русская документация

Актуальные возможности и команды сборки описаны в [английском README](README.md).

Маршрутизация, сквозной вывод и несжатая запись системного звука — в одном локальном приложении.

`Windows 11 x64` · `C++ /std:c++latest` · `Qt 6.10.3` · `WASAPI` · `WaveRT`

</div>

> [!IMPORTANT]
> **Текущий режим разработки:** собственный WaveRT-драйвер, Windows-служба и PnP lifecycle сохранены, но заморожены до решения Microsoft signing. Активный путь использует физические устройства: Qt GUI автоматически перечисляет render endpoint, показывает его живой адаптивный 96-полосный FFT-спектр, захватывает выбранный выход через WASAPI loopback и сохраняет несжатый WAV в нативном mix format. Доступна непрерывная запись с паузой/продолжением и остановкой, а также системное управление воспроизведением на ПК. Реальный звук и пауза проверены на Xiaomi Buds 5. Следующий активный этап — passthrough на другое физическое устройство с обязательным запретом source = destination.

## Задача проекта

Virtual Audio Device создаёт в Windows программное устройство вывода **Virtual Headphones**. Приложения направляют в него звук так же, как в обычные наушники, после чего поток можно:

- записать без сжатия;
- передать на выбранные физические динамики или наушники;
- обработать без риска отправить его обратно в виртуальное устройство;
- остановить вместе с удалением виртуального endpoint из списка устройств.

Пока драйвер заморожен, приложение записывает уже существующий физический выход. Это позволяет разрабатывать и реально проверять AudioEngine, WAV writer, метрики и passthrough без ослабления защиты Windows.

Целевая машина проекта:

- Windows 11 Home Single Language 25H2, x64;
- основной формат: stereo, 96 kHz, IEEE Float 32-bit;
- целевая задержка сквозного вывода: 20–50 ms;
- локальная установка на один ПК с Microsoft dashboard-signed драйвером.

## Архитектура

```mermaid
flowchart LR
    Apps["Приложения Windows"] --> Mixer["Windows Audio Engine"]
    Mixer --> Driver["Virtual Headphones<br/>WaveRT driver"]
    Driver --> Loopback["WASAPI loopback"]
    Loopback --> Recorder["WAV / RF64 recorder"]
    Loopback --> Buffer["Ring buffer + drift control"]
    Buffer --> Output["Физическое устройство"]

    UI["Qt 6 application"] --> Service["Windows service"]
    Service --> PnP["Software Device API"]
    PnP --> Driver
```

Проект разделён на kernel-mode и user-mode части:

- **VirtualAudioDriver** — WaveRT endpoint виртуальных наушников;
- **VirtualAudioService** — привилегированное управление жизненным циклом PnP-устройства;
- **AudioEngine** — WASAPI loopback, буферизация, ресемплинг, сквозной вывод и запись;
- **VirtualAudioApp** — графический интерфейс Qt и системный трей;
- **Shared** — общие типы, сообщения IPC, конфигурация и диагностика.

Подробности находятся в [описании архитектуры](docs/ARCHITECTURE.md).

## Планируемые возможности

- Динамическое появление и исчезновение `Virtual Headphones`.
- Stereo 96 kHz с внутренним форматом Float32.
- Сквозной вывод на явно выбранный физический endpoint.
- Защита от выбора виртуального устройства в качестве назначения.
- Компенсация рассинхронизации виртуального и физического аудиотактов.
- Запись WAV PCM16, PCM24, Float32 и автоматический переход на RF64.
- Реакция на отключение устройства, сон, пробуждение и смену формата.
- Диагностика underrun, overrun, latency и потерь пакетов.

Не входят в первую версию: ASIO, exclusive mode, многоканальный звук, сетевой транспорт и публичное распространение драйвера.

## Технологии

| Область | Решение |
|---|---|
| Компилятор | MSVC 19.51 / toolset v14.51 |
| User-mode C++ | `/std:c++latest`, `/permissive-`, `/Zc:__cplusplus` |
| Driver C++ | C++20, без исключений и RTTI |
| GUI | Qt 6.10.3 Widgets, MSVC 2022 x64 binaries |
| Audio | Core Audio, WASAPI, `IAudioClient3` |
| Driver | WDK, WaveRT, Software Device API |
| Build | Visual Studio 2026, MSBuild, solution/project files |
| Tests | unit, integration и отдельные driver-тесты |

## Структура репозитория

```text
Virtual Audio Device/
├── VirtualAudioDevice.sln      # Единая точка входа для Visual Studio/MSBuild
├── Directory.Build.props       # Общая конфигурация MSVC, SDK и Qt
├── Directory.Build.targets     # Проверки зависимостей перед сборкой
├── docs/
│   ├── ARCHITECTURE.md         # Границы компонентов и поток данных
│   ├── ROADMAP.md              # Этапы реализации
│   └── reports/                # Отчёты экспериментов и тестовых прогонов
├── driver/
│   ├── VirtualAudioDriver/     # Исходники kernel-mode драйвера
│   └── package/                # INF и структура будущего driver package
├── scripts/                    # Сборка, установка и диагностика
├── src/
│   ├── app/                    # Qt-приложение
│   ├── audio_engine/           # WASAPI и обработка аудио
│   ├── service/                # Windows-служба
│   └── shared/                 # Общий user-mode код
├── tests/
│   ├── driver/
│   ├── integration/
│   ├── toolchain/              # Проверки совместимости компилятора и библиотек
│   └── unit/
└── third_party/                # Сведения о внешних зависимостях
```

## Сборка

Проект использует штатный формат Visual Studio/MSBuild; CMake не требуется. Решение содержит проверочный Qt target и WDK-проекты драйвера. Общие настройки выбирают MSVC `v145`, Windows SDK `10.0.28000.0` и `/std:c++latest` для user-mode кода. Kernel-mode проекты используют профиль WDK и не наследуют user-mode флаги языка.

Текущее окружение:

1. Visual Studio Community 2026 с MSVC v14.51.
2. Windows SDK 10.0.28000.0.
3. WDK 10.0.28000.0 и расширение WDK для Visual Studio.
4. Qt 6.10.3 для MSVC 2022 x64 из `%LOCALAPPDATA%\Qt\6.10.3\msvc2022_64`.

Проверка полного toolchain:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify-toolchain.ps1 -Configuration Release
```

Одноразовый `Bypass` нужен из-за текущей локальной политики запуска скриптов и не изменяет её. Путь Qt можно переопределить параметром `-QtRoot` или переменной среды `VADQtRoot`. Скрипт собирает решение MSBuild с toolset `v145`, проверяет артефакты WDK и запускает Qt smoke-test в offscreen-режиме.

После сборки unit-тесты жизненного цикла и локального IPC запускаются отдельно:

```powershell
.\out\Release\x64\DeviceLifecycleTests.exe
.\out\Release\x64\AudioEngineTests.exe
```

Запуск Qt-интерфейса с локальными runtime-настройками, без установки и прав администратора:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-app.ps1 -Configuration Release
```

В замороженном PnP-режиме отсутствие службы приводило к состоянию `Служба недоступна`; этот код сохранён для будущего возврата к подписанному драйверу.

В текущем физическом loopback-режиме GUI больше не зависит от службы: он автоматически обновляет активные динамики/наушники, сохраняет вручную выбранный источник и записывает новый WAV без прав администратора. Первый пункт `Устройство по умолчанию — …` динамически следует за основным устройством вывода Windows; ниже остаётся возможность закрепить конкретный endpoint. Под источником отображаются 96 логарифмических полос живого FFT от 35 Гц до 20 кГц. Быстрое окно на 8192 отсчёта обновляется с шагом 2048 отсчётов, а дробное взвешивание пересечения частотных bin сохраняет раздельные низкочастотные столбцы. Визуальный диапазон плавно подстраивается под громкость, чтобы тихий сигнал оставался заметным, не изменяя звук или записываемые сэмплы; анализатор автоматически переключается вместе с MMDevice ID и не создаёт временных файлов. Запись управляется отдельными кнопками `Начать запись`, `Пауза`/`Продолжить` и `Остановить`; иконка средней кнопки меняется вместе с действием. Пауза продолжает вычитывать WASAPI-пакеты, но не пишет их в файл, поэтому после продолжения нет накопленного аудио и длительность WAV не включает паузу. Кнопки `Предыдущий`, `Воспроизвести / пауза` и `Следующий` отправляют стандартные мультимедийные команды Windows активному проигрывателю. Их пиктограммы входят в ту же текстовую строку, поэтому остаются выровненными с подписями при любом DPI. Одновременно работает только один экземпляр приложения; повторный запуск восстанавливает уже открытое окно. Модуль виртуального устройства остаётся в коде без элементов управления в активном интерфейсе.

### Реальная несжатая loopback-запись

Список активных устройств:

```powershell
.\out\Release\x64\LoopbackRecorder.exe --list
```

Десятисекундная запись текущего default-устройства:

```powershell
.\out\Release\x64\LoopbackRecorder.exe `
  --output="C:\Temp\physical-loopback.wav" `
  --duration-ms=10000
```

Во время записи нужно воспроизводить музыку или видео на выбранном устройстве. Утилита не меняет default endpoint, громкость или настройки Windows и отказывается перезаписывать существующий файл. Для выбора конкретного источника используется `--endpoint-id=<ID из --list>`.

Автоматическая проверка непрерывной сессии с паузой:

```powershell
.\out\Release\x64\LoopbackRecorder.exe `
  --session `
  --output="C:\Temp\physical-loopback-session.wav" `
  --duration-ms=4000 `
  --pause-ms=1500
```

В этом примере в WAV попадают четыре секунды активной записи, а полуторасекундный интервал паузы отбрасывается. `--list` также печатает мгновенный `peak` каждого выхода: значение около нуля означает, что в момент измерения Windows не выводит на него слышимый сигнал.

### Замороженный тест службы

Раздел сохранён для воспроизводимости M2 и сейчас не нужен физическому loopback GUI. Тест регистрирует только user-mode службу и не устанавливает драйвер, сертификат и PnP-устройство. В PowerShell **от имени администратора**:

```powershell
# Run from the repository root
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\manage-service.ps1 -Action Install
```

После успешного запуска, уже в обычном PowerShell:

```powershell
.\out\Release\x64\ServiceIpcProbe.exe status
```

Ожидаются `transport_hresult=0x00000000`, `protocol_status=ok` и `device_state=off`.

### Доверенная установка драйвера

Локально собранный WDK test-signed пакет предназначен для проверки сборки, но не загружается на целевой Windows 11 при действующей политике Secure Boot. Сначала пакет должен пройти Microsoft dashboard signing. Проверка готового пакета не требует прав администратора и ничего не меняет в системе:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify-signed-driver.ps1 -Configuration Release
```

С текущим WDK test certificate скрипт обязан завершиться до установки с сообщением `A Microsoft dashboard-signed package is required`. После получения подписанного Microsoft CAT установка выполняется владельцем ПК из PowerShell администратора:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\install-signed-driver.ps1 -Configuration Release
```

Скрипт сначала проверяет CAT по kernel-mode policy и принадлежность INF/SYS каталогу, и только затем вызывает `pnputil`. Он не меняет BitLocker, Secure Boot, BCD или хранилища сертификатов. Актуальные требования Microsoft: [Kernel-mode code signing policy](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/kernel-mode-code-signing-policy--windows-vista-and-later-), [Driver signing requirements](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/code-signing-reqs), [Attestation signing](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/code-signing-attestation).

CAB для attestation submission собирается без изменения системы:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\prepare-attestation-cab.ps1 -Configuration Release
```

В CAB входят INF, SYS, текущий CAT для проверки организации и PDB. Microsoft при обработке создаёт новый подписанный каталог. Перед отправкой владелец Hardware Dev Center должен подписать CAB своим зарегистрированным EV-сертификатом.

Полный откат регистрации службы выполняется из PowerShell администратора:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\manage-service.ps1 -Action Uninstall
```

### Реальный WASAPI baseline

Без прав администратора и без изменения выбранного устройства Windows:

```powershell
.\out\Release\x64\WasapiLoopbackProbe.exe --duration-ms=10000
```

Probe перечисляет активные render endpoint, проверяет stereo 96 кГц Float32 и на десять секунд открывает shared-mode loopback текущего default endpoint. Для гарантированного потока пакетов параллельно отправляется только WASAPI silence; звук не воспроизводится и файл не создаётся.

Отдельная сборка драйверного пакета без Qt:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-driver.ps1 -Configuration Release
```

Результат появляется в `x64\Release\package\`: `VirtualAudioDriver.sys`, `VirtualAudioDriver.inf` и `virtualaudiodriver.cat`. Эти локально test-signed артефакты не коммитятся.

## Безопасность разработки

Аудиодрайвер работает в ядре: ошибка способна вызвать BSOD. Перед первым развёртыванием будут проверены Secure Boot, состояние BitLocker и возможность восстановления системы. Проект никогда не отключает и не приостанавливает BitLocker автоматически; необходимые административные действия выполняются владельцем ПК вручную. Закрытые ключи подписи, сертификаты, собранные драйверы и аудиозаписи исключены из Git.

## Документация

- [Архитектура](docs/ARCHITECTURE.md)
- [Roadmap](docs/ROADMAP.md)
- [Правила ведения отчётов](docs/reports/README.md)
- [Шаблон отчёта](docs/reports/REPORT_TEMPLATE.md)

## Лицензия

Лицензия проекта пока не выбрана. Код и файлы из Microsoft Windows Driver Samples должны сохранять исходные уведомления и использоваться в соответствии с их лицензией.
