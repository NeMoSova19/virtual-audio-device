# Каркас службы и жизненного цикла M2

## Метаданные

| Поле | Значение |
|---|---|
| Дата | 2026-08-05, Europe/Moscow |
| Автор | Проект Virtual Audio Device |
| Commit | данный M2-коммит (`service: add software device lifecycle foundation`) |
| Milestone | M2 — Динамический жизненный цикл |
| Результат | PASS для сборки и unit-тестов; служба не устанавливалась |

## Цель

Создать безопасно тестируемую основу Windows-службы, которая в будущем будет создавать и удалять `Virtual Headphones` по команде GUI.

## Реализация

- `VirtualAudioShared` содержит идентификаторы продукта и state machine `off/creating/active/stopping/faulted`.
- `VirtualAudioService` подключается к SCM, вызывает `SwDeviceCreate`, проверяет асинхронный callback и закрывает `HSWDEVICE` при остановке.
- Hardware ID совпадает с INF: `ROOT\VirtualAudioDevice`.
- Служба использует demand-start модель и не выполняет аудиообработку.
- Добавлен отдельный `DeviceLifecycleTests` без внешнего test framework.

Реализация следует контрактам Microsoft для [`SwDeviceCreate`](https://learn.microsoft.com/en-us/windows/win32/api/swdevice/nf-swdevice-swdevicecreate), [`SwDeviceClose`](https://learn.microsoft.com/en-us/windows/win32/api/swdevice/nf-swdevice-swdeviceclose) и [`SetServiceStatus`](https://learn.microsoft.com/en-us/windows/win32/api/winsvc/nf-winsvc-setservicestatus).

## Проверки

- `Debug|x64`: solution build PASS.
- `Release|x64`: clean solution rebuild PASS.
- MSVC C/C++ Code Analysis для `VirtualAudioService`: PASS без диагностик.
- State machine happy path, failure/retry, cancellation, cleanup after failure и invalid transition: PASS.
- Прямой запуск `VirtualAudioService.exe` вне SCM возвращает ожидаемый `ERROR_FAILED_SERVICE_CONTROLLER_CONNECT` (`1063`) и не создаёт устройство.
- Регистрация службы, `SwDeviceCreate` и PnP-состояние системы не выполнялись.
- BitLocker не отключался и не приостанавливался; это запрещено политикой проекта.

## Следующие действия

- [ ] Добавить версионированный локальный IPC.
- [ ] Ограничить pipe ACL и проверять identity клиента.
- [ ] Покрыть команды enable/disable/status интеграционными тестами без реального PnP.
- [ ] Добавить `IMMNotificationClient` после доступности установленного endpoint.
