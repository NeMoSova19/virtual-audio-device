# Проверка окружения разработки

## Метаданные

| Поле | Значение |
|---|---|
| Дата | 2026-08-05, Europe/Moscow |
| Автор | Проект Virtual Audio Device |
| Commit | `4085b8b` и последующее обновление toolchain |
| Milestone | M0 — Основание проекта |
| Результат | PASS для toolchain |

## Цель

Зафиксировать состояние целевого ПК и проверить совместимость MSVC, Windows SDK/WDK и существующего Qt.

## Окружение

- Windows 11 Home Single Language 25H2, build 26200.8973;
- OS/CPU architecture: x64;
- Visual Studio Community 2026 18.7.4;
- MSVC v14.51.36231, compiler 19.51.36248;
- дополнительный MSVC v14.44.35207, compiler 19.44.35228;
- Windows SDK: 10.0.28000.0, package 10.0.28000.2114;
- Windows WDK: 10.0.28000.0, package 10.1.28000.1839;
- интеграция WDK `Component.Microsoft.Windows.DriverKit` для Visual Studio: установлена;
- Ninja: 1.13.0;
- WDK `portcls.h`, `portcls.lib` и `StampInf`: обнаружены для 10.0.28000.0 x64;
- MSBuild: Visual Studio 2026, platform toolset `v145`;
- CMake: не используется и для проекта не требуется;
- Qt: 6.10.3, MSVC 2022 x64, `%LOCALAPPDATA%\Qt\6.10.3\msvc2022_64`;
- Qt Widgets, import libraries и platform plugin `qwindows.dll`: обнаружены;
- Secure Boot: включён по `HKLM\SYSTEM\CurrentControlSet\Control\SecureBoot\State`; BitLocker и BCD требуют повышенных прав и пока не подтверждены; boot/test-signing state не изменялся.

## Процедура

1. Получена версия ОС через CIM и сверена со снимком `winver`.
2. Через `vswhere` определена установленная Visual Studio.
3. Выполнен `cl.exe /Bv` для двух найденных MSVC toolset.
4. Установлены совпадающие по ветке 28000 Windows SDK и WDK, затем компонент WDK для Visual Studio.
5. Проверены WDK headers, x64 libraries, `StampInf` и шаблоны проектов драйверов.
6. Проверены `qmake -query`, `qtpaths`, Qt Widgets и x64 platform plugin.
7. Решение переведено на MSBuild и добавлена реальная проверка линковки Qt с toolset `v145`.

## Наблюдения

MSVC v14.51 подходит для user-mode разработки и поддерживает `/std:c++latest`. WDK и SDK одной ветки 28000 интегрированы в Visual Studio. Qt 6.10.3 собран официальной конфигурацией MSVC 2022 x64; библиотеки MSVC v143 совместимы с более новым линковщиком v145, что дополнительно проверяется локальным smoke-test.

## Результат

Компилятор, MSBuild, Windows SDK/WDK и Qt готовы к разработке. CMake исключён из build chain. Системные параметры загрузки не изменялись; test signing не включался.

## Следующие действия

- [x] Установить WDK и интеграцию с Visual Studio 2026.
- [x] Настроить Visual Studio/MSBuild без CMake.
- [x] Проверить существующий Qt 6.10.3 для MSVC x64.
- [ ] Завершить повышенную проверку BitLocker и BCD перед включением test signing; Secure Boot уже обнаружен включённым.
- [x] Создать и собрать минимальный WDK target для M1.
