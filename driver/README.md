# Драйвер Virtual Audio Device

В каталоге `VirtualAudioDriver/` находится минимальный kernel-mode WaveRT-драйвер, а `package/` содержит WDK package project. Текущий M1-каркас:

- публикует один render endpoint `Virtual Headphones` с hardware ID `ROOT\VirtualAudioDevice`;
- не публикует microphone/capture endpoint, offload endpoint или тестовый источник сигнала;
- объявляет единственный shared-mode формат: stereo, 96 kHz, IEEE Float32;
- собирается для Windows 11 x64 с WDK 10.0.28000.0;
- создаёт локально test-signed `.sys`, `.inf` и `.cat`.

Исходная база — официальный Microsoft Simple Audio Sample из Windows Driver Samples. Точная ревизия, лицензия и перечень изменений приведены в [`third_party/windows-driver-samples/README.md`](../third_party/windows-driver-samples/README.md).

## Сборка

Из корня репозитория:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-driver.ps1 -Configuration Release
```

Артефакты появляются в `x64\Release\package\`. Каталоги сборки, сертификаты и бинарные файлы исключены из Git.

> [!WARNING]
> Успешная сборка не устанавливает драйвер и не делает тестовый сертификат доверенным. Перед первым развёртыванием необходимо отдельно проверить Secure Boot, BitLocker и сценарий восстановления системы.
