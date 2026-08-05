# Preflight перед реальными тестами

## Метаданные

| Поле | Значение |
|---|---|
| Дата | 2026-08-05, Europe/Moscow |
| Автор | Проект Virtual Audio Device |
| Commit | данный коммит (`test: prepare real SCM service probe`) |
| Milestone | M2/M1 — реальный SCM/IPC перед PnP-драйвером |
| Результат | READY для user-mode service test; BLOCKED для загрузки драйвера до решения подписи |

## Read-only наблюдения

- Целевая ОС: Windows build `26200`, x64. Старый `Get-ComputerInfo` отображает marketing name как Windows 10, тогда как `winver` пользователя подтверждает Windows 11 25H2.
- `VirtualAudioService` в SCM не зарегистрирована.
- Present PnP device с `ROOT\VirtualAudioDevice` / `Virtual Headphones` не найден.
- Release-артефакты службы, GUI, INF, SYS и CAT существуют.
- SYS и CAT подписаны локальным `WDKTestCert`.
- Сертификат найден только в `Cert:\CurrentUser\My`; его нет в `LocalMachine\Root` и `LocalMachine\TrustedPublisher`.
- `Get-AuthenticodeSignature` и `signtool verify /kp` возвращают недоверенную корневую цепочку. Это ожидаемо блокирует текущий driver package до отдельной осознанной подготовки тестовой подписи.
- Read-only запросы Secure Boot и BitLocker из не-elevated процесса получили `Access denied`; их состояние этим прогоном не изменялось и не считается определённым.

Microsoft указывает, что test-signed пакет требует корректно установленный тестовый сертификат и включённый test signing; изменение `TESTSIGNING` затрагивает boot configuration, может блокироваться Secure Boot и может зависеть от BitLocker. Поэтому этот проект не выполняет такой переход автоматически: [Installing Test-Signed Driver Packages](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/installing-test-signed-driver-packages), [Loading Test Signed Code](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/the-testsigning-boot-configuration-option).

## Подготовленный безопасный тест

- `manage-service.ps1` вручную, из elevated PowerShell, копирует только `VirtualAudioService.exe` в `%ProgramFiles%`, регистрирует demand-start LocalSystem service и запускает её.
- `ServiceIpcProbe status` выполняется обычным пользователем и проверяет настоящий SCM process, secured named pipe, impersonation/ACL, IPC v1 и состояние `off`.
- Probe отказывается от `enable` и `disable` без явного `--allow-pnp-change` и возвращает exit code `65` до открытия pipe.
- `manage-service.ps1 -Action Uninstall` останавливает и удаляет только эту службу и установленную копию executable.
- Ни один из этих шагов не устанавливает сертификат или драйвер и не меняет BitLocker, Secure Boot, BCD либо PnP.

## Проверки до SCM-развёртывания

- `ServiceIpcProbe` Debug build: PASS.
- `Release|x64`: clean solution rebuild и полный `verify-toolchain.ps1` PASS.
- MSVC C/C++ Code Analysis: PASS без диагностик.
- `status` при отсутствующей службе: ожидаемый `0x80070002`, exit `2`.
- `enable` без разрешающего флага: заблокирован до IPC, exit `65`.
- PowerShell AST parse для `manage-service.ps1`: PASS.
- Не-elevated запуск admin-скрипта: заблокирован `#Requires -RunAsAdministrator`.

## Ручной шаг — выполнен

Служба установлена пользователем из elevated PowerShell:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\manage-service.ps1 -Action Install
```

Реальный непривилегированный `ServiceIpcProbe status`, GUI и SCM diagnostics прошли успешно. Результаты находятся в отчёте [Реальный SCM/IPC/GUI-тест](2026-08-05-real-scm-ipc.md). Команда `enable` не выполнялась.
