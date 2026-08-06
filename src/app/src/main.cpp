#include <Windows.h>

#include <QtCore/QTimer>
#include <QtGui/QPixmap>
#include <QtWidgets/QApplication>
#include <QtWidgets/QStyleFactory>

#include "main_window.hpp"

namespace {

constexpr wchar_t instance_mutex_name[] =
    L"Local\\VirtualAudioDevice.Gui.Singleton.v1";
constexpr wchar_t window_title[] = L"Virtual Audio Device";

void activate_existing_window() noexcept {
    if (const HWND window = FindWindowW(nullptr, window_title); window != nullptr) {
        static_cast<void>(ShowWindow(window, SW_RESTORE));
        static_cast<void>(SetForegroundWindow(window));
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    const HANDLE instance_mutex = CreateMutexW(nullptr, TRUE, instance_mutex_name);
    if (instance_mutex == nullptr) {
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        activate_existing_window();
        static_cast<void>(CloseHandle(instance_mutex));
        return 0;
    }

    QApplication application{argc, argv};
    application.setApplicationName(QStringLiteral("Virtual Audio Device"));
    application.setApplicationDisplayName(QStringLiteral("Virtual Audio Device"));
    application.setOrganizationName(QStringLiteral("Virtual Audio Device"));
    application.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QString screenshot_path;
    constexpr auto screenshot_prefix = "--smoke-screenshot=";
    constexpr auto ipc_screenshot_prefix = "--ipc-screenshot=";
    bool screenshot_with_ipc = false;
    for (const QString& argument : application.arguments()) {
        if (argument.startsWith(QLatin1StringView{screenshot_prefix})) {
            screenshot_path = argument.mid(static_cast<qsizetype>(QLatin1StringView{screenshot_prefix}.size()));
        } else if (argument.startsWith(QLatin1StringView{ipc_screenshot_prefix})) {
            screenshot_path = argument.mid(
                static_cast<qsizetype>(QLatin1StringView{ipc_screenshot_prefix}.size()));
            screenshot_with_ipc = true;
        }
    }

    const bool close_smoke_test =
        application.arguments().contains(QStringLiteral("--close-smoke-test"));
    const bool smoke_test =
        application.arguments().contains(QStringLiteral("--smoke-test")) ||
        application.arguments().contains(QStringLiteral("--tray-smoke-test")) ||
        close_smoke_test ||
        !screenshot_path.isEmpty();
    const bool tray_smoke_test =
        application.arguments().contains(QStringLiteral("--tray-smoke-test"));
    vad::app::MainWindow window{
        !smoke_test || screenshot_with_ipc,
        !smoke_test || tray_smoke_test};
    window.show();

    if (close_smoke_test) {
        QTimer::singleShot(50, &window, &QWidget::close);
        QTimer::singleShot(1'000, &application, [&application] {
            application.exit(3);
        });
    } else if (smoke_test) {
        const int screenshot_delay_ms = screenshot_with_ipc
            ? 2'500
            : (tray_smoke_test ? 250 : 50);
        QTimer::singleShot(screenshot_delay_ms, &application, [&application, &window, screenshot_path] {
            const QPixmap screenshot = window.grab();
            const bool saved = screenshot_path.isEmpty() || screenshot.save(screenshot_path);
            application.exit(!screenshot.isNull() && saved ? 0 : 2);
        });
    }

    const int exit_code = application.exec();
    static_cast<void>(ReleaseMutex(instance_mutex));
    static_cast<void>(CloseHandle(instance_mutex));
    return exit_code;
}
