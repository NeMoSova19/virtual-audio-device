# Готовность endpoint и блокировка подписи драйвера

## Метаданные

| Поле | Значение |
|---|---|
| Дата | 2026-08-05, Europe/Moscow |
| Автор | Проект Virtual Audio Device |
| Commit | данный коммит (`service: verify audio endpoint readiness`) |
| Milestone | M1/M2 — первый реальный PnP enable |
| Результат | user-mode ошибка исправлена; создание audio endpoint ожидает Microsoft-signed package |

## Наблюдавшаяся проблема

После нажатия «Включить» GUI показывал успешное состояние, но `Virtual Headphones` отсутствовало в списке устройств вывода Windows. Состояние оказалось ложноположительным: callback `SwDeviceCreate` подтверждает создание software-device узла, а не загрузку WaveRT-драйвера и готовность Core Audio endpoint.

## Read-only диагностика

- SCM-служба `VirtualAudioService` запущена и IPC `status` отвечает успешно.
- PnP history содержит `SWD\VIRTUALAUDIODEVICE\VIRTUALHEADPHONES` как `Class: Unknown`, `Status: Disconnected`, problem code `CM_PROB_PHANTOM` / Code 45.
- Для узла не выбран драйвер, а пакет `VirtualAudioDriver` отсутствует в Driver Store.
- В активных `eRender` endpoint находятся только физические Realtek/Xiaomi устройства; `Virtual Headphones` отсутствует.
- `signtool verify /kp` для `x64\Release\package\virtualaudiodriver.cat` завершается ошибкой недоверенной корневой цепочки. CAT подписан локальным `WDKTestCert`, а не Microsoft.

## Исправление user-mode слоя

- Служба после callback PnP опрашивает `IMMDeviceEnumerator` и ждёт активный render endpoint с именем `Virtual Headphones` в пределах общего тайм-аута операции.
- Состояние `active` теперь означает, что устройство действительно видно Windows Core Audio.
- При отсутствии endpoint служба закрывает `HSWDEVICE`, переходит в `faulted` и сохраняет customer HRESULT `audio_endpoint_not_ready` для последующих запросов `status`.
- GUI различает эту ошибку и прямо сообщает, что Windows не загрузила аудиодрайвер.
- Добавлены `verify-signed-driver.ps1` и `install-signed-driver.ps1`. Установка запускается только после успешной проверки CAT по kernel-mode policy и catalog membership INF/SYS.

## Почему локальный пакет нельзя загрузить в текущей конфигурации

Для новых kernel-mode драйверов Windows 10/11 с Secure Boot Microsoft требует подпись через Hardware Dev Center. Доступ к dashboard signing требует учётную запись Hardware Developer Program и EV code-signing certificate; для разработки подходит attestation signing, а для выпуска — WHCP/HLK. Официальные источники: [kernel-mode signing policy](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/kernel-mode-code-signing-policy--windows-vista-and-later-), [driver signing requirements](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/code-signing-reqs), [attestation signing](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/code-signing-attestation), [driver signing options](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings).

Путь через `TESTSIGNING` намеренно не используется: он меняет BCD, связан с требованиями Secure Boot и не соответствует ограничению проекта. Справочно: [TESTSIGNING boot option](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/the-testsigning-boot-configuration-option).

## Проверки

- `VirtualAudioService` Release x64: PASS, MSVC `/W4 /WX`.
- `VirtualAudioApp` Release x64: PASS, MSVC `/W4 /WX`.
- `DeviceLifecycleTests`: PASS.
- Реальный `ServiceIpcProbe status` установленной предыдущей версии службы: transport `S_OK`, protocol `ok`, state `off`.
- Проверка текущего CAT новым скриптом: ожидаемый FAIL до вызова `pnputil`; системное состояние не изменено.

## Следующий обязательный внешний шаг

Получить Microsoft dashboard-signed CAT для уже собранного Release-пакета. После замены CAT владелец ПК сможет вручную выполнить `install-signed-driver.ps1`, обновить службу и повторить GUI enable. До этого шага программно создать настоящий Windows audio endpoint без ослабления политики загрузки невозможно.

## Безопасность

BitLocker не отключался и не приостанавливался. Secure Boot, BCD, certificate stores, Driver Store и системный default audio endpoint не изменялись.
