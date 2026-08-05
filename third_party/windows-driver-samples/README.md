# Microsoft Windows Driver Samples

| Поле | Значение |
|---|---|
| Репозиторий | `microsoft/Windows-driver-samples` |
| Исходная ревизия | `ef7c3074748ab05726c3a9161d3256118efd76e2` |
| Исходный пример | `audio/SimpleAudioSample` |
| Официальный источник | <https://github.com/microsoft/Windows-driver-samples> |
| Лицензия | Microsoft Public License (MS-PL), см. [LICENSE](LICENSE) |

В проект скопированы исходники `Source/` и WDK package project из Simple Audio Sample. Это не Git submodule: локальная копия намеренно минимизирована и изменяется вместе с проектом.

Основные изменения относительно исходной ревизии:

- удалены microphone endpoint и его таблицы;
- оставлен один render endpoint `Virtual Headphones`;
- формат изменён на stereo 96 kHz IEEE Float32;
- заданы собственные hardware ID, GUID, service name, INF и имена артефактов;
- registry-переключатель kernel-mode записи данных удалён, поэтому sample file output нельзя включить конфигурацией;
- проекты включены в корневое MSBuild-решение и собираются WDK x64 toolchain.

При обновлении нужно сначала сравнить изменения Microsoft между этой ревизией и новой, затем повторно применить только необходимые файлы, сохранить copyright headers и прогнать Debug/Release WDK Signability checks.
