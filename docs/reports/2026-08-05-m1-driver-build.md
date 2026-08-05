# Сборка минимального WaveRT-драйвера M1

## Метаданные

| Поле | Значение |
|---|---|
| Дата | 2026-08-05, Europe/Moscow |
| Автор | Проект Virtual Audio Device |
| Commit | данный M1-коммит (`driver: add minimal WaveRT render endpoint`) |
| Milestone | M1 — Минимальный виртуальный endpoint |
| Результат | PASS для сборки и упаковки; установка не выполнялась |

## Цель

Подтвердить, что минимизированный WaveRT render-драйвер для `Virtual Headphones` воспроизводимо компилируется и проходит WDK Signability checks в Debug и Release x64.

## Окружение

- Windows 11 Home Single Language 25H2, build 26200.8973, x64;
- Visual Studio Community 2026 18.7.4, MSVC toolset v145;
- 64-bit MSBuild 18.7.8;
- Windows SDK 10.0.28000.0 и WDK 10.0.28000.0 (package 10.1.28000.1839);
- Visual Studio Spectre-mitigated x64 libraries: установлены;
- исходная база драйвера: Microsoft Simple Audio Sample, commit `ef7c3074748ab05726c3a9161d3256118efd76e2`;
- Secure Boot: включён по системному registry state;
- BitLocker и BCD: чтение без повышения прав запрещено, состояние требует отдельной проверки;
- boot/test-signing state: не изменялся;
- драйвер в Driver Store не добавлялся.

## Процедура

1. Удалены capture/microphone endpoint и его INF-интерфейсы.
2. Заданы `ROOT\VirtualAudioDevice`, собственные GUID и имя `Virtual Headphones`.
3. Render format ограничен stereo 96 kHz IEEE Float32.
4. Решение собрано 64-битным MSBuild в `Debug|x64`.
5. Решение полностью пересобрано в `Release|x64`.
6. Для обоих пакетов выполнены WDK Signability test и генерация catalog.

## Наблюдения

- Debug: 0 ошибок, 0 предупреждений Signability.
- Release: 0 ошибок, 0 предупреждений Signability.
- WDK сгенерировал локальный `WDKTestCert` и подписал `.sys`/`.cat`.
- Обычная trust-проверка SignTool ожидаемо не принимает цепочку, потому что самоподписанный тестовый сертификат ещё не добавлен в доверенные хранилища.
- Для WDK 28000 требуется 64-битный `MSBuild\Current\Bin\amd64\MSBuild.exe`; 32-битный MSBuild не может запустить x64 INF verification tasks.
- Secure Boot включён. Стабильная загрузка test-signed kernel driver потребует отдельного решения по политике подписи/загрузки; этот этап намеренно не выполнялся автоматически.

## Результат

Исходники драйвера, INF и package project собираются воспроизводимо. Пакет готов к отдельному этапу безопасной тестовой установки, но наличие endpoint и передачу реального аудиопотока эта проверка ещё не подтверждает.

## Артефакты

Артефакты локальные и исключены из Git.

| Конфигурация | Файл | SHA-256 |
|---|---|---|
| Debug | `VirtualAudioDriver.inf` | `2C360EFAEFD907E723922A66E4FCBAC4DCB32A4EE4B1071566F2715C58DAF7EF` |
| Debug | `VirtualAudioDriver.sys` | `4A7E41F59ADEF10450CE8A828577D0ECE2962E4E9CB890B3F0EBFFBE0675966F` |
| Debug | `virtualaudiodriver.cat` | `5C0BE27646D834F09A1408AC6FBA94E456111A4738C02C45F96AD0987FB34F03` |
| Release | `VirtualAudioDriver.inf` | `289DDE3A6A111B434D2FE7AF9007B02EABF1CF4961BE5CE0DE3E8E6BB0001DFD` |
| Release | `VirtualAudioDriver.sys` | `93A4F85AB9F25676216AC98D2D8202C54D0668B5D43FA860CBB8EC5197B4E8DC` |
| Release | `virtualaudiodriver.cat` | `8C505E614372B0A7FEA51A2FD850DBB03A87D575F6EE2479A710735F91205C41` |

## Следующие действия

- [ ] С повышенными правами проверить BitLocker, BCD и доступный сценарий восстановления; Secure Boot уже обнаружен включённым.
- [ ] Получить явное подтверждение перед изменением test-signing/trust state.
- [ ] Установить пакет и проверить install/enable/disable/uninstall.
- [ ] Подтвердить формат endpoint через Windows Audio APIs.
