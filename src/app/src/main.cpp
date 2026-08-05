#include <QtCore/QTimer>
#include <QtGui/QPixmap>
#include <QtWidgets/QApplication>
#include <QtWidgets/QStyleFactory>

#include "main_window.hpp"

int main(int argc, char* argv[]) {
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

    const bool smoke_test =
        application.arguments().contains(QStringLiteral("--smoke-test")) ||
        !screenshot_path.isEmpty();
    vad::app::MainWindow window{!smoke_test || screenshot_with_ipc};
    window.show();

    if (smoke_test) {
        const int screenshot_delay_ms = screenshot_with_ipc ? 2'500 : 50;
        QTimer::singleShot(screenshot_delay_ms, &application, [&application, &window, screenshot_path] {
            const QPixmap screenshot = window.grab();
            const bool saved = screenshot_path.isEmpty() || screenshot.save(screenshot_path);
            application.exit(!screenshot.isNull() && saved ? 0 : 2);
        });
    }

    return application.exec();
}
