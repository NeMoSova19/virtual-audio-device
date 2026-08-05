# Первый Qt-интерфейс управления

## Метаданные

| Поле | Значение |
|---|---|
| Дата | 2026-08-05, Europe/Moscow |
| Автор | Проект Virtual Audio Device |
| Commit | данный коммит (`app: add asynchronous Qt control interface`) |
| Milestone | M6 — Qt-интерфейс, ранний вертикальный срез поверх M2 |
| Результат | PASS для сборки и smoke-рендера; служба не устанавливалась |

## Цель

Создать первый пользовательский интерфейс, который управляет контрактом `status/enable/disable`, не блокирует Qt event loop и остаётся понятным до административного развёртывания службы и драйвера.

## Реализация

- Добавлен target `VirtualAudioApp` на Qt 6.10.3 Widgets и MSVC `v145` с `/std:c++latest` и явным `/utf-8`.
- Главное окно показывает состояния `off`, `creating`, `active`, `stopping`, `faulted` и отсутствие службы.
- IPC выполняется последовательно в отдельном `QThreadPool` worker с тайм-аутом 2 секунды; UI получает результат через queued invocation.
- На время запроса кнопки блокируются. После transport/protocol/native ошибки показывается диагностический HRESULT.
- Недоступная служба не приводит к предложению запустить GUI от администратора: `enable/disable` остаются выключенными, доступен только повторный запрос состояния.
- `--smoke-test` создаёт и рендерит окно без IPC. Опциональные screenshot-режимы используются для локальной визуальной проверки.
- `scripts/run-app.ps1` настраивает только окружение дочернего процесса Qt и запускает уже собранное приложение без установки.

## Проверки

- `Debug|x64`: `VirtualAudioApp` build PASS.
- `Release|x64`: clean solution rebuild и полный `verify-toolchain.ps1` PASS.
- MSVC C/C++ Code Analysis для собственного кода GUI: PASS без диагностик; анализ внешних заголовков Qt отключён штатным `/analyze:external-`.
- Offscreen `--smoke-test`: PASS, окно успешно отрендерено в `QPixmap`.
- Windows QPA screenshot состояния `off`: PASS; проверены размеры, UTF-8, контраст, доступность действий и отсутствие обрезания.
- Windows QPA screenshot при отсутствии named pipe: PASS; показаны `Служба недоступна` и `0x80070002`, команды заблокированы.
- Qt GUI не вызывал `enable/disable`; PnP и конфигурация Windows не изменялись.
- BitLocker, Secure Boot и параметры загрузки не изменялись.

## Следующие действия

- [ ] Добавить system tray и безопасное поведение при закрытии окна.
- [ ] После ручного развёртывания проверить кнопки с настоящей службой и PnP endpoint.
- [ ] Добавить `IMMNotificationClient`, чтобы различать создание software device и готовность audio endpoint.
