# VirtualAudioService

Windows-служба управляет software device и другими привилегированными операциями. Служба не принимает участие в обработке аудиосэмплов.

Текущий M2-каркас:

- подключается к Service Control Manager через `StartServiceCtrlDispatcherW`;
- корректно публикует состояния start/running/stop в SCM;
- при запуске остаётся в состоянии `off` и поднимает локальный message-mode named pipe;
- принимает версионированные команды `status`, `enable` и `disable`;
- по `enable` вызывает асинхронный `SwDeviceCreate` для `Virtual Headphones`;
- проверяет результат в callback и сохраняет фактический device instance ID;
- по `disable` или при остановке закрывает `HSWDEVICE`, инициируя PnP-удаление endpoint;
- отклоняет remote clients и проверяет DACL, impersonation token и активную консольную сессию;
- использует тестируемую state machine из `VirtualAudioShared`.

Служба пока не регистрируется и не запускается скриптами проекта. Следующий системный этап — ручная регистрация службы и настройка service ACL; до него IPC проверяется локальным непривилегированным test harness без создания PnP-устройства.
