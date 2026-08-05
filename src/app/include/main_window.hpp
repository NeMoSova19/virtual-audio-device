#pragma once

#include <cstdint>

#include <QtCore/QString>
#include <QtCore/QThreadPool>
#include <QtGui/QColor>
#include <QtWidgets/QWidget>

#include <vad/ipc_client.hpp>

class QAction;
class QCloseEvent;
class QLabel;
class QPushButton;
class QProgressBar;
class QSystemTrayIcon;
class QToolButton;

namespace vad::app {

class MainWindow final : public QWidget {
public:
    explicit MainWindow(
        bool auto_refresh,
        bool enable_system_tray,
        QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void build_interface();
    void setup_system_tray(bool enabled);
    void show_from_tray();
    void request_exit();
    void sync_tray_actions();
    void update_tray_appearance(const QColor& color, const QString& summary);
    void dispatch(ipc::Command command);
    void apply_result(ipc::Command command, const ipc::ClientResult& result);
    void apply_device_state(DeviceState state);
    void show_transport_error(HRESULT result);
    void show_protocol_error(const ipc::Response& response);
    void show_error(const QString& message);
    void clear_error();
    void set_busy(bool busy, ipc::Command command = ipc::Command::status);
    void schedule_refresh();

    QThreadPool worker_pool_;
    std::uint64_t next_request_id_{1};
    bool busy_{false};

    QLabel* status_dot_{nullptr};
    QLabel* status_title_{nullptr};
    QLabel* status_detail_{nullptr};
    QLabel* error_label_{nullptr};
    QPushButton* enable_button_{nullptr};
    QPushButton* disable_button_{nullptr};
    QToolButton* refresh_button_{nullptr};
    QProgressBar* progress_{nullptr};
    QSystemTrayIcon* tray_icon_{nullptr};
    QAction* tray_status_action_{nullptr};
    QAction* tray_enable_action_{nullptr};
    QAction* tray_disable_action_{nullptr};
    QAction* tray_refresh_action_{nullptr};
    bool tray_notification_shown_{false};
    bool quit_requested_{false};
};

}  // namespace vad::app
