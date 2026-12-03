# Scripts

- `build-user-mode.ps1` builds the user-mode projects with MSBuild and can run
  the automated tests. It uses the SDK and optionally Qt, depending on the target.

Доступно сейчас:

- `verify-toolchain.ps1` — проверка Visual Studio/WDK/Qt, сборка решения и запуск Qt smoke-test.
- `build-driver.ps1` — отдельная x64-сборка test-signed WDK-пакета без зависимости от Qt.
- `run-app.ps1` — локальный запуск собранного Qt-приложения без установки.
- `run-gui.bat` — запуск Release GUI двойным щелчком с локальным Qt 6.10.3 runtime; каноническая версия ярлыка с рабочего стола.
- `manage-service.ps1` — явное административное развёртывание/удаление только user-mode службы для реального IPC-теста. Скрипт не устанавливает драйвер и не меняет boot/security settings.
- `verify-signed-driver.ps1` — проверка CAT по Windows kernel-mode policy и принадлежности INF/SYS каталогу без изменения системы.
- `install-signed-driver.ps1` — административная установка через `pnputil`, только если проверка Microsoft-signed пакета прошла.
- `prepare-attestation-cab.ps1` — сборка CAB с INF/SYS/CAT/PDB для Hardware Dev Center; EV-подпись и отправку выполняет владелец учётной записи.

Будущие автоматизированные операции: полное удаление драйвера и сбор безопасной диагностики.

Скрипты, меняющие boot configuration, test signing, Secure Boot или состояние драйвера, должны требовать явного подтверждения и сначала выводить планируемые изменения. Скриптам проекта запрещено отключать или приостанавливать BitLocker: владелец ПК выполняет необходимые административные действия вручную.
