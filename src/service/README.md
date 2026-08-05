# VirtualAudioService

Windows-служба управляет software device и другими привилегированными операциями. Служба не принимает участие в обработке аудиосэмплов.

Текущий M2-каркас:

- подключается к Service Control Manager через `StartServiceCtrlDispatcherW`;
- корректно публикует состояния start/running/stop в SCM;
- при запуске вызывает асинхронный `SwDeviceCreate` для `Virtual Headphones`;
- проверяет результат в callback и сохраняет фактический device instance ID;
- при остановке закрывает `HSWDEVICE`, инициируя PnP-удаление endpoint;
- использует тестируемую state machine из `VirtualAudioShared`.

Служба пока не регистрируется и не запускается скриптами проекта. IPC и installer service ACL будут добавлены следующим этапом.
