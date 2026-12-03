# Реальный SCM/IPC/GUI-тест

## Метаданные

| Поле | Значение |
|---|---|
| Дата | 2026-08-05, Europe/Moscow |
| Целевая система | Windows 11 25H2, build 26200, x64 |
| Commit | данный коммит (`test: record real SCM IPC validation`) |
| Milestone | M2 — динамический жизненный цикл |
| Результат | PASS для установленной user-mode службы, непривилегированного IPC и Qt GUI |

## Объём проверки

Пользователь вручную зарегистрировал и запустил только `VirtualAudioService`. Драйвер, сертификаты, PnP-устройство, BitLocker, Secure Boot и BCD не изменялись. Команды IPC `enable` и `disable` не выполнялись.

## SCM и артефакт службы

- SCM state: `Running`.
- Startup mode: `Manual`.
- Service account: `LocalSystem`.
- Binary path: `C:\Program Files\Virtual Audio Device\Service\VirtualAudioService.exe`.
- SCM process ID во время первой проверки: `13112`.
- SHA-256 установленного EXE совпал с `out\Release\x64\VirtualAudioService.exe`:
  `ECC458E26B0A43C0916B5045FA9C3B2B9B2A22FD9DE257FE7B988F1B5EA3AE63`.
- System event `7045` подтверждает установку user-mode службы с ручным запуском от `LocalSystem`.
- Связанных ошибок `VirtualAudioService` или `VirtualAudioApp` в Application log не найдено.

## Непривилегированный IPC

Проверка выполнялась из процесса без повышенных прав (`IsInRole(Administrator) == false`). Первый ответ реальной службы:

```text
transport_hresult=0x00000000
protocol_status=ok
device_state=off
native_hresult=0x00000000
probe_exit=0
```

Затем выполнено 100 последовательных `ServiceIpcProbe status`: `100/100 PASS` за `2346 ms`. Это подтверждает доступ активного интерактивного пользователя, реальную обработку identity через named pipe и устойчивое переподключение клиента. Present PnP-совпадений `ROOT\VirtualAudioDevice*` / `Virtual Headphones` после теста: `0`.

## Qt GUI

`VirtualAudioApp --ipc-screenshot=...` подключился к установленной службе, получил состояние `off`, отобразил доступную кнопку включения и штатно завершил автоматическую проверку с exit code `0`.

Архивный снимок экспериментального интерфейса службы. Актуальный WASAPI-интерфейс отличается.

![Qt GUI после ответа реальной службы](assets/2026-08-05-real-scm-ipc-gui.png)

## Вывод

Вертикальный user-mode срез `Qt GUI → IPC client → secured named pipe → LocalSystem service → status response` работает на целевом ПК. Служба оставлена запущенной для следующего этапа. Перед первым `enable` нужно отдельно решить загрузку подписанного WaveRT-драйвера без отключения или приостановки BitLocker.

## Проверка после отключения питания

После сообщённого пользователем полного отключения питания файлы проекта и регистрация службы сохранились. На момент повторной проверки SCM сообщал `Running`, IPC `status` вернул `ok/off`, GUI завершил IPC screenshot test с кодом `0`, ещё 100 последовательных запросов прошли за `2252 ms`, а target PnP device отсутствовал.

`Win32_OperatingSystem.LastBootUpTime` остался `2026-07-31T07:20:36+03:00`. Следовательно, с точки зрения Windows kernel session это был hybrid shutdown/Fast Startup, а не cold boot. Настройка Fast Startup не изменялась; устойчивость после явного `Restart` ещё не заявляется.
